#pragma once
#include <JuceHeader.h>
#include "StreamingResampler.h"
class DriveStage {
public:
 // Legacy choice 0 ("Native", unfiltered saturation at the host rate) is
 // retired: it is remapped to an oversampled path chosen from the host
 // rate, targeting roughly 176-192 kHz saturation. The choice indices are
 // kept stable so saved projects/automation still map deterministically,
 // but no unfiltered rendering is reachable any more. Explicit 2x/4x
 // choices (1/2) pass through unchanged.
 static int effectiveMode(int requested,double sampleRate) noexcept {
  const int mode=juce::jlimit(0,2,requested);
  return mode==0?(sampleRate>48000.0?1:2):mode;
 }
 void prepare(double sampleRate=48000, bool align=false, int initial=0){
  prepareSampleRate=sampleRate;
  workspace.setSize(2,64);
  for(size_t i=0;i<oversamplers.size();++i){
   oversamplers[i]=std::make_unique<juce::dsp::Oversampling<float>>(2,i+1,juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple,true,true);
   oversamplers[i]->initProcessing(64);
   oversamplers[i]->reset();
  }
  fixedLatency=align;
  fadeLength=juce::jmax(2,juce::roundToInt(sampleRate*0.02));
  mode=requestedMode=effectiveMode(initial,sampleRate);
  previousMode=-1;
  for(auto& delay:alignment)delay.prepare(128);
  historyEnd=historySize=0;
  needsPriming=false;
 }
 void setMode(int requested) noexcept {
  requestedMode=effectiveMode(requested,prepareSampleRate);
  if(!oversamplers[0] || fixedLatency || requestedMode==mode)return;
  mode=requestedMode;
  needsPriming=true;
 }
 void forkCurrentPath(const DriveStage& source,int channels) noexcept {
  history=source.history;
  historySize=source.historySize;
  historyEnd=source.historyEnd;
  mode=requestedMode=source.mode;
  previousMode=source.previousMode;
  fadePosition=source.fadePosition;
  fadeLength=source.fadeLength;
  if(previousMode>=0){
   std::swap(mode,previousMode);
   prime(channels);
   std::swap(mode,previousMode);
  }
  prime(channels);
 }
 void scaleInputHistory(const std::array<float,256>& gains) noexcept {
  for(size_t age=1;age<=historySize;++age){
   auto& frame=history[(historyEnd+history.size()-age)%history.size()];
   for(auto& sample:frame.samples)sample*=gains[gains.size()-age];
  }
  needsPriming=true;
 }
 void scaleInputHistory(float gain) noexcept {
  for(auto& frame:history)
   for(auto& sample:frame.samples)sample*=gain;
  needsPriming=true;
 }
 void selectForRouteFade(int requested,int channels) noexcept {
  requestedMode=effectiveMode(requested,prepareSampleRate);
  if(mode!=requestedMode || needsPriming){
   mode=requestedMode;
   prime(channels);
  }
  previousMode=-1;
 }
 void resetHistory() noexcept {
  mode=requestedMode;
  previousMode=-1;
  resetPath(mode);
  historyEnd=historySize=0;
  needsPriming=false;
 }
 bool usesFixedLatency() const noexcept {return fixedLatency;}
 void setCrossfadeSamples(int samples) noexcept {fadeLength=juce::jmax(2,samples);}
 int getCrossfadeSamples() const noexcept {return fadeLength;}
 bool isCrossfading() const noexcept {return previousMode>=0;}
 int getMode() const noexcept{return requestedMode;}
 int getLatencySamples() const noexcept {return oversamplers[0]?pathLatency(fixedLatency?2:mode):0;}
 void process(juce::AudioBuffer<float>& buffer,int offset,int count,const std::array<float,64>& drive,const std::array<float,64>& warm,bool asymmetric,bool legacy=true) noexcept {
  const int channels=buffer.getNumChannels();
  if(fixedLatency && previousMode<0 && mode!=requestedMode){
   previousMode=mode;
   mode=requestedMode;
   fadePosition=0;
   needsPriming=true;
  }
  if(needsPriming)prime(channels);
  const auto copyInput=[&]{
   for(int ch=0;ch<2;++ch){
    if(ch<channels)workspace.copyFrom(ch,0,buffer,ch,offset,count);
    else workspace.clear(ch,0,count);
   }
  };
  copyInput();
  for(int i=0;i<count;++i){
   history[historyEnd]={{workspace.getSample(0,i),workspace.getSample(1,i)},drive[(size_t)i],warm[(size_t)i],asymmetric,legacy};
   historyEnd=(historyEnd+1)%history.size();
  }
  historySize=juce::jmin(history.size(),historySize+(size_t)count);
  if(previousMode>=0){
   renderAligned(previousMode,channels,count,drive,warm,asymmetric,legacy);
   for(int ch=0;ch<channels;++ch)
    std::copy_n(workspace.getReadPointer(ch),count,previousOutput[(size_t)ch].begin());
   copyInput();
  }
  renderAligned(mode,channels,count,drive,warm,asymmetric,legacy);
  for(int i=0;i<count;++i){
   if(previousMode>=0){
    // Both paths render the same input history, so they are correlated:
    // complementary raised-cosine weights (sum = 1) avoid a level bump.
    const float t=(float)fadePosition/(float)(fadeLength-1);
    const float wet=0.5f-0.5f*std::cos(juce::MathConstants<float>::pi*t);
    for(int ch=0;ch<channels;++ch)
     workspace.setSample(ch,i,wet*workspace.getSample(ch,i)+(1.0f-wet)*previousOutput[(size_t)ch][(size_t)i]);
    if(++fadePosition==fadeLength)previousMode=-1;
   }
  }
  for(int ch=0;ch<channels;++ch)buffer.copyFrom(ch,offset,workspace,ch,0,count);
 }
private:
 struct Frame {
  std::array<float,2> samples{};
  float drive=0, warm=0;
  bool asymmetric=false, legacy=true;
 };
 // Retain more than the combined FIR history at either quality. Replay only on a mode change.
 std::array<Frame,256> history{};
 size_t historyEnd=0,historySize=0;
 bool needsPriming=false;

