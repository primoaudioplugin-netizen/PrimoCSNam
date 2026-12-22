#include "PluginProcessor.h"
#include "AllocationProbe.h"
#include <iostream>
#include <complex>
static void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
static void param(PrimoPreNamAudioProcessor& p,const char* id,float x){auto* v=p.apvts.getParameter(id);v->setValueNotifyingHost(v->convertTo0to1(x));}
static std::vector<float> run(NamWrapper& model,double sr,int block,double frequency,bool impulse=false){
 std::vector<float> result(8192);juce::AudioBuffer<float> b(2,64);
 for(int start=0;start<(int)result.size();start+=block){int n=juce::jmin(block,(int)result.size()-start);b.clear();
  for(int i=0;i<n;++i)b.setSample(0,i,impulse?(start+i==0?0.4f:0):0.2f*(float)std::sin(juce::MathConstants<double>::twoPi*frequency*(start+i)/sr));
  model.process(b,0,n);for(int i=0;i<n;++i){require(std::isfinite(b.getSample(0,i)),"nonfinite resampler");require(std::abs(b.getSample(1,i))<1e-7f,"resampler crosstalk");result[(size_t)(start+i)]=b.getSample(0,i);}
 }return result;
}
static double rms(const std::vector<float>& x){double e=0;for(size_t i=2048;i<x.size();++i)e+=x[i]*x[i];return std::sqrt(e/(x.size()-2048));}
static double magnitude(const std::vector<float>& x,double frequency,double sr){std::complex<double> sum{};for(size_t i=2048;i<x.size();++i){double angle=-juce::MathConstants<double>::twoPi*frequency*i/sr;sum+=(double)x[i]*std::complex<double>(std::cos(angle),std::sin(angle));}return 2*std::abs(sum)/(x.size()-2048);}
static std::vector<float> driveSignal(int mode,float mixValue,float amount,double frequency){
 PrimoPreNamAudioProcessor p;param(p,"drive_quality",(float)mode);param(p,"drive_amount",amount);param(p,"mix",mixValue);p.prepareToPlay(48000,64);
 juce::AudioBuffer<float> b(2,64);juce::MidiBuffer events;std::vector<float> result(8192);
 for(int n=0;n<8192;n+=64){b.clear();for(int i=0;i<64;++i)b.setSample(0,i,0.8f*(float)std::sin(juce::MathConstants<double>::twoPi*frequency*(n+i)/48000));p.processBlock(b,events);for(int i=0;i<64;++i)result[(size_t)(n+i)]=b.getSample(0,i);}
 return result;
}
int main(int argc,char** argv){juce::ScopedJuceInitialiser_GUI gui;
 try{
  auto file=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("primo-rate-test",".nam");
  require(file.replaceWithText(R"({"version":"0.5.4","architecture":"Linear","config":{"receptive_field":1,"bias":false},"weights":[0.5],"sample_rate":48000})"),"write test model");
  for(double rate:{8000.0,22050.0,44100.0,48000.0,88200.0,96000.0,192000.0}){
   auto first=NamWrapper::load(file,rate,64),second=NamWrapper::load(file,rate,64);auto a=run(*first,rate,64,rate/64),b=run(*second,rate,37,rate/64);
   double error=0;for(size_t i=0;i<a.size();++i)error=juce::jmax(error,(double)std::abs(a[i]-b[i]));require(error<1e-5,"resampler depends on host block partition");
   require(std::abs(rms(a)-0.1/std::sqrt(2.0))<0.0005,"resampler gain/frequency preservation");
   first->prepare(rate,64);auto impulse=run(*first,rate,64,0,true);auto peak=std::max_element(impulse.begin(),impulse.end());int index=(int)std::distance(impulse.begin(),peak);
   require(std::abs(index-first->getLatencySamples())<=1,"resampler impulse delay differs from PDC");
   std::cout<<"RATE "<<rate<<": latency="<<first->getLatencySamples()<<", impulse peak="<<index<<", partition max error="<<error<<"\n";
  }
  for(int slot=0;slot<4;++slot){
   for(float balance:{-1.f,1.f}){
    PrimoPreNamAudioProcessor channelStrip;
    param(channelStrip,"filter_bypass",1);
    param(channelStrip,PrimoPreNamAudioProcessor::namMsModeIds[(size_t)slot],1);
    param(channelStrip,PrimoPreNamAudioProcessor::namMsBalanceIds[(size_t)slot],balance);
    channelStrip.prepareToPlay(48000,64);
    channelStrip.loadModel(slot,file);
    juce::AudioBuffer<float> signal(2,64);
    juce::MidiBuffer midi;
    for(int block=0;block<48;++block){
     for(int i=0;i<64;++i){
      signal.setSample(0,i,0.2f*std::sin((block*64+i)*0.11f));
      signal.setSample(1,i,0);
     }
     channelStrip.processBlock(signal,midi);
    }
    require(signal.getMagnitude(0,0,64)>0.01f,"M/S test returned silence");
    for(int i=0;i<64;++i)
     require(std::abs(signal.getSample(0,i)+balance*signal.getSample(1,i))<1e-5f,"NAM M/S balance did not isolate the selected component");
   }
  }
  std::cout<<"PASS: per-slot NAM Mid/Side balance, all four slots\n";
  const auto stereoFile=file.getSiblingFile(file.getFileNameWithoutExtension()+"-stereo.nam");
  require(stereoFile.replaceWithText(R"({"version":"0.5.4","architecture":"LSTM","config":{"num_layers":1,"input_size":2,"hidden_size":1,"in_channels":2,"out_channels":2},"weights":[0,0,0,0,0,0,0,2,0,0,0,0,5,-5,0,5,0,0,1,-1,0,0],"sample_rate":48000})"),"write stereo model");
  for(double rate:{48000.0,96000.0}){
   auto model=NamWrapper::load(stereoFile,rate,64);
   juce::AudioBuffer<float> stereo(2,64),mono(1,64);
   for(int block=0;block<16;++block){
    stereo.clear();
    for(int i=0;i<64;++i)stereo.setSample(1,i,0.2f);
    model->process(stereo,0,64);
   }
   require(stereo.getSample(0,63)>0.1f && stereo.getSample(1,63)<-0.1f,"native stereo cross-channel model not applied");
   model->prepare(rate,64);
   for(int block=0;block<16;++block){
    mono.clear();
    for(int i=0;i<64;++i)mono.setSample(0,i,0.2f);
    model->process(mono,0,64);
   }
   require(mono.getMagnitude(0,0,64)<1e-6f,"stereo model mono fold-down");
   std::cout<<"PASS: native stereo cross-channel NAM and mono fold-down at "<<rate<<" Hz\n";
  }
  stereoFile.deleteFile();
  auto low=NamWrapper::load(file,96000,64),high=NamWrapper::load(file,96000,64);auto passed=run(*low,96000,64,1500),rejected=run(*high,96000,64,30000);
  double stop=rms(rejected)/rms(passed);require(stop<0.01,"downsampling aliases out-of-band input");std::cout<<"RESAMPLER stopband ratio="<<juce::Decibels::gainToDecibels(stop)<<" dB (30 kHz, 96 -> 48 -> 96)\n";
  PrimoPreNamAudioProcessor chain;chain.prepareToPlay(44100,64);const int chainBaselineLatency=chain.getLatencySamples();for(int slot=0;slot<4;++slot)require(chain.loadModel(slot,file).isEmpty(),"converted model load failed");
  auto native=NamWrapper::load(file,44100,64);require(chain.getLatencySamples()==chainBaselineLatency+4*native->getLatencySamples(),"bank latency not summed");
  param(chain,"drive_quality",2);chain.serviceControlUpdates();int combined=chain.getLatencySamples();require(combined>4*native->getLatencySamples(),"oversampling latency missing");
  auto buses=chain.getBusesLayout();buses.inputBuses.set(1,juce::AudioChannelSet::stereo());buses.outputBuses.set(1,juce::AudioChannelSet::stereo());require(chain.setBusesLayout(buses),"hybrid buses");param(chain,"hw_insert",1);param(chain,"hw_routing",2);param(chain,"hw_latency",256);chain.syncLatency();require(chain.getLatencySamples()==combined+256,"hardware/internal PDC not additive");
  param(chain,"hw_insert",0);chain.syncLatency();require(chain.getLatencySamples()==combined,"bypass removed internal latency");
  // The dry comparison and host bypass must agree with the latency reported to the host.
  for(bool hostBypass:{false,true}){
   PrimoPreNamAudioProcessor compare;
   param(compare,"drive_quality",2);param(compare,"reference_ab",1);param(compare,"reference_gain",-6);
   compare.prepareToPlay(48000,64);
   const int latency=compare.getLatencySamples();
   require(latency>0,"reference test needs latency");
   juce::AudioBuffer<float> impulse(2,64);juce::MidiBuffer midi;
   int seen=-1;
   for(int block=0;block<16;++block){
    impulse.clear();if(block==0)impulse.setSample(0,0,0.4f);
    if(hostBypass)compare.processBlockBypassed(impulse,midi);else compare.processBlock(impulse,midi);
    for(int i=0;i<64;++i)if(std::abs(impulse.getSample(0,i))>1e-6){
     require(seen<0,"reference changed the impulse shape");seen=block*64+i;
     const float expected=hostBypass?0.4f:0.4f*juce::Decibels::decibelsToGain(-6.0f);
     require(std::abs(impulse.getSample(0,i)-expected)<1e-6f,"reference gain incorrect");
    }
   }
   require(seen==latency,"reference or host bypass is not aligned to PDC");
  }
  // Legacy "Native" alias reference measured 0.419059 in this fixture.
   auto autoSignal=driveSignal(0,100,100,9000),signal2x=driveSignal(1,100,100,9000),signal4x=driveSignal(2,100,100,9000);
  double autoAlias=magnitude(autoSignal,21000,48000),alias2x=magnitude(signal2x,21000,48000),alias4x=magnitude(signal4x,21000,48000);
  require(std::abs(autoAlias-alias4x)<autoAlias*0.01+1e-9,"Auto FIR did not map to 4x at 48 kHz");
   require(alias4x<0.02,"4x drive did not suppress alias component");
   require(alias2x<0.10,"2x drive alias suppression too weak");
   std::cout<<"DRIVE alias 21 kHz: auto="<<autoAlias<<", 2x="<<alias2x<<", 4x="<<alias4x<<" (legacy native 0.419059, 4x reduction "<<juce::Decibels::gainToDecibels(alias4x/0.419059)<<" dB)\n";
  for(int mode:{1,2}){auto wet=driveSignal(mode,100,0,1500),parallel=driveSignal(mode,50,0,1500);double e=0;for(size_t i=2048;i<wet.size();++i)e=juce::jmax(e,(double)std::abs(wet[i]-parallel[i]));require(e<0.005,"dry branch not aligned to oversampling");}
  // Allocations in the converted audio path and mode reset, after all setup.
  auto converted=NamWrapper::load(file,44100,64);juce::AudioBuffer<float> b(2,64);b.clear();converted->process(b,0,64);newCount=0;countNew=true;for(int i=0;i<100;++i){b.clear();converted->process(b,0,64);}countNew=false;require(newCount==0,"resampling allocated C++ heap");
  juce::MemoryBlock state;chain.getStateInformation(state);PrimoPreNamAudioProcessor restored;restored.setStateInformation(state.getData(),(int)state.getSize());restored.prepareToPlay(44100,64);require(restored.getLatencySamples()==combined,"quality/rate state latency restore");
  b.clear();b.setSample(0,0,std::numeric_limits<float>::quiet_NaN());juce::MidiBuffer events;restored.processBlock(b,events);
  float recoveredPeak=0;for(int k=0;k<128;++k){b.clear();for(int i=0;i<64;++i)b.setSample(0,i,0.2f*(float)std::sin(juce::MathConstants<double>::twoPi*(k*64+i)/64));restored.processBlock(b,events);for(int i=0;i<64;++i){require(std::isfinite(b.getSample(0,i)),"nonfinite upstream poisoned model history");if(k>64)recoveredPeak=juce::jmax(recoveredPeak,std::abs(b.getSample(0,i)));}}
  require(recoveredPeak>0.001f,"DSP did not recover after nonfinite input");
  for(int mode:{1,2})for(const char* control:{"mix","console_bypass"}){
   const bool viaMix=juce::StringRef(control)==juce::StringRef("mix");
   PrimoPreNamAudioProcessor p;
   param(p,"drive_quality",(float)mode);param(p,"drive_amount",100);
   param(p,control,viaMix?0.0f:1.0f);
   p.prepareToPlay(48000,64);
   const int latency=p.getLatencySamples();
   require(latency>0,"dry drive removed reported latency");
   const auto dry=driveSignal(0,0,100,1500);int dryLatency=0;{PrimoPreNamAudioProcessor ref;param(ref,"drive_quality",0);param(ref,"drive_amount",100);param(ref,"mix",0);ref.prepareToPlay(48000,64);dryLatency=ref.getLatencySamples();}
   const auto wet=driveSignal(mode,100,100,1500);
   juce::AudioBuffer<float> buffer(2,64);juce::MidiBuffer midi;
   float dryError=0,wetError=0,maxWakeStep=0,referenceStep=0,previous=0;
   for(int frame=0;frame<8192;frame+=64){
    if(frame==4096)param(p,control,viaMix?100.0f:0.0f);
    buffer.clear();
    for(int i=0;i<64;++i)buffer.setSample(0,i,0.8f*(float)std::sin(juce::MathConstants<double>::twoPi*1500*(frame+i)/48000));
    p.processBlock(buffer,midi);
    require(p.getLatencySamples()==latency,"drive wake changed declared latency");
    for(int i=0;i<64;++i){
     const int n=frame+i;const auto sample=buffer.getSample(0,i);
     require(std::isfinite(sample),"drive wake produced nonfinite sample");
     if(n>=2048 && n<4096)dryError=std::max(dryError,std::abs(sample-dry[(size_t)(n-latency+dryLatency)]));
     if(n>=6144)wetError=std::max(wetError,std::abs(sample-wet[(size_t)n]));
     if(n>=4096 && n<6144){
      maxWakeStep=std::max(maxWakeStep,std::abs(sample-previous));
      referenceStep=std::max({referenceStep,
          std::abs(dry[(size_t)(n-latency+dryLatency)]-dry[(size_t)(n-latency+dryLatency-1)]),
          std::abs(wet[(size_t)n]-wet[(size_t)(n-1)])});
     }
     previous=sample;
    }
   }
   require(dryError<1e-6f && wetError<0.005f && maxWakeStep<=referenceStep+0.02f,"drive suspension or wake regression");
   std::cout<<"PASS: FIR "<<(1<<mode)<<"x "<<control<<" dry-error="<<dryError
            <<" wet-error="<<wetError<<" max-step="<<maxWakeStep<<" PDC="<<latency<<"\n";
  }
  for(double sr:{44100.0,48000.0})for(const char* control:{"mix","console_bypass"}){
   const bool viaMix=juce::String(control)=="mix";
   PrimoPreNamAudioProcessor p;
   param(p,"filter_bypass",1);param(p,"eq_bypass",1);param(p,"drive_amount",0);
   param(p,"drive_quality",2);
   param(p,control,viaMix?0.0f:1.0f);
   p.prepareToPlay(sr,64);
   require(p.loadModel(2,file).isEmpty(),"load Drive NAM fixture");
   const int latency=p.getLatencySamples();
   juce::AudioBuffer<float> block(2,64);juce::MidiBuffer events;
   constexpr int wake=4096, finish=12288;
   for(int start=0;start<finish;start+=64){
    if(start==wake)param(p,control,viaMix?100.0f:0.0f);
    for(int channel=0;channel<2;++channel)for(int i=0;i<64;++i)block.setSample(channel,i,0.2f);
    p.processBlock(block,events);
    require(p.getLatencySamples()==latency,"Drive NAM wake changed PDC");
    if(start>=2048){
     const float target=start<wake+(int)(sr*0.035)?0.2f:start>=11000?0.1f:-1.0f;
     for(int i=0;i<64;++i){
      const float sample=block.getSample(0,i);
      require(std::isfinite(sample) && sample>0.07f && sample<0.24f,"Drive NAM wake discontinuity");
      if(target>0)require(std::abs(sample-target)<0.004f,"Drive NAM dry/wake level");
     }
    }
   }
   std::cout<<"PASS: Drive NAM "<<sr<<" Hz "<<control<<" PDC="<<latency<<"\n";
  }
  for(int from:{0,1,2})for(int to:{0,1,2}){
   if(from==to)continue;
   PrimoPreNamAudioProcessor p;
   param(p,"filter_bypass",1);
   param(p,"eq_bypass",1);
   param(p,"drive_quality",(float)from);
   param(p,"drive_fixed_latency",1);
   param(p,"drive_amount",0);
   p.prepareToPlay(48000,64);
   const int latency=p.getLatencySamples();
   {TruePeakLimiter tp;tp.prepare(48000,2,1,5.0f,64,false);require(latency==61+tp.getLatency(),"fixed FIR reference latency");}

   juce::AudioBuffer<float> signal(2,64);
   juce::MidiBuffer midi;
   float error=0;
   auto sample=[](int n,int ch){return 0.2f*std::sin((float)n*(ch==0?0.045f:0.083f));};
   for(int frame=0;frame<7168;frame+=64){
    if(frame==4096){
     param(p,"drive_quality",(float)to);
    }
    for(int ch=0;ch<2;++ch)for(int i=0;i<64;++i)signal.setSample(ch,i,sample(frame+i,ch));
    p.processBlock(signal,midi);
    require(p.getLatencySamples()==latency,"reported latency changed in fixed mode");
    if(frame<2048)continue;
    for(int ch=0;ch<2;++ch)for(int i=0;i<64;++i)
     error=std::max(error,std::abs(signal.getSample(ch,i)-sample(frame+i-latency,ch)));
   }
   require(error<0.001f,"aligned mode changed musical timing");
   std::cout<<"FIXED QUALITY "<<(1<<from)<<"x -> "<<(1<<to)<<"x PDC="<<latency<<" aligned-error="<<error<<"\n";
  }
  for(int target:{1,2}){
   DriveStage switching,reference;
   switching.prepare();
   reference.prepare();
   reference.setMode(target);
   juce::AudioBuffer<float> actual(2,64),expected(2,64);
   int frame=0;
   float peakError=0.0f;
   for(int block=0;block<96;++block){
    const int count=std::array{1,37,64,5,21}[(size_t)block%5];
    if(block==48)switching.setMode(target);
    std::array<float,64> drive{},warm{};
    for(int i=0;i<count;++i){
     drive[(size_t)i]=0.02f+0.12f*(float)((frame+i)%75)/75.0f;
     warm[(size_t)i]=0.5f;
     for(int ch=0;ch<2;++ch){
      const float sample=0.26f*std::sin((float)(frame+i)*(ch==0?0.087f:0.21f));
      actual.setSample(ch,i,sample);
      expected.setSample(ch,i,sample);
     }
    }
    const bool asymmetric=(block%3)==0,legacy=(block%4)==0;
    switching.process(actual,0,count,drive,warm,asymmetric,legacy);
    reference.process(expected,0,count,drive,warm,asymmetric,legacy);
    if(block>=48)for(int ch=0;ch<2;++ch)for(int i=0;i<count;++i)
     peakError=std::max(peakError,std::abs(actual.getSample(ch,i)-expected.getSample(ch,i)));
    frame+=count;
   }
   require(peakError<1e-6f,"FIR replay differs from continuously running target");
   std::cout<<"PASS: FIR history "<<(1<<target)<<"x variable blocks peak-error="<<peakError<<"\n";
  }
  for(int from:{0,1,2})for(int to:{0,1,2}){
   if(from==to)continue;
   PrimoPreNamAudioProcessor p;
   param(p,"filter_bypass",1);param(p,"eq_bypass",1);param(p,"drive_quality",(float)from);
   param(p,"drive_amount",0);p.prepareToPlay(48000,64);
   const int oldPdc=p.getLatencySamples();
   juce::AudioBuffer<float> block(2,64);juce::MidiBuffer midi;
   float peakError=0,settledError=0;
   for(int frame=0;frame<5120;frame+=64){
    if(frame==4096){param(p,"drive_quality",(float)to);p.serviceControlUpdates();}
    for(int ch=0;ch<2;++ch)for(int i=0;i<64;++i)block.setSample(ch,i,0.2f);
    p.processBlock(block,midi);
    if(frame>=4096)for(int i=0;i<64;++i){
     const float sample=block.getSample(0,i);
     require(std::isfinite(sample),"oversampling switch nonfinite");
     const float error=std::abs(sample-0.2f);
     peakError=std::max(peakError,error);
     if(frame>=4864)settledError=std::max(settledError,error);
    }
   }
   require(peakError<0.003f,"oversampling switch lost FIR history");
   std::cout<<"QUALITY "<<(1<<from)<<"x -> "<<(1<<to)<<"x PDC "<<oldPdc<<" -> "<<p.getLatencySamples()
            <<" peak-error="<<peakError<<" settled-error="<<settledError<<"\n";
  }
  for(double sr:{44100.0,48000.0})for(const auto& selected:std::array<std::pair<int,const char*>,3>{{{0,"pre_bypass"},{1,"eq_bypass"},{3,"tape_bypass"}}}){
   PrimoPreNamAudioProcessor p;
   param(p,"filter_bypass",1);param(p,"eq_bypass",1);param(p,"drive_amount",0);
   param(p,selected.second,1);
   p.prepareToPlay(sr,64);
   require(p.loadModel(selected.first,file).isEmpty(),"load NAM fixture");
   const int latency=p.getLatencySamples();
   juce::AudioBuffer<float> signal(2,64);juce::MidiBuffer midi;
   float previous=0.2f;
   for(int start=0;start<12288;start+=64){
    if(start==4096)param(p,selected.second,0);
    for(int channel=0;channel<2;++channel)for(int i=0;i<64;++i)signal.setSample(channel,i,0.2f);
    p.processBlock(signal,midi);
    require(p.getLatencySamples()==latency,"NAM wake changed PDC");
    if(start>=2048)for(int i=0;i<64;++i){
     const float sample=signal.getSample(0,i);
     require(std::isfinite(sample) && std::abs(sample-previous)<0.02f,"NAM wake discontinuity");
     if(start<4096+(int)(sr*0.035))require(std::abs(sample-0.2f)<0.004f,"NAM dry/warmup level");
     if(start>=11000)require(std::abs(sample-0.1f)<0.004f,"NAM wet after wake");
     previous=sample;
    }
   }
   std::cout<<"PASS: NAM slot "<<selected.first<<" "<<sr<<" Hz PDC="<<latency<<"\n";
  }
  if(argc>1){
   const juce::File recurrent(juce::String::fromUTF8(argv[1]));
   require(recurrent.existsAsFile(),"missing recurrent NAM fixture");
   constexpr int wake=8192,total=16384;
   for(double sr:{44100.0,48000.0})for(const auto& selected:std::array<std::pair<int,const char*>,4>{{{0,"pre_bypass"},{1,"eq_bypass"},{2,"console_bypass"},{3,"tape_bypass"}}}){
    auto render=[&](int size,bool bypass,bool loaded){
     PrimoPreNamAudioProcessor p;
     for(auto id:{"filter_bypass","eq_bypass","tape_bypass"})param(p,id,1);
     param(p,"drive_amount",0);param(p,selected.second,bypass?1.0f:0.0f);
     p.prepareToPlay(sr,1024);
     if(loaded)require(p.loadModel(selected.first,recurrent).isEmpty(),"load recurrent NAM");
     const int latency=p.getLatencySamples();
     juce::AudioBuffer<float> block(2,size);juce::MidiBuffer midi;
     std::vector<float> output(total*2);
     for(int frame=0;frame<total;){
      if(frame==wake)param(p,selected.second,0);
      const int count=std::min(size,(frame<wake?wake:total)-frame);
      block.setSize(2,count,false,false,true);
      for(int i=0;i<count;++i){
       const int n=frame+i;
       const double t=n/sr;
       const double envelope=0.25+0.75*std::exp(-std::fmod(t,0.07)*28);
       const double phase=juce::MathConstants<double>::twoPi*t;
       block.setSample(0,i,(float)(envelope*(0.12*std::sin(phase*147)+0.04*std::sin(phase*441))));
       block.setSample(1,i,(float)(envelope*(0.09*std::sin(phase*196)+0.03*std::sin(phase*784))));
      }
      p.processBlock(block,midi);
      require(p.getLatencySamples()==latency,"recurrent NAM wake changed PDC");
      for(int i=0;i<count;++i)for(int c=0;c<2;++c){
       const float sample=block.getSample(c,i);
       require(std::isfinite(sample),"recurrent NAM wake nonfinite");
       output[(size_t)(2*(frame+i)+c)]=sample;
      }
      frame+=count;
     }
     return std::make_pair(std::move(output),latency);
    };
    const auto [bypass,latency]=render(64,true,true);
    const auto [partition,otherLatency]=render(127,true,true);
    const auto [dry,dryLatency]=render(64,true,false);
    require(latency==otherLatency && latency>=dryLatency,"recurrent NAM partition latency");
    const int delay=latency-dryLatency;
    float dryError=0,partitionError=0,wetDifference=0;
    for(int i=4096;i<total;++i)for(int c=0;c<2;++c){
     const auto j=(size_t)(2*i+c);
     const auto reference=dry[(size_t)(2*(i-delay)+c)];
     if(i<wake)dryError=std::max(dryError,std::abs(bypass[j]-reference));
     if(i>=wake)partitionError=std::max(partitionError,std::abs(bypass[j]-partition[j]));
     if(i>=14000)wetDifference=std::max(wetDifference,std::abs(bypass[j]-reference));
    }
    require(dryError<1e-5f && partitionError<0.015f && wetDifference>0.001f,"recurrent NAM dry/wake check");
    std::cout<<"PASS: LSTM slot "<<selected.first<<" "<<sr<<" Hz PDC "<<latency
             <<" dry="<<dryError<<" partition="<<partitionError<<" wet="<<wetDifference<<"\n";
   }
  }
  file.deleteFile();std::cout<<"PASS: rate conversion, partition invariance, channel isolation, measured impulse latency, antialiasing, oversampling, dry alignment, combined PDC, allocation probe, state, nonfinite input recovery\n";
 }catch(const std::exception& e){countNew=false;std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}return 0;
}
