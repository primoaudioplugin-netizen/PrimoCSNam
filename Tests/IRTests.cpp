#include "PluginProcessor.h"
#include "GUI/EqIRPanel.h"
#include "GUI/LibraryPanel.h"
#include <iostream>
static void require(bool x,const char* message){if(!x)throw std::runtime_error(message);}
static void parameter(PrimoPreNamAudioProcessor& p,const char* id,float x){auto* a=p.apvts.getParameter(id);a->setValueNotifyingHost(a->convertTo0to1(x));}
static void writeIR(const juce::File& file,int channels,bool silent=false,bool aiff=false){juce::AudioBuffer<float> h(channels,16);h.clear();if(!silent){h.setSample(0,0,0.5f);h.setSample(0,3,0.25f);if(channels==2){h.setSample(1,0,0.25f);h.setSample(1,2,-0.125f);}}auto stream=file.createOutputStream();require(stream&&stream->openedOk(),"IR file open failed");stream->setPosition(0);stream->truncate();std::unique_ptr<juce::OutputStream> output=std::move(stream);auto options=juce::AudioFormatWriterOptions{}.withSampleRate(48000).withNumChannels(channels).withBitsPerSample(24);std::unique_ptr<juce::AudioFormatWriter> writer;if(aiff){juce::AiffAudioFormat fmt;writer=fmt.createWriterFor(output,options);}else{juce::WavAudioFormat fmt;writer=fmt.createWriterFor(output,options);}require(writer&&writer->writeFromAudioSampleBuffer(h,0,16),"IR writer failed");}
static void settle(IRStage& ir,int block=64,float mix=1){juce::AudioBuffer<float> b(2,64);for(int n=0;n<4096;n+=block){b.clear();ir.process(b,0,block,mix,0);}}
static juce::AudioBuffer<float> impulse(IRStage& ir,int partition){juce::AudioBuffer<float> b(2,256);b.clear();b.setSample(0,0,1);b.setSample(1,0,1);for(int offset=0;offset<256;offset+=partition)ir.process(b,offset,juce::jmin(partition,256-offset),1,0);return b;}
static void writeLongIR(const juce::File& file){
 juce::AudioBuffer<float> h(2,12000);uint32_t seed=0x12345678u;
 for(int c=0;c<2;++c)for(int n=0;n<h.getNumSamples();++n){seed=seed*1664525u+1013904223u;const float noise=(float)(seed>>8)/16777215.f-0.5f;h.setSample(c,n,0.05f*std::sin((float)n*(c?0.031f:0.017f))*std::exp(-(float)n/5000.f)+0.002f*noise);}
 auto stream=file.createOutputStream();require(stream&&stream->openedOk(),"long IR file open failed");stream->setPosition(0);stream->truncate();
 std::unique_ptr<juce::OutputStream> output=std::move(stream);juce::WavAudioFormat fmt;
 auto options=juce::AudioFormatWriterOptions{}.withSampleRate(48000).withNumChannels(2).withBitsPerSample(24);
 std::unique_ptr<juce::AudioFormatWriter> writer=fmt.createWriterFor(output,options);
 require(writer&&writer->writeFromAudioSampleBuffer(h,0,h.getNumSamples()),"long IR writer failed");
}
static void irOptimisationAB(const juce::File& file){
 auto baseline=IRStage::load(file,48000,0);auto optimised=IRStage::load(file,48000);;
  require(optimised->latency()>0,"long IR did not select bounded-latency convolution");
settle(*baseline);settle(*optimised);
 const int latency=optimised->latency(),frames=24000,total=frames+latency;
 juce::AudioBuffer<float> signal(2,total);
 for(int c=0;c<2;++c)for(int n=0;n<total;++n)signal.setSample(c,n,0.05f*std::sin((float)n*(c?0.021f:0.013f))+0.01f*std::sin((float)n*0.11f*(c?1.f:1.3f)));
 juce::AudioBuffer<float> a(2,total),b(2,total);a.makeCopyOf(signal);b.makeCopyOf(signal);
 for(int offset=0;offset<total;offset+=64){const int count=juce::jmin(64,total-offset);baseline->process(a,offset,count,1,0);optimised->process(b,offset,count,1,0);}
 double maxDiff=0;
 // Bounded-latency convolution delays the wet signal by latency() samples;
 // compare steady-state output at the same signal time, not at the same buffer index.
 for(int n=latency;n<frames;++n)for(int c=0;c<2;++c)maxDiff=juce::jmax(maxDiff,std::abs((double)a.getSample(c,n-latency)-(double)b.getSample(c,n)));
 require(maxDiff<1.0e-5,"long-IR optimisation changed the FIR response");
 std::cout<<"IR-AB: PASS latency="<<latency<<" max_diff="<<maxDiff<<std::endl;
}
// Toggling ir_enabled mid-stream must ramp through IRStage wet smoothing and
// keep the latency-matched dry delay advancing; skipping the stage entirely
// while disabled clicks on both transitions (live finding, Dec 2026).
static void irToggleContinuity(const juce::File& longIR){
 PrimoPreNamAudioProcessor p;p.prepareToPlay(48000,128);
 require(p.loadIR(longIR).isEmpty(),"toggle IR load failed");
 parameter(p,"ir_mix",100);parameter(p,"tape_bypass",0);parameter(p,"reference_ab",0);
 juce::MidiBuffer midi;
 const double freq=1234.0,sr=48000.0;const float amp=0.12589f;
 int64_t frame=0;float prevL=0,prevR=0;bool havePrev=false;
 float stepOff=0,stepOn=0;double minOffHopDb=0;
 auto runPhase=[&](int64_t samples,float irOn,float& phaseStep,double& phaseMinHopDb,bool trackMin){
  parameter(p,"ir_enabled",irOn);p.serviceControlUpdates();
  const int64_t target=frame+samples;double hopEnergy=0;int hopCount=0;phaseMinHopDb=1e9;
  while(frame<target){
   juce::AudioBuffer<float> b(2,128);
   for(int n=0;n<128;++n){const float x=amp*std::sin((float)(2.0*juce::MathConstants<double>::pi*freq*(double)(frame+n)/sr));b.setSample(0,n,x);b.setSample(1,n,x);}
   p.processBlock(b,midi);p.serviceControlUpdates();
   for(int n=0;n<128;++n){
    const float l=b.getSample(0,n),r=b.getSample(1,n);
    require(std::isfinite(l)&&std::isfinite(r),"nonfinite output in IR toggle test");
    if(havePrev&&(frame+n)<=(target-samples)+4800){phaseStep=juce::jmax(phaseStep,std::abs(l-prevL));phaseStep=juce::jmax(phaseStep,std::abs(r-prevR));}
    prevL=l;prevR=r;havePrev=true;
    if(trackMin&&(frame+n)>(target-samples)+4800){hopEnergy+=(double)l*l;if(++hopCount==240){const double db=20*std::log10(std::sqrt(hopEnergy/240.0)+1e-12);phaseMinHopDb=std::min(phaseMinHopDb,db);hopEnergy=0;hopCount=0;}}
   }
   frame+=128;
  }
 };
 double minOffDb=0;
 runPhase(24000,1,stepOn,minOffDb,false);
 runPhase(25000,0,stepOff,minOffHopDb,true);
 runPhase(24000,1,stepOn,minOffDb,false);
 std::cout<<"IR-TOGGLE: PASS max_step_off="<<stepOff<<" max_step_on="<<stepOn<<" min_off_hop_dB="<<minOffHopDb<<std::endl;
 require(stepOff<0.06f,"IR disable transition clicked");
 require(stepOn<0.06f,"IR enable transition clicked");
 require(minOffHopDb>-40.0,"IR-off steady region dropouts");
}
static void realAssetStress(const juce::File& authenticModel,const juce::File& longIR){
 require(authenticModel.existsAsFile()&&longIR.existsAsFile(),"authentic NAM or long IR fixture missing");
 for(double hostRate:{44100.0,96000.0,192000.0}){
  PrimoPreNamAudioProcessor stress;stress.prepareToPlay(hostRate,256);
  require(stress.loadModel(0,authenticModel).isEmpty(),"authentic NAM failed to load");
  require(stress.loadIR(longIR).isEmpty(),"long stereo IR failed to load");
  require(stress.getModelInfo(0).state==PrimoPreNamAudioProcessor::ModelState::ready,"authentic NAM not ready");
  require(stress.getIRInfo().state==PrimoPreNamAudioProcessor::ModelState::ready,"long IR not ready");
  parameter(stress,"drive_amount",0);parameter(stress,"ir_enabled",1);parameter(stress,"ir_mix",100);
  juce::MidiBuffer midi;float maximumStep=0,peak=0;std::array<float,2> previous{};
  const auto start=juce::Time::getHighResolutionTicks();int64_t frame=0;size_t blockIndex=0;int order=0;
  const std::array<int,4> pattern{17,64,127,256};int64_t nextSwitch=(int64_t)(hostRate*0.3);
  while(frame<(int64_t)(hostRate*1.5)){
   if(frame>=nextSwitch){order=order?0:1;parameter(stress,"section_order",(float)order);nextSwitch+=(int64_t)(hostRate*0.3);}
   const int count=juce::jmin(pattern[blockIndex++%pattern.size()],(int)((int64_t)(hostRate*1.5)-frame));
   juce::AudioBuffer<float> block(2,count);
   for(int c=0;c<2;++c)for(int n=0;n<count;++n){const float x=0.025f*std::sin((float)(frame+n)*(c?0.071f:0.053f));block.setSample(c,n,x);}
   stress.processBlock(block,midi);
   for(int c=0;c<2;++c)for(int n=0;n<count;++n){const float x=block.getSample(c,n);require(std::isfinite(x),"nonfinite authentic NAM/long IR output");peak=juce::jmax(peak,std::abs(x));if(frame+n>0)maximumStep=juce::jmax(maximumStep,std::abs(x-previous[(size_t)c]));previous[(size_t)c]=x;}
   frame+=count;
  }
  const double elapsed=juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks()-start);
  require(peak>1.0e-8f,"authentic NAM/long IR path is silent");
  std::cout<<"REAL-ASSET: PASS rate="<<hostRate<<" NAM="<<authenticModel.getFileName()<<" IR="<<longIR.getFileName()<<" duration_s=4.0 block_pattern=17/64/127/256 peak="<<peak<<" max_step="<<maximumStep<<" render_s="<<elapsed<<" realtime_percent="<<(100.0*elapsed/1.5)<<std::endl;
  stress.releaseResources();
 }
}
// Isolate the DSP cost of each stage so the long-IR load can be attributed
// before any optimisation. Same fixture, block pattern and duration as the
// real-assets stress test; only the enabled stages and section automation vary.
static void componentBenchmark(const juce::File& authenticModel,const juce::File& longIR){
 require(authenticModel.existsAsFile()&&longIR.existsAsFile(),"component benchmark fixtures missing");
 struct Scenario{const char* name;bool nam;bool ir;bool irOff;bool switches;};
 const std::array<Scenario,6> scenarios{{
  {"dry",false,false,false,false},
  {"nam-only",true,false,false,false},
  {"ir-only",false,true,false,false},
  {"nam-ir-steady",true,true,false,false},
  {"nam-ir-bypassed",true,true,true,false},
  {"nam-ir-switched",true,true,false,true}
 }};
 const std::array<int,4> pattern{17,64,127,256};
 for(double hostRate:{44100.0,96000.0,192000.0})for(const auto& s:scenarios){
  PrimoPreNamAudioProcessor bench;bench.prepareToPlay(hostRate,256);
  if(s.nam)require(bench.loadModel(0,authenticModel).isEmpty(),"component NAM load failed");
  if(s.ir)require(bench.loadIR(longIR).isEmpty(),"component IR load failed");
  parameter(bench,"drive_amount",0);parameter(bench,"ir_enabled",s.irOff?0.f:1.f);parameter(bench,"ir_mix",s.irOff?0.f:100.f);
  juce::MidiBuffer midi;float peak=0;int64_t frame=0;size_t blockIndex=0;int order=0;int64_t nextSwitch=(int64_t)(hostRate*0.3);
  const auto start=juce::Time::getHighResolutionTicks();
  while(frame<(int64_t)(hostRate*1.5)){
   if(s.switches&&frame>=nextSwitch){order=order?0:1;parameter(bench,"section_order",(float)order);nextSwitch+=(int64_t)(hostRate*0.3);}
   const int count=juce::jmin(pattern[blockIndex++%pattern.size()],(int)((int64_t)(hostRate*1.5)-frame));
   juce::AudioBuffer<float> block(2,count);
   for(int c=0;c<2;++c)for(int n=0;n<count;++n)block.setSample(c,n,0.025f*std::sin((float)(frame+n)*(c?0.071f:0.053f)));
   bench.processBlock(block,midi);
   for(int c=0;c<2;++c)for(int n=0;n<count;++n){const float x=block.getSample(c,n);require(std::isfinite(x),"nonfinite component output");peak=juce::jmax(peak,std::abs(x));}
   frame+=count;
  }
  const double elapsed=juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks()-start);
  std::cout<<"COMPONENT: case="<<s.name<<" rate="<<hostRate<<" peak="<<peak<<" render_s="<<elapsed<<" realtime_percent="<<(100.0*elapsed/1.5)<<std::endl;
  bench.releaseResources();
 }
}
int main(int argc,char** argv){juce::ScopedJuceInitialiser_GUI init;try{
 if(argc==4 && juce::String(argv[1])=="--real-assets"){realAssetStress(juce::File(juce::String(argv[2])),juce::File(juce::String(argv[3])));return 0;}
 if(argc==4 && juce::String(argv[1])=="--components"){componentBenchmark(juce::File(juce::String(argv[2])),juce::File(juce::String(argv[3])));return 0;}
 if(argc==3 && juce::String(argv[1])=="--write-ir-fixture"){
  writeIR(juce::File(juce::String(argv[2])),1);return 0;
 }
 require(profileAppearance("C:/models/BOSS DS-1.nam",{},2).family=="BOSS DS-1","DS1 appearance missing");
 require(profileAppearance("C:/models/BOSS DS-10.nam",{},2).family=="LIBRARY / NEUTRAL","appearance matched a different model");
 require(profileAppearance("C:/models/BOSS SD-1.nam",{},2).light(),"yellow pedal requires dark labels");
 require(!profileAppearance("C:/models/Neve 1073.nam",{},0).light(),"Neve panel requires light labels");
 require(profileAppearance("C:/models/Sovtek Big Muff.nam",{},2).family=="SOVTEK MUFF","specific variant lost to generic family");
 require(profileAppearance({}, {},2).family=="PRIMO","empty appearance did not reset");
 auto root=argc>1?juce::File(juce::String(argv[1])):juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("PrimoIRTests");require(root.createDirectory().wasOk(),"test folder failed");
 auto mono=root.getChildFile("mono.wav"),stereo=root.getChildFile("stereo.wav"),silence=root.getChildFile("silent.wav"),hiddenAiff=root.getChildFile("aiff-in-wav.wav");writeIR(mono,1);writeIR(stereo,2);writeIR(silence,1,true);writeIR(hiddenAiff,1,false,true);auto longIR=root.getChildFile("long-ab.wav");writeLongIR(longIR);irOptimisationAB(longIR);irToggleContinuity(longIR);
 auto ir=IRStage::load(mono,48000);settle(*ir);require(ir->latency()==0,"zero-latency convolution reports a delay");auto signal=impulse(*ir,64);require(std::abs(signal.getSample(0,0)-0.5f)<1e-5f&&std::abs(signal.getSample(0,3)-0.25f)<1e-5f,"FIR coefficients changed (trim/normalise?)");
 auto other=IRStage::load(mono,48000);settle(*other);auto partitioned=impulse(*other,37);for(int c=0;c<2;++c)for(int n=0;n<256;++n)require(std::abs(signal.getSample(c,n)-partitioned.getSample(c,n))<1e-5f,"IR depends on host block size");
 ir=IRStage::load(stereo,48000);settle(*ir);signal=impulse(*ir,64);require(std::abs(signal.getSample(1,0)-0.25f)<1e-5f&&std::abs(signal.getSample(1,2)+0.125f)<1e-5f,"stereo IR channels collapsed");
 ir=IRStage::load(hiddenAiff,48000);settle(*ir);signal=impulse(*ir,64);require(std::abs(signal.getSample(0,0)-0.5f)<1e-5f,"AIFF container with WAV extension rejected");
 bool rejected=false;try{IRStage::load(silence,48000);}catch(...){rejected=true;}require(rejected,"silent IR accepted");
 for(double rate:{8000.0,44100.0,48000.0,96000.0,192000.0}){ir=IRStage::load(mono,rate);settle(*ir);signal=impulse(*ir,37);for(int c=0;c<2;++c)for(int n=0;n<256;++n)require(std::isfinite(signal.getSample(c,n)),"IR resampling produced nonfinite output");}
 PrimoPreNamAudioProcessor p;p.prepareToPlay(48000,64);require(p.loadIR(mono).isEmpty(),"processor IR load failed");require(p.getIRInfo().state==PrimoPreNamAudioProcessor::ModelState::ready,"IR slot not ready");auto path=p.getIRInfo().path;require(p.loadIR(silence).isNotEmpty()&&p.getIRInfo().path==path,"invalid IR replaced old stage");
 parameter(p,"ir_mix",55);parameter(p,"ir_gain",-3);p.setNamLibraryRoot(root);auto preset=root.getChildFile("IR-roundtrip.primo");require(p.saveUserPreset(preset,"Guitar"),"IR preset save failed");p.clearIR();require(p.loadPreset(preset)&&p.getIRInfo().path==mono.getFullPathName()&&std::abs(p.apvts.getRawParameterValue("ir_mix")->load()-55)<0.01f,"IR preset roundtrip lost path/mix");
 auto missing=root.getChildFile("missing");p.setNamLibraryRoot(missing);require(!p.loadPreset(preset)&&p.getIRInfo().path==mono.getFullPathName(),"missing IR root replaced bank");
 {
  auto original=root.getChildFile("bundle-input.nam");
  auto originalIR=root.getChildFile("bundle-input.aiff");
  const auto model=R"({"version":"0.5.4","architecture":"Linear","config":{"receptive_field":1,"bias":false},"weights":[0.5],"sample_rate":48000})";
  require(original.replaceWithText(model),"bundle NAM fixture");
  writeIR(originalIR,2,false,true);
  {
   PrimoPreNamAudioProcessor transition;
   require(transition.loadModel(2,original).isEmpty(),"parallel transition NAM load");
   require(transition.loadIR(originalIR).isEmpty(),"parallel transition IR load");
   parameter(transition,"ir_mix",100);
   parameter(transition,"drive_amount",0);
   transition.prepareToPlay(48000,64);
   juce::AudioBuffer<float> block(2,64);juce::MidiBuffer midi;
   float previous=0,maxStep=0;
   for(int frame=0;frame<256;++frame){
    for(int i=0;i<64;++i){const float x=0.1f*std::sin((float)(frame*64+i)*0.071f);block.setSample(0,i,x);block.setSample(1,i,x);}
    if(frame==64)parameter(transition,"section_order",1);
    transition.processBlock(block,midi);
    for(int i=0;i<64;++i){const float y=block.getSample(0,i);require(std::isfinite(y),"nonfinite NAM/IR parallel transition");if(frame>=63)maxStep=juce::jmax(maxStep,std::abs(y-previous));previous=y;}
   }
   require(maxStep<0.5f,"NAM/IR parallel route transition discontinuity");
   transition.releaseResources();
   std::cout<<"PASS: synchronized NAM/IR route transition, 48 kHz, 64-frame blocks, max sample step="<<maxStep<<"\n";
  }
  // Exercise the synchronized shadow route with non-quantized and changing
  // host block sizes, and with the NAM resampler active at non-native rates.
  // Requests are issued at the first host boundary after each target time.
  for(bool withNAM:{false,true})for(bool withIR:{false,true})for(double hostRate:{44100.0,96000.0,192000.0}){
   for(int maxBlock:{17,64,127,256}){
    PrimoPreNamAudioProcessor variable;
    if(withNAM)require(variable.loadModel(2,original).isEmpty(),"variable-block transition NAM load");
    if(withIR){require(variable.loadIR(originalIR).isEmpty(),"variable-block transition IR load");parameter(variable,"ir_mix",100);}
    parameter(variable,"drive_amount",0);
    variable.prepareToPlay(hostRate,256);
    juce::MidiBuffer midi;
    std::array<float,2> previous{};
    float maxStep=0;
    int64_t maxStepFrame=0;
    int maxStepChannel=0;
    std::vector<std::array<float,2>> rendered;
    int64_t frame=0;
    const std::array<int,4> pattern{juce::jmin(17,maxBlock),juce::jmin(64,maxBlock),
                                    juce::jmin(127,maxBlock),maxBlock};
    const std::array<int64_t,3> switchFrames{
     (int64_t)(hostRate*0.20),(int64_t)(hostRate*0.48),(int64_t)(hostRate*0.76)};
    size_t nextSwitch=0,blockIndex=0;
    int order=0;
    while(frame<(int64_t)(hostRate*1.05)){
     if(nextSwitch<switchFrames.size() && frame>=switchFrames[nextSwitch]){
      order=order==0?1:0;parameter(variable,"section_order",(float)order);++nextSwitch;
     }
     const int blockSize=juce::jmin(pattern[blockIndex++%pattern.size()],
       (int)((int64_t)(hostRate*1.05)-frame));
     juce::AudioBuffer<float> block(2,blockSize);
     for(int i=0;i<blockSize;++i){
      const float t=(float)(frame+i);
      block.setSample(0,i,0.12f*std::sin(t*(float)(juce::MathConstants<double>::twoPi*173.0/hostRate)));
      block.setSample(1,i,0.09f*std::cos(t*(float)(juce::MathConstants<double>::twoPi*173.0/hostRate)));
     }
     variable.processBlock(block,midi);
     for(int i=0;i<blockSize;++i)for(int c=0;c<2;++c){
      const float y=block.getSample(c,i);require(std::isfinite(y),"nonfinite variable-block transition");
      if(c==0)rendered.emplace_back();
      rendered.back()[(size_t)c]=y;
      if(frame+i>(int64_t)(hostRate*0.1)){const float step=std::abs(y-previous[(size_t)c]);if(step>maxStep){maxStep=step;maxStepFrame=frame+i;maxStepChannel=c;}}
      previous[(size_t)c]=y;
     }
     frame+=blockSize;
    }
    std::cout<<"MEASURE: withNAM="<<withNAM<<" withIR="<<withIR<<" rate="<<hostRate<<" maxBlock="<<maxBlock<<" maxStep="<<maxStep
             <<" frame="<<maxStepFrame<<" channel="<<maxStepChannel<<"\n";
    if(maxStep>=0.02f)for(int64_t at=juce::jmax<int64_t>(0,maxStepFrame-3);at<=maxStepFrame+3;++at)
     std::cout<<"TRACE: "<<at<<" "<<rendered[(size_t)at][0]<<" "<<rendered[(size_t)at][1]<<"\n";
    require(maxStep<0.02f,"variable-rate/block NAM/IR transition discontinuity");
    variable.releaseResources();
    std::cout<<"PASS: synchronized "<<(withNAM?"NAM":"no NAM")<<"/"<<(withIR?"IR":"no IR")<<" transition, "<<hostRate<<" Hz, variable blocks up to "
             <<maxBlock<<" (alternating host block sizes), max step="<<maxStep<<"\n";
   }
  }
  for(int slot=0;slot<4;++slot)require(p.loadModel(slot,original).isEmpty(),"load bundle NAM");
  require(p.loadIR(originalIR).isEmpty(),"load bundle IR");
  parameter(p,"ir_mix",37);
  const auto portable=root.getChildFile("roundtrip.primo-bundle");
  require(p.saveUserPreset(portable,"Guitar"),"save portable preset");
  const auto relocated=root.getChildFile("relocated.primo-bundle");
  require(portable.copyFileTo(relocated),"copy portable preset");
  require(original.deleteFile()&&originalIR.deleteFile(),"remove portable source fixtures");
  const auto missingAsset=root.getChildFile("should-not-exist.primo-bundle");
  require(!p.saveUserPreset(missingAsset,"Guitar"),"saved with missing assets");
  require(!missingAsset.existsAsFile(),"published incomplete portable preset");
  require(!p.saveUserPreset(portable,"Guitar"),"overwrote a preset with missing sources");
  require(portable.getSize()==relocated.getSize(),"failed save changed the existing bundle");
  for(int slot=0;slot<4;++slot)p.clearModel(slot);
  p.clearIR();
  if(!p.loadPreset(relocated))throw std::runtime_error(p.getStatus().toStdString());
  for(int slot=0;slot<4;++slot){
   const auto info=p.getModelInfo(slot);
   require(info.state==PrimoPreNamAudioProcessor::ModelState::ready &&
           juce::File(info.path).loadFileAsString()==model,"portable NAM bytes or readiness");
  }
  const auto restored=p.getIRInfo();
  require(restored.state==PrimoPreNamAudioProcessor::ModelState::ready &&
          juce::File(restored.path).hasFileExtension("aiff") &&
          std::abs(p.apvts.getRawParameterValue("ir_mix")->load()-37)<0.01f,"portable IR or parameters");
  juce::MemoryBlock corrupt;
  require(relocated.loadFileAsData(corrupt)&&corrupt.getSize()>64,"read portable preset bytes");
  auto* bytes=static_cast<unsigned char*>(corrupt.getData());
  bytes[corrupt.getSize()-1]^=1;
  const auto bad=root.getChildFile("corrupt.primo-bundle");
  require(bad.replaceWithData(corrupt.getData(),corrupt.getSize()),"write invalid bundle");
  parameter(p,"ir_mix",62);
  require(!p.loadPreset(bad)&&p.getIRInfo().path==restored.path &&
          std::abs(p.apvts.getRawParameterValue("ir_mix")->load()-62)<0.01f,"invalid bundle replaced active state");
  require(bad.replaceWithData(corrupt.getData(),corrupt.getSize()-17),"write truncated bundle");
  require(!p.loadPreset(bad)&&p.getIRInfo().path==restored.path,"truncated bundle replaced active state");
  for(int slot=0;slot<4;++slot)p.clearModel(slot);
  std::cout<<"PASS: portable preset, four NAMs and AIFF, relocated, SHA-256 rejection, truncation\n";
 }
 auto* xml= new juce::XmlElement("Parameters");juce::MemoryBlock legacy;juce::AudioProcessor::copyXmlToBinary(*xml,legacy);delete xml;p.setStateInformation(legacy.getData(),(int)legacy.getSize());require(p.getIRInfo().path.isEmpty()&&p.apvts.getRawParameterValue("ir_enabled")->load()==0,"legacy preset inherited stale IR");
 p.loadIRAsync(mono);p.clearIR();require(p.getIRInfo().path.isEmpty(),"pending async IR survived clear");p.loadIR(stereo);p.resetPreset();require(p.getIRInfo().path.isEmpty(),"factory reset left IR active");
 if(argc>3){p.setNamLibraryRoot(juce::File(juce::JSON::parse(juce::String::fromUTF8(PrimoSkin::catalog_json,PrimoSkin::catalog_jsonSize))["defaultRoot"].toString()));auto cases=juce::JSON::parse(juce::File(juce::String(argv[3])));require(cases.isArray(),"redirect test cases missing");for(auto& c:*cases.getArray()){auto old=juce::File(c["old"].toString());require(!old.existsAsFile(),"redirect test path was not removed");if(c["kind"].toString()=="NAM"){require(p.loadModel(0,old).isEmpty(),"old NAM path not redirected");require(p.getModelInfo(0).path==c["expected"].toString(),"wrong NAM redirect target");}else{require(p.loadIR(old).isEmpty(),"old IR path not redirected");require(p.getIRInfo().path==c["expected"].toString(),"wrong IR redirect target");}}p.clearIR();p.clearModel(0);}
 EqIRPanel panel(p);require(panel.getNumChildComponents()>=20,"EQ/IR controls absent");LibraryPanel library(p);require(library.getNumChildComponents()>=8,"library controls absent");
 juce::TextEditor* search=nullptr;juce::ListBox* list=nullptr;
 juce::TextButton *load=nullptr,*rescan=nullptr;
 for(auto* c:library.getChildren()){
  if(auto* e=dynamic_cast<juce::TextEditor*>(c);e && e->getComponentID()=="local_library_search")search=e;
  if(auto* l=dynamic_cast<juce::ListBox*>(c))list=l;
  if(auto* b=dynamic_cast<juce::TextButton*>(c)){
   if(b->getButtonText()=="Load selected")load=b;
   if(b->getButtonText()=="Rescan root")rescan=b;
  }
 }
 require(search&&list&&load&&rescan,"library test controls missing");
 auto libraryButton=[&](const char* title)->juce::TextButton*{
  for(auto* child:library.getChildren())
   if(auto* button=dynamic_cast<juce::TextButton*>(child);button && button->getButtonText()==title)
    return button;
  return nullptr;
 };
 auto* local=libraryButton("Local library");auto* cloud=libraryButton("Tone3000");
 auto* open=libraryButton("Apri catalogo");auto* import=libraryButton("Importa e prova .NAM");
 auto* keep=libraryButton("Conserva nello slot");auto* discard=libraryButton("Annulla ascolto");
 require(local && cloud && open && import && keep && discard,"Tone3000 tab controls missing");
 require(search->isVisible() && !open->isVisible() && !import->isVisible(),"local library startup visibility");
 require(!library.isInterestedInFileDrag({mono.getFullPathName()}),"local library accepts cloud drops");
 using namespace primo::tone;
 const auto reply=[](int status,const char* json){return Reply{status,juce::JSON::parse(json)};};
 require(deviceUrl("app-test").toString(true).endsWith("device_authorization?client_id=app-test"),"Tone3000 device request");
 require(tokenUrl("app-test","ab&cd").toString(true).contains("device_code=ab%26cd"),"Tone3000 device code encoding");
 const auto code=deviceCode(reply(200,R"({"device_code":"test","user_code":"BCDF-GHJK","interval":5,"expires_in":600})"));
 require(code.secret=="test" && code.visible=="BCDF-GHJK" && code.interval==5 && code.expires==600,"Tone3000 device codes");
 require(deviceCode(reply(400,R"({"error":"invalid_client"})")).secret.isEmpty(),"Tone3000 invalid client");
 require(pollState(reply(400,R"({"error":"authorization_pending"})"))==PollState::pending,"Tone3000 pending");
 require(pollState(reply(400,R"({"error":"slow_down"})"))==PollState::slowDown,"Tone3000 slow down");
 require(pollState(reply(400,R"({"error":"expired_token"})"))==PollState::expired,"Tone3000 expired");
 require(pollState(reply(400,R"({"error":"access_denied"})"))==PollState::denied,"Tone3000 denied");
 require(pollState(reply(200,R"({"access_token":"sample","expires_in":60})"))==PollState::success,"Tone3000 token");
 require(resolveClientId(" env-pub ","baked-pub")=="env-pub","Tone3000 env client id precedence");
 require(resolveClientId("","baked-pub")=="baked-pub","Tone3000 baked client id fallback");
 require(resolveClientId("t3k_cs_secret","baked-pub")=="baked-pub","Tone3000 secret env rejected");
 require(resolveClientId("t3k_cs_secret","t3k_cs_also").isEmpty(),"Tone3000 secrets rejected");
 require(resolveClientId("","").isEmpty(),"Tone3000 client id empty");
 require(!isPublicClientId(juce::String::repeatedString("a",257)),"Tone3000 oversized client id rejected");
 require(libraryUrl(0,2).toString(true).endsWith("favorited?page=2&page_size=20"),"Tone3000 favorites");
 require(libraryUrl(1,1).toString(true).contains("/created?"),"Tone3000 created");
 require(libraryUrl(2,1).toString(true).contains("/downloaded?"),"Tone3000 downloaded");
 const auto catalogSearch=libraryUrl(3,2,"A&B","amp-cab").toString(true);
 require(catalogSearch.contains("/tones/search?") && catalogSearch.contains("format=nam") && catalogSearch.contains("gears=amp-cab") && catalogSearch.contains("query=A%26B") && catalogSearch.contains("page=2"),"public NAM search filters");
 const auto filtered=libraryUrl(2,3,"A&B + 50%","amp-cab");
 require(filtered.getParameterValues().contains("A&B + 50%") && filtered.getParameterValues().contains("amp-cab"),"Tone3000 collection filters");
 require(filtered.toString(true).contains("page=3") && filtered.toString(true).contains("gear=amp-cab") && filtered.toString(true).contains("%26"),"Tone3000 filters and URL escaping");
 const auto profiles=searchResults(reply(200,R"({"data":[{"id":7,"title":"Clean","format":"nam","tags":[" clean ","Clean","high-gain","",42],"user":{"username":"author"},"url":"https://www.tone3000.com/tones/clean-7"},{"id":8,"title":"Cab","format":"ir","url":"https://www.tone3000.com/tones/cab-8"},{"id":9,"title":"Bad host","format":"nam","url":"https://www.tone3000.com.example/tones/x"}]})"));
 require(profiles.size()==1 && profiles[0].description=="Clean / author","Tone3000 library results");
 require(profiles[0].tags.joinIntoString(",")=="clean,high-gain","Tone3000 tag filtering");
 require(profiles[0].id==7 && modelsUrl(7,0).toString(true).endsWith("tone_id=7&page_size=300&architecture=1"),"Tone3000 model listing route");
 const auto listed=models(reply(200,R"({"data":[{"tone_id":7,"name":"Clean","model_url":"https://www.tone3000.com/api/v1/models/9/download"},{"tone_id":12,"name":"Other tone","model_url":"https://www.tone3000.com/api/v1/models/10/download"},{"tone_id":7,"name":"Other host","model_url":"https://www.tone3000.com.example/models/11/download"}]})"),7);
 require(listed.size()==1 && listed[0].name=="Clean","Tone3000 model listing scope");
 require(downloadModel({"Other host","https://www.tone3000.com.example/models/11/download"},"test").status==0,"Tone3000 download allowed a foreign origin");
 std::cout<<"PASS: simulated Tone3000 device login and personal NAM collections\n";
 require(LibraryPanel::toneCatalogUrl(1).toString(true)=="https://www.tone3000.com/search","all gears route");
 require(LibraryPanel::toneCatalogUrl(2).toString(true).endsWith("?gears=amp-cab"),"amp and cabinet route");
 require(LibraryPanel::toneCatalogUrl(3).toString(true).endsWith("?gears=amp"),"amp route");
 require(LibraryPanel::toneCatalogUrl(4).toString(true).endsWith("?gears=pedal"),"pedal route");
 require(LibraryPanel::toneCatalogUrl(5).toString(true).endsWith("?gears=outboard"),"outboard route");
 cloud->onClick();
 const auto cloudFixture=root.getChildFile("catalog-preview.nam");
 require(cloudFixture.replaceWithText(R"({"version":"0.5.4","architecture":"Linear","config":{"receptive_field":1,"bias":false},"weights":[0.5],"sample_rate":48000})"),"catalog fixture");
 {
  PrimoPreNamAudioProcessor audition;
  parameter(audition,"filter_bypass",1);
  parameter(audition,"eq_bypass",1);
  parameter(audition,"tape_bypass",1);
  audition.prepareToPlay(48000,64);
  juce::AudioBuffer<float> audio(2,64);
  juce::MidiBuffer midi;
  const auto process=[&]{
   for(int c=0;c<2;++c)std::fill_n(audio.getWritePointer(c),64,0.2f);
   audition.processBlock(audio,midi);
   for(int c=0;c<2;++c)for(int i=0;i<64;++i)
    require(std::isfinite(audio.getSample(c,i)),"non-finite sample during NAM audition");
  };
  const auto waitFor=[&](auto ready){
   for(int i=0;i<200 && !ready();++i)juce::Thread::sleep(5);
   require(ready(),"NAM audition state timeout");
  };
  for(int i=0;i<128;++i)process();
  const float before=audio.getSample(0,63);
  const auto token=audition.previewModelAsync(0,cloudFixture);
  waitFor([&]{return audition.isModelPreviewActive(token);});
  process();
  const float enter=std::abs(audio.getSample(0,0)-before);
  for(int i=0;i<128;++i)process();
  const float during=audio.getSample(0,63);
  require(std::abs(during-before)>0.02f,"NAM audition did not change the audio");
  audition.finishModelPreview(token,false);
  waitFor([&]{return !audition.isModelPreviewActive(token);});
  process();
  const float exit=std::abs(audio.getSample(0,0)-during);
  require(audition.getModelInfo(0).path.isEmpty(),"cancelled audition changed the saved slot");
  const auto keepToken=audition.previewModelAsync(0,cloudFixture);
  waitFor([&]{return audition.isModelPreviewActive(keepToken);});
  for(int i=0;i<128;++i)process();
  const float beforeKeep=audio.getSample(0,63);
  audition.finishModelPreview(keepToken,true);
  waitFor([&]{return audition.getModelInfo(0).path==cloudFixture.getFullPathName();});
  process();
  const float commit=std::abs(audio.getSample(0,0)-beforeKeep);
  require(enter<0.0003f && exit<0.0003f,"NAM audition crossfade discontinuity");
  require(commit<1e-5f,"saving a playing NAM audition changed the next sample");
  audition.clearModel(0);
  for(int i=0;i<128;++i)process();
  const auto early=audition.previewModelAsync(0,cloudFixture);
  waitFor([&]{return audition.isModelPreviewActive(early);});
  process();
  for(int i=0;i<10;++i)process();const float last=audio.getSample(0,63);
  const float increment=last-audio.getSample(0,62);
  require(std::abs(increment)>1e-5f,"early confirm missed the active ramp");
  audition.finishModelPreview(early,true);
  waitFor([&]{return audition.getModelInfo(0).path==cloudFixture.getFullPathName();});
  process();
    require(std::abs(audio.getSample(0,0)-last-increment)<1e-6f,"early confirm changed the ramp slope");
  for(int i=0;i<8;++i)process();
  require(std::abs(audio.getSample(0,63)-during)<1e-5f,"early confirm did not reach the audition level");
  std::cout<<"NAM audition boundary step FS: enter="<<enter<<" cancel="<<exit<<" commit="<<commit<<"\n";
 }
 require(!library.isInterestedInFileDrag({mono.getFullPathName()}),"cloud accepted IR as NAM");
 require(!library.isInterestedInFileDrag({cloudFixture.getFullPathName(),cloudFixture.getFullPathName()}),"cloud accepted multiple NAMs");
 require(library.isInterestedInFileDrag({cloudFixture.getFullPathName()}),"cloud did not accept a NAM drop");
 require(!search->isVisible() && !list->isVisible() && open->isVisible() && import->isVisible(),"Tone3000 tab visibility");
 require(keep->isVisible() && discard->isVisible() && !keep->isEnabled() && !discard->isEnabled(),"preview controls without a candidate");
 library.filesDropped({cloudFixture.getFullPathName()},30,200);
 for(int i=0;i<100 && !keep->isEnabled();++i){
  juce::Thread::sleep(20);
  juce::Timer::callPendingTimersSynchronously();
 }
 require(keep->isEnabled() && discard->isEnabled(),"dragged model did not enter preview");
 require(!library.isInterestedInFileDrag({cloudFixture.getFullPathName()}),"cloud allowed another drop during preview");
 require(p.getModelInfo(0).path.isEmpty(),"preview unexpectedly changed the saved slot");
 keep->onClick();
 for(int i=0;i<100 && p.getModelInfo(0).path.isEmpty();++i)juce::Thread::sleep(20);
 require(p.getModelInfo(0).path==cloudFixture.getFullPathName(),"preview keep did not commit to slot");
 p.clearModel(0);
 std::cout<<"PASS: Tone3000 catalog destinations and NAM drag preview/commit\n";
 local->onClick();
 require(search->isVisible() && list->isVisible() && !open->isVisible() && !import->isVisible(),"local library return visibility");
 for(int width:{800,900,1000}){
  library.setSize(width,650);
  require(library.getLocalBounds().contains(rescan->getBounds())&&rescan->getWidth()>=100,"rescan outside library");
 }
 auto query=[&](juce::String q){search->setText(q,false);search->onTextChange();};
 query("Blackstar HT drive + Marshall JCM900 + cab 2x12 gt75.nam");
 require(list->getModel()->getNumRows()>=1,"test NAM missing");
 list->selectRow(0);require(load->isEnabled(),"selected NAM unavailable");
 query("Amplificatori NAM");
 require(list->getSelectedRow()>=0 && load->isEnabled(),"tag filter lost selected NAM");
 query("no-such-asset-734950");require(list->getSelectedRow()<0&&!load->isEnabled(),"stale load after filtering");

 int knobCount=0, visibleKnobCount=0;
 for(auto* child:panel.getChildren())if(auto* knob=dynamic_cast<juce::Slider*>(child)){
  ++knobCount;
  if(knob->isVisible())++visibleKnobCount;
  require(knob->getSliderStyle()==juce::Slider::RotaryHorizontalVerticalDrag,"external EQ still contains linear slider");
  auto id=knob->getComponentID();auto* param=p.apvts.getParameter(id);require(param!=nullptr,"knob has no APVTS parameter");
  const auto range=param->getNormalisableRange();const float real=range.convertFrom0to1(0.35f);knob->setValue(real,juce::sendNotificationSync);
  require(std::abs(p.apvts.getRawParameterValue(id)->load()-(float)knob->getValue())<0.11f,"knob edit did not reach APVTS");
  param->setValueNotifyingHost(0.65f);require(std::abs((float)knob->getValue()-range.convertFrom0to1(param->getValue()))<0.11f,"host edit did not reach knob");
  if(id=="carver_boxiness")require(knob->getTextFromValue(knob->getValue()).contains("Hz")&&!knob->getTextFromValue(knob->getValue()).contains("dB"),"boxiness unit wrong");
  if(id=="carver_recovery")require(knob->getTextFromValue(knob->getValue()).contains("ms"),"recovery unit wrong");
  param->setValueNotifyingHost(param->getDefaultValue());
 }
 require(knobCount==16 && visibleKnobCount==12,"external EQ knob count mismatch in Legacy mode");
 studio::IRDisplay display(p);display.refresh();require(!display.isIlluminated(),"empty IR display is illuminated");
 require(p.loadIR(stereo).isEmpty(),"display fixture failed");parameter(p,"ir_enabled",1);parameter(p,"tape_bypass",0);parameter(p,"reference_ab",0);parameter(p,"ir_mix",100);display.refresh();
 require(display.isIlluminated()&&display.displayedName()==stereo.getFileNameWithoutExtension(),"IR display has wrong file or state");
 for(auto id:{"tape_bypass","reference_ab"}){parameter(p,id,1);display.refresh();require(!display.isIlluminated(),"IR light ignored signal-path bypass");parameter(p,id,0);}
 parameter(p,"ir_mix",0);display.refresh();require(!display.isIlluminated(),"zero wet still illuminated");parameter(p,"ir_mix",100);
 parameter(p,"ir_enabled",0);display.refresh();require(!display.isIlluminated(),"IR disabled still illuminated");parameter(p,"ir_enabled",1);
 for(auto entry:std::array<std::pair<const char*,int>,4>{{{"filter_bypass",1},{"eq_bypass",2},{"console_bypass",4},{"tape_bypass",5}}}){parameter(p,entry.first,1);require(!studio::sectionOn(p,entry.second),"section lamp ignored bypass");parameter(p,entry.first,0);require(studio::sectionOn(p,entry.second),"section lamp failed to wake");}
 if(argc>2){
  auto rootLibrary=juce::File(juce::JSON::parse(juce::String::fromUTF8(PrimoSkin::catalog_json,PrimoSkin::catalog_jsonSize))["defaultRoot"].toString());
  p.setNamLibraryRoot(rootLibrary);auto catalog=PrimoPreNamAudioProcessor::getPresetCatalog();
  for(int i=0;i<catalog.size();++i)if(catalog[i]["ir"].toString().isNotEmpty()&&rootLibrary.getChildFile(catalog[i]["ir"].toString()).existsAsFile()){require(p.applyCatalogPreset(i).wasOk(),"real IR preview failed");break;}
  parameter(p,"ir_enabled",1);parameter(p,"ir_mix",100);parameter(p,"dyn_enabled",1);
  for(auto id:{"filter_bypass","eq_bypass","console_bypass","tape_bypass","reference_ab"})parameter(p,id,0);
  std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());editor->setSize(1774,886);
  auto refresh=[](){for(int tick=0;tick<20;++tick){juce::Thread::sleep(50);juce::Timer::callPendingTimersSynchronously();}};refresh();
  auto folder=juce::File(juce::String(argv[2]));folder.createDirectory();
  auto writeShot=[&](juce::Component& c,const char* name){auto shot=c.createComponentSnapshot(c.getLocalBounds());juce::FileOutputStream stream(folder.getChildFile(name));stream.setPosition(0);stream.truncate();juce::PNGImageFormat png;require(png.writeImageToStream(shot,stream),"panel capture failed");return shot;};
  auto active=writeShot(panel,"EQ-IR-active.png");writeShot(*editor,"Banco-active.png");
  auto* nativeEditor=dynamic_cast<PrimoPreNamAudioProcessorEditor*>(editor.get());require(nativeEditor!=nullptr,"native editor missing");
  for(int style=0;style<3;++style){nativeEditor->setMeterPreviewStyle(style);auto name=juce::String("Banco-meter-")+juce::String(style+1)+".png";writeShot(*nativeEditor,name.toRawUTF8());
   juce::FileOutputStream output(folder.getChildFile("Meter-design-"+juce::String(style+1)+".png"));output.setPosition(0);output.truncate();juce::PNGImageFormat png;require(png.writeImageToStream(nativeEditor->createMeterDesignPreview(style),output),"meter design rendering failed");
  }
  nativeEditor->setMeterPreviewStyle(1);

  for(auto id:{"filter_bypass","eq_bypass","console_bypass","tape_bypass"})parameter(p,id,1);parameter(p,"dyn_enabled",0);refresh();
  auto inactive=writeShot(panel,"EQ-IR-standby.png");writeShot(*editor,"Banco-standby.png");
  require(active.getPixelAt(1049,48).getBrightness()>inactive.getPixelAt(1049,48).getBrightness(),"standby did not extinguish EQ lamp");
  // Exercise skin changes with real NAM models, not synthetic preview overrides.
  const auto database=juce::JSON::parse(juce::String::fromUTF8(PrimoSkin::library_json,PrimoSkin::library_jsonSize));
  auto loadFamily=[&](int slot,const juce::String& family){bool loaded=false;for(auto e:*database["files"].getArray()){
   const auto relative=e["path"].toString();if(e["kind"].toString()=="NAM"&&relative.containsIgnoreCase(family)){
    auto file=rootLibrary.getChildFile(relative);if(file.existsAsFile()&&p.loadModel(slot,file).isEmpty()){loaded=true;break;}
   }}require(loaded,"profile appearance fixture unavailable");};
  for(auto id:{"filter_bypass","eq_bypass","console_bypass","tape_bypass"})parameter(p,id,0);parameter(p,"dyn_enabled",1);
  loadFamily(0,"Neve 1073/");loadFamily(1,"Massive Passive");loadFamily(2,"Boss DS-1");loadFamily(3,"Revox PR");refresh();
  auto findSlider=[&](const char* id){for(auto* c:editor->getChildren())if(c->getComponentID()==id) return dynamic_cast<juce::Slider*>(c);return (juce::Slider*)nullptr;};
  auto* drive=findSlider("drive_amount");require(drive&&drive->findColour(juce::Slider::rotarySliderFillColourId)==profileAppearance(p.getModelInfo(2).path,p.getModelInfo(2).gear,2).knob,"loaded NAM did not update knob finish");
  writeShot(*editor,"Banco-profiles.png");writeShot(panel,"EQ-profiles.png");
  loadFamily(0,"Avalon AD2022");loadFamily(2,"Boss SD-1");refresh();
  require((bool)drive->getProperties()["lightPanel"],"loaded yellow panel did not adapt contrast");
  writeShot(*editor,"Banco-profiles-silver.png");
  p.clearModel(2);refresh();require(!(bool)drive->getProperties()["lightPanel"]&&(int)drive->getProperties()["profileGrip"]==0,"clearing NAM did not restore neutral controls");
  std::cout<<"PASS: profile identity boundaries, variant precedence, real NAM skin changes, light-panel contrast and clear reset\n";

 }
 std::cout<<"PASS: IR display identity, empty/active/disabled/zero-wet/tape-bypass/dry-reference states, section lights and live automation standby renders\n";

 std::cout<<"PASS: exact mono/stereo FIR, no automatic normalise/trim, partition invariance, real AIFF-in-WAV, silent rejection, rate conversion 8-192k, failed-load preservation, IR state/root rollback, legacy compatibility, reset, EQ/IR and library panels\n";
 }catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<std::endl;return 1;}return 0;}
