#pragma once
#include <JuceHeader.h>
#include "StreamingResampler.h"

// All file I/O, decoding, validation and convolution preparation happen off the audio callback.
class IRStage {
public:
  // legacyOverride >= 0 forces the legacy uniform zero-latency path, for numeric A/B.
  // Automatic mode keeps short responses on that path and uses bounded-latency
  // partitioned convolution for long responses: the FFT partition grows with
  // the host rate, so 96/192 kHz stay near realtime. The dry path is delayed by
  // the reported latency so wet/dry phase and crossfades stay aligned.
  static std::unique_ptr<IRStage> load(const juce::File& file,double hostRate,int legacyOverride=-1){
   juce::AudioFormatManager formats;formats.registerBasicFormats();
   std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file.createInputStream()));
   if(!reader)throw std::runtime_error("IR: unsupported or unreadable audio container (WAV/AIFF required).");
   if(reader->numChannels<1||reader->numChannels>2)throw std::runtime_error("IR: only mono or stereo responses are supported.");
   if(reader->sampleRate<8000||reader->sampleRate>192000||reader->lengthInSamples<=0||reader->lengthInSamples>reader->sampleRate*30)
    throw std::runtime_error("IR: supported range is 8-192 kHz and a nonempty response up to 30 seconds.");
   auto ir=std::make_unique<IRStage>();ir->sourceRate=reader->sampleRate;ir->seconds=reader->lengthInSamples/reader->sampleRate;
   ir->original.setSize((int)reader->numChannels,(int)reader->lengthInSamples);
   if(!reader->read(&ir->original,0,ir->original.getNumSamples(),0,true,true))throw std::runtime_error("IR audio decoding failed.");
   float peak=0;
   for(int c=0;c<ir->original.getNumChannels();++c)for(int n=0;n<ir->original.getNumSamples();++n){auto x=ir->original.getSample(c,n);if(!std::isfinite(x))throw std::runtime_error("IR contains nonfinite samples.");peak=juce::jmax(peak,std::abs(x));}
   if(peak==0)throw std::runtime_error("IR contains only silence.");
   ir->path=file.getFullPathName();ir->prepare(hostRate>0?hostRate:reader->sampleRate,legacyOverride);return ir;
  }
  void prepare(double sr,int legacyOverride=-1){
   ready=sr>=8000&&sr<=192000&&std::isfinite(sr);if(!ready)return;
   const double samplesAtHost=std::ceil((double)original.getNumSamples()*sr/sourceRate);
   const int latency=legacyOverride>=0?legacyOverride:chooseLatency(sr,samplesAtHost);
   // JUCE's default uniform partition follows the 64 frame host block, which
   // makes a long IR extremely expensive. Bounded latency raises the FFT
   // partition and keeps the cost roughly constant across host rates.
   if(latency>0)convolution=std::make_unique<juce::dsp::Convolution>(juce::dsp::Convolution::Latency{latency});
   else convolution=std::make_unique<juce::dsp::Convolution>();
   juce::AudioBuffer<float> copy;copy.makeCopyOf(original);
   convolution->loadImpulseResponse(std::move(copy),sourceRate,juce::dsp::Convolution::Stereo::yes,juce::dsp::Convolution::Trim::no,juce::dsp::Convolution::Normalise::no);
   convolution->prepare({sr,64,2});scratch.setSize(2,64);dryDelay.prepare();
   wet.reset(sr,0.03);gain.reset(sr,0.03);wet.setCurrentAndTargetValue(0);gain.setCurrentAndTargetValue(1);
  }
  void process(juce::AudioBuffer<float>& b,int offset,int count,float mix,float db){
   if(!ready||!convolution)return;
   const float wetTarget=juce::jlimit(0.0f,1.0f,mix);
   wet.setTargetValue(wetTarget);gain.setTargetValue(juce::Decibels::decibelsToGain(db));
   std::array<std::array<float,64>,2> dry{};
   for(int c=0;c<2;++c)for(int i=0;i<count;++i)dry[(size_t)c][(size_t)i]=b.getSample(juce::jmin(c,b.getNumChannels()-1),offset+i);
   // Real-time safety: a silent wet path adds nothing audible, so skip the FIR.
   // The latency-matched dry delay still advances to keep crossfades phase aligned.
   if(wetTarget<=0.f && !wet.isSmoothing() && wet.getCurrentValue()<=1.0e-7f){
    for(int i=0;i<count;++i){
     const auto aligned=dryDelay.tick({dry[0][(size_t)i],dry[1][(size_t)i]},latency());
     for(int c=0;c<b.getNumChannels();++c)b.setSample(c,offset+i,aligned[(size_t)juce::jmin(c,1)]);
    }
    return;
   }
   for(int c=0;c<2;++c)for(int i=0;i<count;++i)scratch.setSample(c,i,dry[(size_t)c][(size_t)i]);
   auto block=juce::dsp::AudioBlock<float>(scratch).getSubBlock(0,(size_t)count);juce::dsp::ProcessContextReplacing<float> context(block);convolution->process(context);
   for(int i=0;i<count;++i){auto aligned=dryDelay.tick({dry[0][(size_t)i],dry[1][(size_t)i]},latency());float w=wet.getNextValue(),g=gain.getNextValue();for(int c=0;c<b.getNumChannels();++c)b.setSample(c,offset+i,juce::jmap(w,aligned[(size_t)c],scratch.getSample(c,i)*g));}
  }
  bool isReady() const{return ready;}
  int latency() const{return ready&&convolution?convolution->getLatency():0;}
  juce::String description() const{return ready?juce::String(original.getNumChannels())+" ch | "+juce::String(sourceRate,0)+" Hz | "+juce::String(seconds,3)+" s | no trim/normalise":"Unsupported host sample rate: IR bypassed";}
  juce::String path;double seconds=0;
 private:
  static int chooseLatency(double sr,double samplesAtHost) noexcept {
   if(samplesAtHost<=4096)return 0;
   const int target=juce::jmax(256,(int)std::ceil(sr*0.015));
   int latency=256;while(latency<target&&latency<16384)latency*=2;
   return latency;
  }
  std::unique_ptr<juce::dsp::Convolution> convolution;juce::AudioBuffer<float> original,scratch;StereoDelay dryDelay;
  juce::SmoothedValue<float> wet,gain;double sourceRate=48000;bool ready=false;
};