 void prime(int channels) noexcept {
  needsPriming=false;
  resetPath(mode);
  auto read=(historyEnd+history.size()-historySize)%history.size();
  auto remaining=historySize;
  while(remaining>0){
   const bool asymmetric=history[read].asymmetric, legacy=history[read].legacy;
   std::array<float,64> drive{},warm{};
   int count=0;
   while(remaining>0 && count<64){
    const auto& frame=history[read];
    if(frame.asymmetric!=asymmetric || frame.legacy!=legacy)break;
    for(int ch=0;ch<2;++ch)workspace.setSample(ch,count,frame.samples[(size_t)ch]);
    drive[(size_t)count]=frame.drive;
    warm[(size_t)count]=frame.warm;
    ++count;
    --remaining;
    read=(read+1)%history.size();
   }
   renderAligned(mode,channels,count,drive,warm,asymmetric,legacy);
  }
 }

 int pathLatency(int path) const noexcept {
  return path?juce::roundToInt(oversamplers[(size_t)(path-1)]->getLatencyInSamples()):0;
 }
 void resetPath(int path) noexcept {
  if(path)oversamplers[(size_t)(path-1)]->reset();
  if(fixedLatency)alignment[(size_t)path].reset();
 }
 void renderAligned(int path,int channels,int count,const std::array<float,64>& drive,const std::array<float,64>& warm,bool asymmetric,bool legacy) noexcept {
  render(path,channels,count,drive,warm,asymmetric,legacy);
  if(!fixedLatency)return;
  auto& delay=alignment[(size_t)path];
  const int padding=pathLatency(2)-pathLatency(path);
  for(int i=0;i<count;++i){
   auto samples=delay.tick({workspace.getSample(0,i),workspace.getSample(1,i)},padding);
   for(int ch=0;ch<channels;++ch)workspace.setSample(ch,i,samples[(size_t)ch]);
  }
 }
 void render(int mode,int channels,int count,const std::array<float,64>& drive,const std::array<float,64>& warm,bool asymmetric,bool legacy) noexcept {
  auto block=juce::dsp::AudioBlock<float>(workspace).getSubBlock(0,(size_t)count);
  auto high=mode?oversamplers[(size_t)(mode-1)]->processSamplesUp(block):block;
  const int factor=1<<mode;
  std::array<float*,2> samples{};
  for(int ch=0;ch<channels;++ch)samples[(size_t)ch]=high.getChannelPointer((size_t)ch);
  for(int frame=0;frame<count;++frame){
   const float d=drive[(size_t)frame];
   if(d<=0)continue;
   const float k=1+9*d;
   const float bias=asymmetric?0.15f*warm[(size_t)frame]:0;
   const float biasTanh=asymmetric?std::tanh(bias):0.f;
   const float normalization=std::tanh(k);
   const float t=juce::jmin(1.f,d/0.05f);
   const float blend=legacy?1.f:t*t*(3-2*t);
   for(int ch=0;ch<channels;++ch){
    auto* sample=samples[(size_t)ch]+frame*factor;
    for(int phase=0;phase<factor;++phase){
     const float x=sample[phase];
     const float saturated=(std::tanh(k*x+bias)-biasTanh)/normalization;
     sample[phase]=blend==1.f?saturated:x+blend*(saturated-x);
    }
   }
  }
  if(mode)oversamplers[(size_t)(mode-1)]->processSamplesDown(block);
 }
 std::array<std::unique_ptr<juce::dsp::Oversampling<float>>,2> oversamplers;
 juce::AudioBuffer<float> workspace;
 std::array<StereoDelay,3> alignment;
 std::array<std::array<float,64>,2> previousOutput{};
 int mode=0,requestedMode=0,previousMode=-1,fadeLength=2,fadePosition=0;
 double prepareSampleRate=48000.0;
 bool fixedLatency=false;
};
