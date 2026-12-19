#pragma once
#include <JuceHeader.h>
// Stereo-linked gate: 3 dB hysteresis, hold, 2 ms opening, up to 80 dB attenuation.
class GateStage {
public:
 void prepare(double sr){rate=sr;gain=1;open=true;hold=0;reduction=0;wet.reset(sr,0.01);wet.setCurrentAndTargetValue(0);}
 void process(juce::AudioBuffer<float>& b,int offset,int count,bool enabled,float threshold,float holdMs,float releaseMs){
  wet.setTargetValue(enabled?1.f:0.f);reduction=0;
  if(!enabled && !wet.isSmoothing())return;
  const float hi=juce::Decibels::decibelsToGain(threshold),lo=hi*0.70794578f;
  const float attack=std::exp(-1.f/(float)(rate*0.002)),release=std::exp(-1.f/(float)(rate*juce::jmax(10.f,releaseMs)*0.001));
  for(int i=offset;i<offset+count;++i){float peak=0;for(int c=0;c<b.getNumChannels();++c)peak=juce::jmax(peak,std::abs(b.getSample(c,i)));
   if(peak>=hi){open=true;hold=juce::roundToInt(rate*holdMs*0.001);}else if(peak<lo){if(hold>0)--hold;else open=false;}
   const float target=open?1.f:0.0001f,pole=target>gain?attack:release;gain=target+pole*(gain-target);
   float effective=1+wet.getNextValue()*(gain-1);reduction=juce::jmax(reduction,-juce::Decibels::gainToDecibels(effective,-80.f));
   for(int c=0;c<b.getNumChannels();++c)b.setSample(c,i,b.getSample(c,i)*effective);
  }
 }
 bool isFullyDry() const noexcept {return wet.getCurrentValue()==0.f && !wet.isSmoothing();}
 float getReductionDb() const{return reduction;}
private:double rate=48000;float gain=1,reduction=0;int hold=0;bool open=true;juce::SmoothedValue<float> wet;
};
// Zero-lookahead SAMPLE-PEAK safety limiter, not a true-peak / mastering limiter.
// Immediate stereo-linked attack; release is exponential. No extra PDC.
class PeakLimiter {
public:
 void prepare(double sr){rate=sr;gain=1;reduction=0;wasEnabled=false;bypassRamp.reset(sr,0.008);bypassRamp.setCurrentAndTargetValue(1.0);}
 void process(juce::AudioBuffer<float>& b,bool enabled,float ceilingDb,float releaseMs){
  reduction=0;
  if(!enabled){
   if(wasEnabled){bypassRamp.setCurrentAndTargetValue(gain);bypassRamp.setTargetValue(1.0);}
   wasEnabled=false;
   if(!bypassRamp.isSmoothing())return;
   for(int i=0;i<b.getNumSamples();++i){
    const float g=(float)bypassRamp.getCurrentValue();
    for(int c=0;c<b.getNumChannels();++c)b.setSample(c,i,b.getSample(c,i)*g);
    bypassRamp.getNextValue();
   }
   gain=bypassRamp.getCurrentValue();
   return;
  }
  wasEnabled=true;
  const float ceiling=juce::Decibels::decibelsToGain(ceilingDb);const double pole=std::exp(-1.0/(rate*juce::jmax(10.f,releaseMs)*0.001));
  for(int i=0;i<b.getNumSamples();++i){float peak=0;for(int c=0;c<b.getNumChannels();++c)peak=juce::jmax(peak,std::abs(b.getSample(c,i)));
   const float target=peak>ceiling?ceiling/peak:1.f;
   gain=std::min((double)target,1.0-pole*(1.0-gain));reduction=juce::jmax(reduction,-juce::Decibels::gainToDecibels((float)gain,-120.f));
   for(int c=0;c<b.getNumChannels();++c)b.setSample(c,i,b.getSample(c,i)*(float)gain);
  }
 }
 float getReductionDb()const{return reduction;}
private:
 double rate=48000,gain=1;
 float reduction=0;
 bool wasEnabled=false;
 juce::SmoothedValue<double> bypassRamp;
};
