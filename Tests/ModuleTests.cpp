#include "PluginProcessor.h"
#include "GUI/PluginEditor.h"
#include "GUI/EqIRPanel.h"
#include "GUI/Tone3000Api.h"
#include <iostream>
#include <chrono>
#include <set>
static void require(bool x,const char* msg){if(!x)throw std::runtime_error(msg);}
static void set(PrimoPreNamAudioProcessor& p,const char* id,float x){auto* a=p.apvts.getParameter(id);require(a,"missing parameter");a->setValueNotifyingHost(a->convertTo0to1(x));}
static void fill(juce::AudioBuffer<float>& b,float a,float ratio=0.25f){for(int i=0;i<b.getNumSamples();++i){b.setSample(0,i,a);b.setSample(1,i,a*ratio);}}
static void pump(){for(int i=0;i<20;++i){juce::Thread::sleep(50);juce::Timer::callPendingTimersSynchronously();}}
int main(int argc,char** argv){juce::ScopedJuceInitialiser_GUI init;try{
 if(argc==3 && juce::String(argv[1])=="--four-nam"){
  const juce::File model(juce::String::fromUTF8(argv[2]));
  PrimoPreNamAudioProcessor unit;
  constexpr int frames=127;
  unit.prepareToPlay(48000,frames);
  for(int slot=0;slot<4;++slot){
   require(unit.loadModel(slot,model).isEmpty(),"NAM load failed");
   require(unit.getModelInfo(slot).state==PrimoPreNamAudioProcessor::ModelState::ready,"NAM slot not ready");
  }
  juce::AudioBuffer<float> audio(2,frames);
  juce::MidiBuffer midi;
  using Clock=std::chrono::steady_clock;
  std::vector<double> milliseconds;
  int misses=0;
  double energy=0;
  constexpr double deadlineMs=frames*1000.0/48000.0;
  for(int block=0;block<320;++block){
   for(int i=0;i<frames;++i){
    const float signal=0.1f*std::sin((block*frames+i)*0.057f);
    audio.setSample(0,i,signal);
    audio.setSample(1,i,-0.5f*signal);
   }
   if(block>=32 && block%16==0){
    const auto order=PrimoPreNamAudioProcessor::decodeOrder((block*7)%720);
    require(unit.setSectionOrder(order),"order update failed");
   }
   const auto start=Clock::now();
   unit.processBlock(audio,midi);
   const auto elapsed=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
   if(block>=32){milliseconds.push_back(elapsed);if(elapsed>deadlineMs)++misses;}
   for(int ch=0;ch<2;++ch)for(int i=0;i<frames;++i){
    const auto sample=audio.getSample(ch,i);
    require(std::isfinite(sample),"non-finite NAM output");
    energy+=sample*sample;
   }
  }
  require(energy>1e-6,"silent four-slot render");
  std::sort(milliseconds.begin(),milliseconds.end());
  std::cout<<"Four NAM slots, 48000 Hz, 127 frames; callbacks="<<milliseconds.size()
           <<" p50_ms="<<milliseconds[milliseconds.size()/2]
           <<" p99_ms="<<milliseconds[(milliseconds.size()*99)/100]
           <<" max_ms="<<milliseconds.back()<<" deadline_ms="<<deadlineMs
           <<" late="<<misses<<" PDC="<<unit.getLatencySamples()<<"\n";
  return 0;
 }
 {
  PrimoPreNamAudioProcessor modern, legacy;
  require(modern.apvts.getRawParameterValue("drive_legacy")->load()==0,"new project should use continuous SAT");
  auto historic=modern.apvts.copyState();
  historic.setProperty("schemaVersion",4,nullptr);
  historic.removeChild(historic.getChildWithProperty("id","drive_legacy"),nullptr);
  juce::MemoryBlock state;
  auto xml=historic.createXml();
  juce::AudioProcessor::copyXmlToBinary(*xml,state);
  legacy.setStateInformation(state.getData(),(int)state.getSize());
  require(legacy.apvts.getRawParameterValue("drive_legacy")->load()==1,"legacy SAT not migrated");
  legacy.getStateInformation(state);
  modern.setStateInformation(state.getData(),(int)state.getSize());
  require(modern.apvts.getRawParameterValue("drive_legacy")->load()==1,"legacy SAT not persisted");

  {
   PrimoPreNamAudioProcessor restored;
   auto measure=[&](bool bypass){
    PrimoPreNamAudioProcessor unit;
    set(unit,"filter_bypass",1);
    set(unit,"eq_bypass",1);
    set(unit,"input_gain",-12);
    set(unit,"pre_bypass",bypass?1.f:0.f);
    unit.prepareToPlay(48000,128);
    juce::AudioBuffer<float> b(2,128);
    juce::MidiBuffer midi;
    for(int i=0;i<80;++i){fill(b,0.125f);unit.processBlock(b,midi);}
    return b.getSample(0,127);
   };
   require(std::abs(measure(true)-0.125f)<0.0001f,"PRE bypass failed unity");
   require(std::abs(measure(false)/measure(true)-std::pow(10.f,-12.f/20.f))<0.0001f,"PRE active gain");
   auto old=modern.apvts.copyState();
   old.setProperty("schemaVersion",5,nullptr);
   old.getChildWithProperty("id","drive_legacy").setProperty("value",0,nullptr);
   old.removeChild(old.getChildWithProperty("id","tuner_a4"),nullptr);
   old.removeChild(old.getChildWithProperty("id","pre_bypass"),nullptr);
   juce::AudioProcessor::copyXmlToBinary(*old.createXml(),state);
   restored.setStateInformation(state.getData(),(int)state.getSize());
   require(restored.apvts.getRawParameterValue("drive_legacy")->load()==0,"1.1 modern SAT lost");
   require(restored.apvts.getRawParameterValue("tuner_a4")->load()==440,"legacy A4");
   require(restored.apvts.getRawParameterValue("pre_bypass")->load()==0,"legacy PRE");
   for(float hz:{430.f,442.5f,450.f}){
    set(restored,"tuner_a4",hz);
    restored.getStateInformation(state);
    modern.setStateInformation(state.getData(),(int)state.getSize());
    require(modern.apvts.getRawParameterValue("tuner_a4")->load()==hz,"A4 round trip");
   }
   std::cout<<"PASS: PRE bypass, 1.1 migration, A4 session recall\n";
  }
  for(double sr:{8000.,44100.,48000.,88200.,96000.,176400.,192000.})
   for(int mode:{1,2})for(float ms:{1.f,10.f}){
    TruePeakLimiter stage;
    constexpr int block=127;
    stage.prepare(sr,2,mode,ms,block,false);
    const int latency=stage.getLatency();
    int pos=0;
    while(pos<=latency+block){
     juce::AudioBuffer<float> b(2,block);
     b.clear();
     if(pos==0)b.setSample(0,0,0.75f);
     stage.process(b,false,-2.f,100.f);
     for(int i=0;i<block;++i)
      require(b.getSample(0,i)==(pos+i==latency?0.75f:0.f),"TP bypass delay");
     pos+=block;
    }
    stage.prepare(sr,2,mode,ms,block,true);
    double cosSum=0,sinSum=0;
    int observed=0;
    for(int start=0;start<latency+4096;start+=block){
     juce::AudioBuffer<float> b(2,block);
     for(int i=0;i<block;++i){
      const float x=(start+i)%4<2?0.74f:-0.74f;
      b.setSample(0,i,x);b.setSample(1,i,x*0.5f);
     }
     stage.process(b,true,-2.f,100.f);
     for(int i=0;i<block;++i){
      const int t=start+i;
      if(t<latency+1024 || t>=latency+3072)continue;
      const float y=b.getSample(0,i);
      require(std::abs(b.getSample(1,i)-0.5f*y)<1e-5f,"TP stereo balance");
      cosSum+=y*std::cos(t*juce::MathConstants<double>::halfPi);
      sinSum+=y*std::sin(t*juce::MathConstants<double>::halfPi);
      ++observed;
     }
    }
    const double peak=2*std::hypot(cosSum,sinSum)/observed;
    require(peak>0.71 && peak<=std::pow(10.,-2./20.),"TP ceiling at Fs/4");
   }
  std::cout<<"PASS: TP 4x/8x, 7 sample rates, 1/10 ms, stereo linking and dry impulse PDC\n";
  {
   PrimoPreNamAudioProcessor first, recalled;
   set(first,"carver_advanced",1);
   for(auto item:{std::make_pair("carver_threshold_db",-33.f),std::make_pair("carver_attack_ms",23.f),
                  std::make_pair("carver_release_ms",310.f),std::make_pair("carver_q",1.6f)})
    set(first,item.first,item.second);
   juce::MemoryBlock state;
   first.getStateInformation(state);
   recalled.setStateInformation(state.getData(),(int)state.getSize());
   for(auto id:{"carver_advanced","carver_threshold_db","carver_attack_ms","carver_release_ms","carver_q"})
    require(std::abs(first.apvts.getRawParameterValue(id)->load()-recalled.apvts.getRawParameterValue(id)->load())<0.001f,"Carver state recall");
   EqIRPanel panel(recalled);
   for(auto id:{"carver_threshold_db","carver_attack_ms","carver_release_ms","carver_q"}){
    auto* slider=dynamic_cast<juce::Slider*>(panel.findChildWithID(id));
    require(slider && slider->isVisible() && panel.getLocalBounds().contains(slider->getBounds()),"Carver panel control inaccessible");
   }
   require(!panel.findChildWithID("carver_recovery")->isVisible(),"Legacy recovery overlaps advanced controls");
   if(argc==2){
    juce::File folder(juce::String::fromUTF8(argv[1]));
    require(folder.createDirectory().wasOk(),"Carver screenshot directory");
    juce::FileOutputStream output(folder.getChildFile("Carver-parametrico.png"));
    output.setPosition(0);output.truncate();
    juce::PNGImageFormat format;
    require(format.writeImageToStream(panel.createComponentSnapshot(panel.getLocalBounds()),output),"Carver screenshot");
   }
   auto old=first.apvts.copyState();old.setProperty("schemaVersion",6,nullptr);
   for(auto id:{"carver_advanced","carver_threshold_db","carver_attack_ms","carver_release_ms","carver_q"})
    old.removeChild(old.getChildWithProperty("id",id),nullptr);
   juce::AudioProcessor::copyXmlToBinary(*old.createXml(),state);
   recalled.setStateInformation(state.getData(),(int)state.getSize());
   require(recalled.apvts.getRawParameterValue("carver_advanced")->load()==0,"schema 6 Carver mode");
   std::cout<<"PASS: parametric Carver state recall and schema 6 legacy mode\n";
  }
  const auto switched=[](int blockSize,float crossfadeMs){
   PrimoPreNamAudioProcessor p;
   set(p,"filter_bypass",1);
   set(p,"eq_bypass",1);
   set(p,"route_crossfade_ms",crossfadeMs);
   p.prepareToPlay(48000,128);
   juce::MidiBuffer midi;
   require(p.setSectionOrder({0,1,2,3,5,4}),"order refused");
   std::vector<float> result;
   for(int offset=0;offset<2048;offset+=blockSize){
    juce::AudioBuffer<float> block(2,juce::jmin(blockSize,2048-offset));
    fill(block,0.125f);
    p.processBlock(block,midi);
    result.insert(result.end(),block.getReadPointer(0),block.getReadPointer(0)+block.getNumSamples());
   }
   return result;
  };
  for(float crossfadeMs:{10.f,20.f,50.f})
   require(switched(127,crossfadeMs)==switched(2048,crossfadeMs),"order fade depends on callback partition");
  const auto qualitySwitch=[](int blockSize,float crossfadeMs){
   PrimoPreNamAudioProcessor p;
   set(p,"filter_bypass",1);set(p,"eq_bypass",1);
   set(p,"drive_fixed_latency",1);set(p,"drive_amount",60);set(p,"mix",100);
   set(p,"route_crossfade_ms",crossfadeMs);
   p.prepareToPlay(48000,128);
   juce::MidiBuffer midi;
   std::vector<float> result;
   bool switchedQuality=false;
   for(int offset=0;offset<4096;offset+=blockSize){
    if(!switchedQuality && offset>=2048){set(p,"drive_quality",2);switchedQuality=true;}
    juce::AudioBuffer<float> block(2,juce::jmin(blockSize,4096-offset));
    for(int i=0;i<block.getNumSamples();++i){
     const float x=0.2f*std::sin((float)(offset+i)*0.045f);
     block.setSample(0,i,x);block.setSample(1,i,-0.5f*x);
    }
    p.processBlock(block,midi);
    result.insert(result.end(),block.getReadPointer(0),block.getReadPointer(0)+block.getNumSamples());
   }
   require(switchedQuality,"quality switch did not occur");
   return result;
  };
  // The mid-stream switch is applied at a block boundary, so compare only
  // partitions that share the 2048-sample switch instant (64/128/2048 divide it).
  for(float crossfadeMs:{10.f,20.f,50.f})
   for(int blockSize:{64,128})
    require(qualitySwitch(blockSize,crossfadeMs)==qualitySwitch(2048,crossfadeMs),"quality fade depends on callback partition");
  const auto allBypassed=[](int blockSize){
   PrimoPreNamAudioProcessor p;
   for(const char* id:{"filter_bypass","eq_bypass","console_bypass","tape_bypass","pre_bypass"})set(p,id,1);
   set(p,"gate_enabled",0);set(p,"dyn_enabled",0);set(p,"limiter_enabled",0);set(p,"drive_amount",60);
   p.prepareToPlay(48000,128);
   const int bypassLatency=p.getLatencySamples();require(bypassLatency>0,"oversampled bypass lost its compensated latency");
   juce::MidiBuffer midi;
   float error=0;
   for(int offset=0;offset<4096;offset+=blockSize){
    juce::AudioBuffer<float> block(2,juce::jmin(blockSize,4096-offset));
    for(int i=0;i<block.getNumSamples();++i){
     const float x=0.2f*std::sin((float)(offset+i)*0.045f);
     block.setSample(0,i,x);block.setSample(1,i,-0.5f*x);
    }
    p.processBlock(block,midi);
    for(int c=0;c<2;++c)for(int i=0;i<block.getNumSamples();++i){
     const int sourceIndex=offset+i-bypassLatency;const float expected=sourceIndex<0?0.f:(c==0?0.2f:-0.1f)*std::sin((float)sourceIndex*0.045f);
     error=std::max(error,std::abs(block.getSample(c,i)-expected));
    }
   }
   return error;
  };
  for(int blockSize:{64,127,2048})require(allBypassed(blockSize)<1e-6f,"fully bypassed chain changed the signal");
  const auto resumed=[](int blockSize){
   PrimoPreNamAudioProcessor p;
   for(const char* id:{"filter_bypass","eq_bypass","console_bypass","tape_bypass","pre_bypass"})set(p,id,1);
   set(p,"gate_enabled",0);set(p,"dyn_enabled",0);set(p,"limiter_enabled",0);
   p.prepareToPlay(48000,128);
   juce::MidiBuffer midi;
   std::vector<float> result;
   bool resumedModules=false;
   for(int offset=0;offset<4096;offset+=blockSize){
    if(!resumedModules && offset>=2048){
     for(const char* id:{"filter_bypass","eq_bypass","console_bypass","tape_bypass","pre_bypass"})set(p,id,0);
     resumedModules=true;
    }
    juce::AudioBuffer<float> block(2,juce::jmin(blockSize,4096-offset));
    for(int i=0;i<block.getNumSamples();++i){
     const float x=0.2f*std::sin((float)(offset+i)*juce::MathConstants<float>::twoPi*220.f/48000.f);
     block.setSample(0,i,x);block.setSample(1,i,-0.5f*x);
    }
    p.processBlock(block,midi);
    result.insert(result.end(),block.getReadPointer(0),block.getReadPointer(0)+block.getNumSamples());
   }
   require(resumedModules,"modules did not resume");
   float step=0;
   for(size_t i=1;i<result.size();++i)step=std::max(step,std::abs(result[i]-result[i-1]));
   return step;
  };
  for(int blockSize:{64,127,2048})require(resumed(blockSize)<0.03f,"bypass resume click");

  PeakLimiter limiter;
  limiter.prepare(48000);
  juce::AudioBuffer<float> constant(2,512);
  fill(constant,0.9f);
  limiter.process(constant,true,-12,100);
  const float limited=constant.getSample(0,511);
  fill(constant,0.9f);
  limiter.process(constant,false,-12,100);
  require(std::abs(constant.getSample(0,0)-limited)<1e-6f,"limiter gain discontinuity");
  require(constant.getSample(0,511)==0.9f,"limiter did not reach unity");
  std::cout<<"PASS: SAT state migration, 10/20/50 ms callback-independent order and quality fades, fully bypassed unity and click-free resume, limiter release ramp\n";
 }
 {
  auto meter=[](int position){
   PrimoPreNamAudioProcessor p;set(p,"filter_bypass",1);set(p,"eq_bypass",1);
   set(p,"limiter_enabled",1);set(p,"limiter_ceiling",-12);set(p,"limiter_quality",0);set(p,"console_bypass",1);p.prepareToPlay(48000,64);
   juce::AudioBuffer<float> block(2,2048);block.clear();block.setSample(0,position,1);
   juce::MidiBuffer midi;float best=0;p.processBlock(block,midi);best=std::max(best,p.getLimiterReductionDb());for(int i=0;i<3;++i){block.clear();p.processBlock(block,midi);best=std::max(best,p.getLimiterReductionDb());}return best;
  };
  auto reductions=[](int blockSize){
   PrimoPreNamAudioProcessor p;
   set(p,"filter_bypass",1);set(p,"eq_bypass",1);
   set(p,"gate_enabled",1);set(p,"gate_hold",0);set(p,"gate_threshold",-30);set(p,"gate_release",10);
   set(p,"dyn_enabled",1);set(p,"dyn_threshold",-36);set(p,"dyn_ratio",10);set(p,"dyn_attack",0.1f);set(p,"dyn_release",10);
   p.prepareToPlay(48000,64);
   std::array<float,2> maximum{};juce::MidiBuffer events;
   for(int at=0;at<8192;at+=blockSize){
    juce::AudioBuffer<float> block(2,blockSize);
    for(int i=0;i<blockSize;++i){
     const auto sample=at+i;
     const float value=sample<2048?0.9f:sample<6144?0.f:0.05f;
     for(int c=0;c<2;++c)block.setSample(c,i,value);
    }
    p.processBlock(block,events);
    maximum[0]=std::max(maximum[0],p.getGainReductionDb());
    maximum[1]=std::max(maximum[1],p.getGateReductionDb());
   }
   return maximum;
  };
  const auto individual=reductions(64),combined=reductions(8192);
  for(size_t i=0;i<2;++i)require(individual[i]>1 && std::abs(individual[i]-combined[i])<0.01f,"compressor/gate peak depends on callback partition");
  require(meter(0)>11.9f && std::abs(meter(0)-meter(2047))<0.01f,"lost peak reduction in first slice");
 }
 for(double rate:{44100.,48000.,96000.}){
  GateStage gate;gate.prepare(rate);juce::AudioBuffer<float> b(2,64);
  for(int k=0;k<2000;++k){fill(b,0.0001f);gate.process(b,0,64,true,-50,50,50);}
  require(b.getSample(0,63)<0.00000002f,"gate failed to close");
  for(int k=0;k<100;++k){fill(b,0.2f);gate.process(b,0,64,true,-50,50,50);}
  require(std::abs(b.getSample(0,63)-0.2f)<0.0001f,"gate failed to reopen");require(std::abs(b.getSample(1,63)/b.getSample(0,63)-0.25f)<1e-6f,"gate stereo link");
  fill(b,0.0001f);gate.process(b,0,64,true,-50,50,50);require(b.getSample(0,63)>0.000099f,"gate hold absent");
  for(int k=0;k<40;++k){fill(b,0.2f);gate.process(b,0,64,false,-50,50,50);}require(std::abs(b.getSample(0,63)-0.2f)<1e-7f,"gate bypass not unity");
  PeakLimiter lim;lim.prepare(rate);fill(b,8);lim.process(b,true,-1,100);float ceiling=juce::Decibels::decibelsToGain(-1.f);
  require(b.getMagnitude(0,64)<=ceiling+1e-6f,"limiter transient overshoot");require(std::abs(b.getSample(1,0)/b.getSample(0,0)-0.25f)<1e-6f,"limiter stereo link");
  for(int k=0;k<5000;++k){fill(b,0.1f);lim.process(b,true,-1,100);}require(std::abs(b.getSample(0,63)-0.1f)<0.00001f,"limiter release failed");
  fill(b,1.2f);lim.process(b,false,-1,100);require(b.getSample(0,0)==1.2f,"limiter bypass changed signal");
 }
 {
 PrimoPreNamAudioProcessor mono;set(mono,"filter_bypass",1);set(mono,"output_mono",1);mono.prepareToPlay(48000,64);juce::AudioBuffer<float> signal(2,64);juce::MidiBuffer events;
 auto run=[&](float left,float right){for(int block=0;block<40;++block){for(int n=0;n<64;++n){signal.setSample(0,n,left);signal.setSample(1,n,right);}mono.processBlock(signal,events);}};
 run(0.2f,-0.2f);require(signal.getMagnitude(0,64)<1e-6f,"mono sum failed anti-phase cancellation");
 run(0.2f,0.2f);require(std::abs(signal.getSample(0,63)-0.2f)<1e-3f,"mono changed centred level");
 run(0.2f,0);require(std::abs(signal.getSample(0,63)-0.1f)<1e-3f&&std::abs(signal.getSample(1,63)-0.1f)<1e-3f,"mono summing law / dual output");
 juce::MemoryBlock saved;mono.getStateInformation(saved);set(mono,"output_mono",0);mono.setStateInformation(saved.getData(),(int)saved.getSize());require(mono.apvts.getRawParameterValue("output_mono")->load()>0.5f,"mono state not recalled");
 set(mono,"output_mono",0);run(0.2f,0);require(std::abs(signal.getSample(0,63)-0.2f)<1e-3f&&std::abs(signal.getSample(1,63))<1e-6f,"stereo restore lost separation");
 auto layout=mono.getBusesLayout();layout.inputBuses.set(0,juce::AudioChannelSet::mono());layout.outputBuses.set(0,juce::AudioChannelSet::mono());require(mono.setBusesLayout(layout),"mono host layout rejected");set(mono,"output_mono",1);mono.prepareToPlay(48000,64);signal.setSize(1,64);for(int n=0;n<64;++n)signal.setSample(0,n,0.2f);mono.processBlock(signal,events);for(int i=0;i<40;++i){for(int n=0;n<64;++n)signal.setSample(0,n,0.2f);mono.processBlock(signal,events);}require(std::abs(signal.getSample(0,63)-0.2f)<1e-3f,"mono host changed level");
 std::cout<<"PASS: MONO centred unity, (L+R)/2, antiphase cancellation, stereo restoration, state recall and mono host topology\n";
 }
 PrimoPreNamAudioProcessor p;std::set<int> codes;
 for(int i=0;i<720;++i){auto order=p.decodeOrder(i);require(p.encodeOrder(order)==i,"permutation codec");codes.insert(p.encodeOrder(order));}
 require(codes.size()==720&&!p.setSectionOrder({0,1,1,3,4,5}),"invalid or duplicate routing accepted");
 set(p,"filter_bypass",1);set(p,"midGain",12);set(p,"midFreq",1000);set(p,"drive_amount",85);p.prepareToPlay(48000,64);juce::MidiBuffer midi;juce::AudioBuffer<float> b(2,64);
 auto measure=[&](){double sum=0;for(int block=0;block<100;++block){for(int i=0;i<64;++i){float x=0.1f*std::sin((block*64+i)*juce::MathConstants<float>::twoPi*1000/48000);b.setSample(0,i,x);b.setSample(1,i,x*0.25f);}p.processBlock(b,midi);if(block>80)for(int i=0;i<64;++i)sum+=b.getSample(0,i)*b.getSample(0,i);}return sum;};
 double before=measure();require(p.setSectionOrder({0,1,4,2,3,5}),"set order failed");double after=measure();require(std::abs(before-after)>1,"routing changed picture but not DSP");
 set(p,"input_gain",12);p.setSectionOrder({0,1,2,3,4,5});before=measure();p.setSectionOrder({4,0,1,2,3,5});after=measure();require(std::abs(before-after)>1,"PRE remains fixed in DSP");set(p,"input_gain",0);
 set(p,"drive_quality",1);p.serviceControlUpdates();int latency=p.getTotalPdcLatency();require(latency>0,"FIR latency fixture missing");
 for(int code=0;code<720;++code){p.setSectionOrder(p.decodeOrder(code));for(int k=0;k<12;++k){fill(b,0.05f);p.processBlock(b,midi);for(int c=0;c<2;++c)for(int n=0;n<64;++n)require(std::isfinite(b.getSample(c,n)),"nonfinite reordered chain");}p.syncLatency();require(p.getTotalPdcLatency()==latency,"order changed aggregate PDC");}
 set(p,"gate_enabled",1);set(p,"gate_threshold",-63);set(p,"limiter_enabled",1);set(p,"limiter_ceiling",-2);p.setSectionOrder({5,4,3,2,1,0});juce::MemoryBlock state;p.getStateInformation(state);PrimoPreNamAudioProcessor restored;restored.setStateInformation(state.getData(),(int)state.getSize());require(restored.getSectionOrder()==p.getSectionOrder()&&restored.apvts.getRawParameterValue("gate_threshold")->load()==-63&&restored.apvts.getRawParameterValue("limiter_enabled")->load()>0.5f,"state lost order/gate/limiter");
 auto xml=juce::AudioProcessor::getXmlFromBinary(state.getData(),(int)state.getSize());auto tree=juce::ValueTree::fromXml(*xml);for(auto id:{"gate_enabled","gate_threshold","gate_hold","gate_release","limiter_enabled","limiter_ceiling","limiter_release","section_order"})tree.removeChild(tree.getChildWithProperty("id",id),nullptr);auto legacy=tree.createXml();juce::AudioProcessor::copyXmlToBinary(*legacy,state);restored.setStateInformation(state.getData(),(int)state.getSize());require(restored.getSectionOrder()==PrimoPreNamAudioProcessor::SectionOrder{0,1,2,3,4,5}&&restored.apvts.getRawParameterValue("gate_enabled")->load()==0&&restored.apvts.getRawParameterValue("limiter_enabled")->load()==0,"legacy defaults not preserved");
 std::cout<<"PASS: gate open/hold/close/bypass, limiter transient ceiling/stereo/release/bypass at 44.1/48/96k, all 720 orders finite and PDC invariant, audible noncommutativity, state and legacy migration\n";
 require(PrimoPreNamAudioProcessor::modelNameSuggestsCabinet("Marshall Amp+Cab 4x12.nam",{}),"amp+cab filename heuristic failed");
 require(PrimoPreNamAudioProcessor::modelNameSuggestsCabinet("Fender Twin Combo Rev.nam",{}),"combo filename heuristic failed");
 require(PrimoPreNamAudioProcessor::modelNameSuggestsCabinet("capture.nam","recorded amp + cab, close mic"),"amp+cab metadata heuristic failed");
 require(!PrimoPreNamAudioProcessor::modelNameSuggestsCabinet("JCM800 Head.nam","Marshall head only"),"head-only capture falsely flagged as cabinet");
 require(!PrimoPreNamAudioProcessor::modelNameSuggestsCabinet("Clean DI preamp.nam",{}),"plain preamp falsely flagged as cabinet");
 require(!p.isDoubleCabinetRisk(),"double-cabinet risk raised without IR/Amp conditions");
 {primo::tone::Reply reply;reply.status=200;reply.body=juce::JSON::parse("{\"access_token\":\"a\",\"expires_in\":3600,\"refresh_token\":\"r123\"}");
  require(primo::tone::pollState(reply)==primo::tone::PollState::success,"Tone3000 token reply not classified successful");
  require(primo::tone::refreshToken(reply)=="r123","Tone3000 refresh token not captured");
  require(primo::tone::refreshUrl("cid","r123").toString(true).contains("grant_type=refresh_token"),"Tone3000 refresh grant URL wrong");
  require(primo::tone::refreshToken(primo::tone::Reply{}).isEmpty(),"empty Tone3000 reply yielded a refresh token");}
 {EqIRPanel panel(p);juce::Button* power=nullptr;for(auto* child:panel.getChildren())if(child->getComponentID()=="eq_bypass")power=dynamic_cast<juce::Button*>(child);require(power,"EQ power absent");power->setToggleState(true,juce::sendNotification);require(p.apvts.getRawParameterValue("eq_bypass")->load()>0.5f,"EQ power not bound");power->setToggleState(false,juce::sendNotification);require(p.apvts.getRawParameterValue("eq_bypass")->load()<0.5f,"EQ power cannot turn on");}
 p.resetPreset();p.prepareToPlay(48000,64);p.clearClip();set(p,"gate_enabled",1);set(p,"limiter_enabled",1);
 std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());auto* ui=dynamic_cast<PrimoPreNamAudioProcessorEditor*>(editor.get());require(ui,"editor unavailable");ui->setSize(1774,886);ui->setVisible(true);pump();
 juce::Button* modeButton=nullptr;for(auto* c:ui->getChildren())if(c->getComponentID()=="output_mono")modeButton=dynamic_cast<juce::Button*>(c);
 require(modeButton&&ui->getComponentAt(modeButton->getBounds().getCentre())==modeButton,"mono selector is covered by fader");modeButton->setToggleState(true,juce::sendNotification);require(p.apvts.getRawParameterValue("output_mono")->load()>0.5f,"mono selector attachment missing");modeButton->setToggleState(false,juce::sendNotification);
 for(int width:{1064,1420,1774}){ui->setSize(width,juce::roundToInt(width*886.f/1774));for(int section=0;section<6;++section)require(ui->getComponentAt(ui->sectionHeaderBounds(section).getCentre())->getComponentID()=="drag-section-"+juce::String(section),"drag header blocked by another control");}ui->setSize(1774,886);
 auto from=ui->sectionHeaderBounds(4).getCentre().toFloat(),to=ui->sectionHeaderBounds(0).getCentre().toFloat();auto now=juce::Time::getCurrentTime();
 auto event=[&](juce::Point<float> pos,bool dragged){return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),pos,juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),1,0,0,0,0,ui,ui,now,from,now,1,dragged);};
 ui->mouseDown(event(from,false));ui->mouseDrag(event(to,true));ui->mouseUp(event(to,true));require(p.getSectionOrder()==PrimoPreNamAudioProcessor::SectionOrder{4,0,1,2,3,5},"header drag did not change audio order");require(ui->sectionHeaderBounds(4).getX()<ui->sectionHeaderBounds(0).getX(),"header drag did not move visual section");
 pump();for(auto* c:ui->getChildren())if(c->getComponentID()=="trim")require(c->getX()<ui->sectionHeaderBounds(0).getX(),"controls detached from dragged section");
 juce::Component* doubleCabWarning=nullptr;for(auto* c:ui->getChildren())if(c->getComponentID()=="double-cab-warning")doubleCabWarning=c;
 require(doubleCabWarning&&!doubleCabWarning->isVisible(),"double-cabinet warning missing or visible by default");
 require(doubleCabWarning->getX()==ui->sectionHeaderBounds(5).getX()-7,"double-cabinet warning detached from IR/Tape section");
 auto shot=[&](const char* name){if(argc<2)return;auto folder=juce::File(juce::String(argv[1]));folder.createDirectory();juce::FileOutputStream out(folder.getChildFile(name));out.setPosition(0);out.truncate();juce::PNGImageFormat png;require(png.writeImageToStream(ui->createComponentSnapshot(ui->getLocalBounds()),out),"screenshot failed");};shot("Banco-drag.png");
 p.setSectionOrder({0,1,2,3,4,5});pump();shot("Banco-modular.png");
 std::cout<<"PASS: mouse header drag moves sections, controls and audio order\n";
 if(argc>2){auto catalog=p.getPresetCatalog();int checked=0;std::set<std::string> ids;
  for(int index=0;index<catalog.size();++index){auto e=catalog[index];require(ids.insert(e["id"].toString().toStdString()).second,"duplicate preset ID");if(e["origin"].toString()!="Amplificatori"&&e["origin"].toString()!="Pedali")continue;
   auto result=p.applyCatalogPreset(index);if(result.failed())throw std::runtime_error((e["name"].toString()+": "+result.getErrorMessage()).toStdString());
   require(p.getModelInfo(2).state==PrimoPreNamAudioProcessor::ModelState::ready,"amp NAM not ready");p.prepareToPlay(48000,64);p.clearClip();
   for(int block=0;block<8;++block){for(int n=0;n<64;++n){float x=0.1f*std::sin((block*64+n)*0.12f);b.setSample(0,n,x);b.setSample(1,n,x*0.4f);}p.processBlock(b,midi);for(int ch=0;ch<2;++ch)for(int n=0;n<64;++n)require(std::isfinite(b.getSample(ch,n))&&std::abs(b.getSample(ch,n))<=0.891252f,"amp preset invalid or ceiling exceeded");}
   if(checked==0){pump();shot("Banco-amp.png");}
   ++checked;std::cout<<"AMP PASS "<<e["id"].toString()<<std::endl;
  }require(checked==744,"amp preset coverage mismatch");std::cout<<"PASS: 744 amplifier and pedal presets actually loaded and processed at 48k with finite stereo output and limiter ceiling\n";
 }
 }catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<std::endl;return 1;}return 0;
}

