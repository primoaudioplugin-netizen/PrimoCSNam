#pragma once
#include <JuceHeader.h>
#include <NAM/get_dsp.h>
#include "../DSP/StreamingResampler.h"
class NamWrapper {
public:
 static constexpr int quantum=64;
 static std::unique_ptr<NamWrapper> load(const juce::File& file,double rate,int){
  auto bank=std::make_unique<NamWrapper>();
  nam::dspData config;
  const auto source=std::filesystem::path(file.getFullPathName().toWideCharPointer());
  bank->models[0]=nam::get_dsp(source,config);
  if(!bank->models[0])throw std::runtime_error("NAM model could not be loaded.");
  const int inputs=bank->models[0]->NumInputChannels(),outputs=bank->models[0]->NumOutputChannels();
  if(inputs!=outputs || (inputs!=1 && inputs!=2))
   throw std::runtime_error("NAM capture must have mono-in/mono-out or stereo-in/stereo-out.");
  bank->nativeStereo=inputs==2;
  if(!bank->nativeStereo)bank->models[1]=nam::get_dsp(config);
  if(config.metadata.is_object())for(auto key:{"gear_make","gear_model","name"}){
   auto item=config.metadata.find(key);
   if(item!=config.metadata.end()&&item->is_string())bank->gear+=" "+juce::String::fromUTF8(item->get_ref<const std::string&>().c_str());
  }
  bank->modelRate=bank->models[0]->GetExpectedSampleRate();
  if(bank->modelRate>0 && !supported(bank->modelRate))throw std::runtime_error("NAM sample rate outside supported 8000-192000 Hz range.");
  bank->prepare(rate>0?rate:(bank->modelRate>0?bank->modelRate:44100),quantum);
  if(!bank->compatible)throw std::runtime_error("Host sample rate outside supported 8000-192000 Hz range.");
  bank->path=file.getFullPathName();return bank;
 }
 void prepare(double rate,int){
  compatible=supported(rate);latency=0;hostClock=modelClock=0;if(!compatible)return;
  hostRate=rate;effectiveModelRate=modelRate>0?modelRate:rate;ratio=effectiveModelRate/hostRate;converted=std::abs(hostRate-effectiveModelRate)>0.01;
  for(auto& m:models)if(m)m->Reset(effectiveModelRate,quantum);
  if(converted){
   inputKernel.prepare(hostRate,effectiveModelRate);outputKernel.prepare(effectiveModelRate,hostRate);
   double delay=inputKernel.getDelay()+outputKernel.getDelay()/ratio;latency=(int)std::ceil(delay-1e-10);extraHostDelay=latency-delay;
   int maxFrames=(int)std::ceil(quantum*ratio)+4;modelInput.setSize(2,maxFrames);modelOutput.setSize(2,maxFrames);
   inputHistory.prepare(inputKernel.getTaps()+8);outputHistory.prepare(outputKernel.getTaps()+maxFrames+(int)std::ceil(ratio)+16);
  }
 }
 void process(juce::AudioBuffer<float>& b,int offset,int count){
  jassert(count<=quantum && b.getNumChannels()<=2);if(!compatible || !count)return;int channels=b.getNumChannels();
  if(!converted && nativeStereo){
   auto* left=b.getWritePointer(0,offset);
   auto* right=channels==2?b.getWritePointer(1,offset):stereoMonoInput.data();
   if(channels==1)std::copy_n(left,count,right);
   float* input[]{left,right};
   float* output[]{scratch.data(),stereoScratch.data()};
   models[0]->process(input,output,count);
   if(channels==2){
    std::copy_n(output[0],count,left);
    std::copy_n(output[1],count,right);
   }else{
    for(int i=0;i<count;++i)left[i]=0.5f*(output[0][i]+output[1][i]);
   }
   return;
  }
  if(!converted){for(int ch=0;ch<channels;++ch){auto* input=b.getWritePointer(ch,offset);auto* output=scratch.data();models[(size_t)ch]->process(&input,&output,count);juce::FloatVectorOperations::copy(input,output,count);}return;}
  const int modelChannels=nativeStereo?2:channels;
  int generated=0;const int64_t firstHost=hostClock,firstModel=modelClock;
  for(int i=0;i<count;++i,++hostClock){
   for(int ch=0;ch<modelChannels;++ch)inputHistory.push(ch,hostClock,b.getSample(std::min(ch,channels-1),offset+i));
   while((double)modelClock*hostRate<=(double)hostClock*effectiveModelRate+1e-7){
    for(int ch=0;ch<modelChannels;++ch)modelInput.setSample(ch,generated,inputKernel.sample(inputHistory,ch,(double)modelClock/ratio));++generated;++modelClock;
   }
  }
  for(int pos=0;pos<generated;pos+=quantum){
   const int n=std::min(quantum,generated-pos);
   if(nativeStereo){
    float* input[]{modelInput.getWritePointer(0,pos),modelInput.getWritePointer(1,pos)};
    float* output[]{modelOutput.getWritePointer(0,pos),modelOutput.getWritePointer(1,pos)};
    models[0]->process(input,output,n);
   }else{
    for(int ch=0;ch<channels;++ch){
     auto* input=modelInput.getWritePointer(ch,pos);
     auto* output=modelOutput.getWritePointer(ch,pos);
     models[(size_t)ch]->process(&input,&output,n);
    }
   }
  }
  for(int ch=0;ch<modelChannels;++ch)
   for(int j=0;j<generated;++j)outputHistory.push(ch,firstModel+j,modelOutput.getSample(ch,j));
  for(int i=0;i<count;++i){
   const double time=((double)(firstHost+i)-extraHostDelay)*ratio;
   for(int ch=0;ch<channels;++ch){
    float sample=outputKernel.sample(outputHistory,ch,time);
    if(nativeStereo && channels==1)sample=0.5f*(sample+outputKernel.sample(outputHistory,1,time));
    b.setSample(ch,offset+i,sample);
   }
  }
 }
 // Creates a separate NAM DSP/resampler bank. NAM recurrent state is reset by
 // load(); callers must warm this instance with the candidate route before
 // using it for a transition. This is intentionally not exposed as a state clone.
 std::unique_ptr<NamWrapper> makeIndependentInstance(double hostSampleRate) const {
  if(path.isEmpty())
   throw std::runtime_error("NAM model path is unavailable for a parallel instance.");
  return load(juce::File(path),hostSampleRate,quantum);
 }
 int getLatencySamples() const noexcept{return compatible?latency:0;}
 bool isResampling() const noexcept{return converted;}
 juce::String description() const {return !compatible?"Unsupported host rate: bypassed":(converted?juce::String(effectiveModelRate,0)+" Hz model / "+juce::String(hostRate,0)+" Hz host | "+juce::String(latency)+" smp":"Ready (native sample rate)");}
 juce::String path,gear;bool compatible=true;
private:
 static bool supported(double sr){return std::isfinite(sr) && sr>=8000 && sr<=192000;}
 std::array<std::unique_ptr<nam::DSP>,2> models;std::array<float,quantum> scratch{},stereoScratch{},stereoMonoInput{};
 SincKernel inputKernel,outputKernel;SampleHistory inputHistory,outputHistory;juce::AudioBuffer<float> modelInput,modelOutput;
 double modelRate=-1,hostRate=44100,effectiveModelRate=44100,ratio=1,extraHostDelay=0;int latency=0;bool converted=false,nativeStereo=false;int64_t hostClock=0,modelClock=0;
};
