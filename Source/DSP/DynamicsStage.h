#pragma once
#include <JuceHeader.h>

// Feed-forward peak compressor. One detector and one gain envelope preserve stereo balance.
// No lookahead or delay; a NAM capture's fixed compressor response remains independent.
class DynamicsStage {
public:
 struct Settings {bool enabled=false;float threshold=-18,ratio=3,attackMs=10,releaseMs=100,kneeDb=6,makeupDb=0,mix=100;bool operator==(const Settings&) const=default;};
 void prepare(double sampleRate){rate=sampleRate;envelopeDb=0;reduction=0;wet.reset(rate,0.03);makeup.reset(rate,0.03);wet.setCurrentAndTargetValue(0);detectorLow={};makeup.setCurrentAndTargetValue(1);}
 void process(juce::AudioBuffer<float>& b,int offset,int count,Settings s,const juce::AudioBuffer<float>* sidechain=nullptr,float hpf=0,int detectorOffset=-1,float* gainTrace=nullptr){
  auto safe=[](float v,float fallback,float lo,float hi){return std::isfinite(v)?juce::jlimit(lo,hi,v):fallback;};
  s.threshold=safe(s.threshold,-18,-60,0);s.ratio=safe(s.ratio,3,1,20);s.attackMs=safe(s.attackMs,10,0.1f,100);s.releaseMs=safe(s.releaseMs,100,10,2000);s.kneeDb=safe(s.kneeDb,6,0,12);s.mix=safe(s.mix,100,0,100);s.makeupDb=safe(s.makeupDb,0,-12,24);
  wet.setTargetValue(s.enabled?s.mix/100:0);makeup.setTargetValue(juce::Decibels::decibelsToGain(s.makeupDb));reduction=0;
  if(!s.enabled&&!wet.isSmoothing()){envelopeDb=0;return;}
  const float attack=(float)std::exp(-1/(rate*s.attackMs*0.001)),release=(float)std::exp(-1/(rate*s.releaseMs*0.001));const float slope=1-1/s.ratio;
  const auto& detector=sidechain?*sidechain:b;
  const float hpPole=hpf>0?(float)std::exp(-juce::MathConstants<double>::twoPi*hpf/rate):0;
  for(int i=0;i<count;++i){float level=0;for(int c=0;c<detector.getNumChannels();++c){
    float x=detector.getSample(c,(sidechain&&detectorOffset>=0?detectorOffset:offset)+i);
    if(!std::isfinite(x))x=0;
    auto& low=detectorLow[(size_t)c];
    low=hpPole*low+(1-hpPole)*x;
    level=juce::jmax(level,std::abs(hpf>0?x-low:x));
   }
   float over=juce::Decibels::gainToDecibels(level,-160.0f)-s.threshold;float target=0;
   if(s.kneeDb>0&&over>-s.kneeDb*0.5f&&over<s.kneeDb*0.5f){auto d=over+s.kneeDb*0.5f;target=-slope*d*d/(2*s.kneeDb);}else if(over>0)target=-slope*over;
   target=juce::jlimit(-96.0f,0.0f,target);float pole=target<envelopeDb?attack:release;envelopeDb=pole*envelopeDb+(1-pole)*target;
   float attenuation=juce::Decibels::decibelsToGain(envelopeDb),w=wet.getNextValue(),gain=makeup.getNextValue();reduction=juce::jmax(reduction,-juce::Decibels::gainToDecibels((1-w)+w*attenuation,-96.0f));
   if(gainTrace)gainTrace[i]=juce::jmap(w,1.f,attenuation*gain);
   for(int c=0;c<b.getNumChannels();++c){auto x=b.getSample(c,offset+i);b.setSample(c,offset+i,juce::jmap(w,x,x*attenuation*gain));}
  }
 }
 bool isFullyDry() const noexcept {return wet.getCurrentValue()==0.f && !wet.isSmoothing();}
 float getReductionDb() const{return reduction;}
private:
 std::array<float,2> detectorLow{};
 double rate=48000;float envelopeDb=0,reduction=0;juce::SmoothedValue<float> wet,makeup;
};
