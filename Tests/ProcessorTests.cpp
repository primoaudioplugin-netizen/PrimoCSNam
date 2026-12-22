#include "PluginProcessor.h"
#include <iostream>
#include <set>
#include <thread>
#include <chrono>
#include "AllocationProbe.h"
static void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
static void param(PrimoPreNamAudioProcessor& p,const char* id,float x){auto* a=p.apvts.getParameter(id);require(a!=nullptr,"missing ID");a->setValueNotifyingHost(a->convertTo0to1(x));}
int main(int argc,char** argv){
 juce::ScopedJuceInitialiser_GUI init;
 try{
  PrimoPreNamAudioProcessor p;
  std::set<std::string> ids;for(auto* a:p.getParameters()){auto* r=dynamic_cast<juce::AudioProcessorParameterWithID*>(a);require(r&&ids.insert(r->paramID.toStdString()).second,"duplicate ID");}
  juce::AudioBuffer<float> b(2,511);juce::MidiBuffer midi;
  for(double sr:{22050.0,44100.0,48000.0,96000.0}){
   p.prepareToPlay(sr,127);
   for(int pass=0;pass<25;++pass){for(int i=0;i<b.getNumSamples();++i){b.setSample(0,i,0.1f*std::sin((float)(i+pass*511)*0.1f));b.setSample(1,i,0);}p.processBlock(b,midi);
    for(int i=0;i<b.getNumSamples();++i){require(std::isfinite(b.getSample(0,i)),"non-finite DSP");require(std::abs(b.getSample(1,i))<1e-7f,"channel crosstalk");}}
   require(p.getRmsLevel()>0,"meter stuck");p.releaseResources();
  }
  p.prepareToPlay(48000,64);param(p,"input_gain",7.2f);param(p,"phase_flip",1);
  juce::MemoryBlock state;p.getStateInformation(state);param(p,"input_gain",0);p.setStateInformation(state.getData(),(int)state.getSize());
  require(std::abs(p.apvts.getRawParameterValue("input_gain")->load()-7.2f)<0.11f,"state roundtrip");
  auto before=p.apvts.copyState();const int latencyBeforeJunkState=p.getLatencySamples();const char junk[]="junk";p.setStateInformation(junk,4);require(p.apvts.copyState().isEquivalentTo(before),"invalid state accepted");
  require(p.getLatencySamples()==latencyBeforeJunkState,"invalid state invented or dropped latency");
   {
    // MIDI passthrough: events must survive both process paths untouched.
    require(p.acceptsMidi()&&p.producesMidi()&&!p.isMidiEffect(),"unexpected MIDI flags for an audio effect with passthrough");
    juce::MidiBuffer notes;notes.addEvent(juce::MidiMessage::noteOn(1,60,0.78f),0);
    juce::AudioBuffer<float> block(2,64);block.clear();p.processBlock(block,notes);
    require(notes.getNumEvents()==1,"MIDI event eaten by processBlock");
    juce::MidiBuffer::Iterator it(notes);juce::MidiMessage message;int samplePosition=0;
    require(it.getNextEvent(message,samplePosition)&&message.isNoteOn()&&message.getNoteNumber()==60,"MIDI passthrough changed the event");
    juce::MidiBuffer bypassNotes;bypassNotes.addEvent(juce::MidiMessage::noteOff(1,60),0);
    p.processBlockBypassed(block,bypassNotes);
    require(bypassNotes.getNumEvents()==1,"MIDI event eaten in bypass");
    std::cout<<"PASS: MIDI passthrough in process and bypass\n";
   }
   {
    // Preset loads (file and factory) must preserve this instance's
    // hardware-insert enable/routing and ping-measured latency.
    param(p,"hw_insert",1);param(p,"hw_routing",2);param(p,"hw_latency",1234);
    auto presetFile=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("primo-hw-preset",".primo");
    require(p.savePreset(presetFile),"hardware preset fixture save failed");
    param(p,"hw_latency",55);
    require(p.loadPreset(presetFile),"hardware preset fixture load failed");
    require(p.apvts.getRawParameterValue("hw_insert")->load()>0.5f,"file preset disabled the hardware insert");
    require(p.apvts.getRawParameterValue("hw_routing")->load()==2,"file preset reset hardware routing");
    require(p.apvts.getRawParameterValue("hw_latency")->load()==55,"file preset overwrote the ping measurement with the file value");
    param(p,"hw_latency",777);p.resetPreset();
    require(p.apvts.getRawParameterValue("hw_insert")->load()>0.5f,"factory preset disabled the hardware insert");
    require(p.apvts.getRawParameterValue("hw_latency")->load()==777,"factory preset reset the ping measurement");
    presetFile.deleteFile();
    std::cout<<"PASS: file and factory presets preserve hardware insert enable, routing and ping latency\n";
   }
  if(argc>1){auto model=juce::File(juce::String(argv[1]));auto err=p.loadModel(0,model);require(err.isEmpty(),err.toRawUTF8());
   p.resetPreset();require(p.loadModel(0,model).isEmpty(),"NAM reload");
   b.clear();b.setSample(0,0,0.3f);p.processBlock(b,midi);float diff=0;for(int i=0;i<511;++i){require(std::isfinite(b.getSample(0,i)),"NAM nonfinite");diff+=std::abs(b.getSample(0,i));}require(diff>0,"NAM silent");
   auto invalid=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("primo-invalid",".nam");invalid.replaceWithText("{}");require(p.loadModel(0,invalid).isNotEmpty(),"invalid NAM accepted");invalid.deleteFile();
   p.prepareToPlay(44100,64);b.clear();p.processBlock(b,midi);
  }
  // Known linear weights prove actual NAM evaluation, not a successful no-op load.
  auto linearFile=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("primo-linear",".nam");
  linearFile.replaceWithText(R"({"version":"0.5.4","architecture":"Linear","config":{"receptive_field":1,"bias":false},"weights":[0.5],"sample_rate":48000})");
  auto network=NamWrapper::load(linearFile,48000,64);juce::AudioBuffer<float> reference(2,64);reference.clear();reference.setSample(0,0,0.4f);network->process(reference,0,64);
  require(std::abs(reference.getSample(0,0)-0.2f)<1e-6f,"NAM is not evaluating known weights");require(reference.getSample(1,0)==0,"NAM stereo history leaked");
  PrimoPreNamAudioProcessor restored;require(restored.loadModel(0,linearFile).isEmpty(),"load before prepare");
  juce::MemoryBlock modelState;restored.getStateInformation(modelState);PrimoPreNamAudioProcessor restoredAgain;restoredAgain.setStateInformation(modelState.getData(),(int)modelState.getSize());require(restoredAgain.modelName(0)==linearFile.getFileName(),"NAM path state roundtrip");
  {
   auto candidate=linearFile.getSiblingFile(linearFile.getFileNameWithoutExtension()+"-preview.nam");
   require(candidate.replaceWithText(R"({"version":"0.5.4","architecture":"Linear","config":{"receptive_field":1,"bias":false},"weights":[0.25],"sample_rate":48000})"),"preview fixture");
   const auto waitFor=[&](auto condition,const char* message){
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while(!condition() && std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(2));
    require(condition(),message);
   };
   const auto renderLevel=[&]{
    restored.prepareToPlay(48000,64);
    juce::AudioBuffer<float> block(2,64);
    for(int pass=0;pass<16;++pass){
     for(int ch=0;ch<2;++ch)for(int i=0;i<64;++i)block.setSample(ch,i,0.12f*std::sin((i+pass*64)*0.1f));
     restored.processBlock(block,midi);
    }
    return block.getRMSLevel(0,0,64);
   };
   const float committedLevel=renderLevel();
   auto token=restored.previewModelAsync(0,candidate);
   waitFor([&]{return restored.isModelPreviewActive(token);},"preview did not activate");
   const float previewLevel=renderLevel();
   require(previewLevel<committedLevel*0.7f && previewLevel>committedLevel*0.3f,"preview missing from DSP");
   juce::MemoryBlock duringPreview;
   restored.getStateInformation(duringPreview);
   const auto stored=juce::AudioProcessor::getXmlFromBinary(duringPreview.getData(),(int)duringPreview.getSize());
   require(stored && stored->getStringAttribute("nam0")==linearFile.getFullPathName(),"preview escaped into saved project");
   restored.finishModelPreview(token,false);
   waitFor([&]{return !restored.isModelPreviewActive(token);},"preview did not cancel");
   require(std::abs(renderLevel()-committedLevel)<1e-6f,"cancel did not restore original audio");

   const auto absent=candidate.getNonexistentSibling();
   const auto failed=restored.previewModelAsync(0,absent);
   // Demo builds prefix every status with the trial description, so match the report itself.
   waitFor([&]{return restored.getStatus().contains("Preview failed:");},"invalid preview did not report failure");
   require(!restored.isModelPreviewActive(failed),"invalid model became active");
   require(std::abs(renderLevel()-committedLevel)<1e-6f,"failed preview changed audio");
   restored.finishModelPreview(failed,false);

   token=restored.previewModelAsync(0,candidate);
   waitFor([&]{return restored.isModelPreviewActive(token);},"second preview did not activate");
   restored.setStateInformation(modelState.getData(),(int)modelState.getSize());
   require(!restored.isModelPreviewActive(token),"restored project retained earlier preview");

   token=restored.previewModelAsync(0,candidate);
   waitFor([&]{return restored.isModelPreviewActive(token);},"preview to commit did not activate");
   restored.finishModelPreview(token,true);
   waitFor([&]{return restored.modelName(0)==candidate.getFileName();},"preview did not commit");
   require(!restored.isModelPreviewActive(token),"commit retained preview state");
   require(std::abs(renderLevel()-previewLevel)<1e-6f,"commit changed preview audio");
   candidate.deleteFile();
   std::cout<<"PASS: temporary NAM audio, unchanged project state, cancel, failed load, project restore and commit\n";
  }
  linearFile.deleteFile();
  // A real bus exchange and a 256-sample synthetic hardware loopback.
  PrimoPreNamAudioProcessor hw;auto buses=hw.getBusesLayout();buses.inputBuses.set(1,juce::AudioChannelSet::stereo());buses.outputBuses.set(1,juce::AudioChannelSet::stereo());
  require(hw.setBusesLayout(buses),"aux layout rejected");hw.prepareToPlay(48000,64);param(hw,"hw_insert",1);param(hw,"hw_routing",2);
  juce::AudioBuffer<float> routed(4,64);
  std::array<std::array<float,256>,2> delay{};
  param(hw,"reference_ab",1);
  hw.prepareToPlay(48000,64);
  int cursor=0;const int hwBaselineLatency=hw.getLatencySamples();hw.triggerPingDetection();
  for(int block=0;block<400;++block){
   routed.clear();
   for(int c=0;c<2;++c)for(int i=0;i<64;++i)routed.setSample(c,i,0.125f);
   for(int c=0;c<2;++c)for(int i=0;i<64;++i)
    routed.setSample(2+c,i,delay[c][(cursor+i)%256]);
   hw.processBlock(routed,midi);
   if(block==0)require(routed.getMagnitude(0,0,64)==0,"DRY escaped ping mute");
   for(int c=0;c<2;++c)for(int i=0;i<64;++i)
    delay[c][(cursor+i)%256]=routed.getSample(2+c,i);
   cursor=(cursor+64)%256;
   hw.serviceControlUpdates();
  }
  hw.serviceControlUpdates();require(hw.getLatencySamples()==hwBaselineLatency+256,"ping/PDC did not detect known loopback");
  hw.prepareToPlay(96000,64);
  const int staleCheckedLatency=hw.getLatencySamples();require(staleCheckedLatency!=hwBaselineLatency+256,"stale hardware PDC persisted after rate change");
  require(hw.apvts.getRawParameterValue("hw_latency")->load()==256,"stored calibration history was lost");
  param(hw,"hw_insert",0);hw.syncLatency();require(hw.getLatencySamples()==staleCheckedLatency,"bypass PDC retained");
  {
   constexpr int longDelay=72000, blockSize=64;
   PrimoPreNamAudioProcessor longLoop;
   require(longLoop.setBusesLayout(buses),"long ping auxiliary layout refused");
   param(longLoop,"hw_routing",1);
   param(longLoop,"reference_ab",1);
   longLoop.prepareToPlay(48000,blockSize);
   const int longBaselineLatency=longLoop.getLatencySamples();longLoop.triggerPingDetection();
   std::vector<float> history(longDelay);
   int index=0;
   for(int block=0;block<1400;++block){
    routed.clear();
    for(int i=0;i<blockSize;++i){
     routed.setSample(0,i,0.125f);
     routed.setSample(1,i,0.125f);
     routed.setSample(2,i,history[(index+i)%longDelay]);
    }
    longLoop.processBlock(routed,midi);
    for(int i=0;i<blockSize;++i)history[(index+i)%longDelay]=routed.getSample(2,i);
    index=(index+blockSize)%longDelay;
   }
   require(std::abs(routed.getSample(0,63)-0.125f)<1e-6f,"audio stayed muted after ping without control updates");
   longLoop.serviceControlUpdates();
   require(longLoop.getLatencySamples()==longBaselineLatency+longDelay,"72,000-sample ping at 48 kHz failed");
   std::cout<<"PASS: 72,000-sample ping, DRY mute and audio resume without timer\n";
  }
  auto monoLayout=p.getBusesLayout();monoLayout.inputBuses.set(0,juce::AudioChannelSet::mono());monoLayout.outputBuses.set(0,juce::AudioChannelSet::mono());require(p.setBusesLayout(monoLayout),"mono layout");p.prepareToPlay(48000,64);juce::AudioBuffer<float> mono(1,0);p.processBlock(mono,midi);
  // Main output gain must not affect hardware send; send gain must not affect return gain.
  auto route=[&](PrimoPreNamAudioProcessor& unit,juce::AudioBuffer<float>& block){
   for(int blockIndex=0;blockIndex<8;++blockIndex){for(int i=0;i<64;++i){block.setSample(0,i,0.1f);block.setSample(1,i,0.2f);block.setSample(2,i,0.125f);block.setSample(3,i,0.25f);}unit.processBlock(block,midi);}
  };
  PrimoPreNamAudioProcessor first,second;require(first.setBusesLayout(buses)&&second.setBusesLayout(buses),"gain test buses");
  for(auto* unit:{&first,&second}){param(*unit,"hw_insert",1);param(*unit,"hw_routing",2);}
  param(first,"output_gain",6.0206f);param(second,"send_gain",6.0206f);
  first.prepareToPlay(48000,64);second.prepareToPlay(48000,64);
  juce::AudioBuffer<float> a(4,64),c(4,64);route(first,a);route(second,c);
  float finalGain=juce::Decibels::decibelsToGain(first.apvts.getRawParameterValue("output_gain")->load());
  require(std::abs(a.getSample(0,63)-0.125f*finalGain)<1e-6f && std::abs(a.getSample(1,63)-0.25f*finalGain)<1e-6f,"Output gain not after hardware return");
  require(std::abs(c.getSample(0,63)-0.125f)<0.001f,"Send gain affected hardware return");
  require(std::abs(c.getSample(2,63)-2*a.getSample(2,63))<0.001f,"Independent send gain failed");
  auto* box=p.apvts.getParameter("carver_boxiness");auto* rec=p.apvts.getParameter("carver_recovery");
  require(box->getText(0.5f,128)=="475 Hz" && rec->getText(0.5f,128)=="510 ms","physical parameter units");
  require(std::abs(box->getValueForText("800 Hz")-1)<0.001f && std::abs(rec->getValueForText("20 ms"))<0.001f,"physical parameter parsing");
  // All slots publish together, including missing paths; one failure cannot be hidden by a later success.
  auto stateTree=restored.apvts.copyState();stateTree.setProperty("nam0",linearFile.getFullPathName(),nullptr);
  stateTree.setProperty("nam1",argc>1?juce::String(argv[1]):"",nullptr);
  juce::MemoryBlock mixed;auto xml=stateTree.createXml();juce::AudioProcessor::copyXmlToBinary(*xml,mixed);
  restoredAgain.setStateInformation(mixed.getData(),(int)mixed.getSize());
  require(restoredAgain.getModelInfo(0).state==PrimoPreNamAudioProcessor::ModelState::missing,"missing model not surfaced");
  if(argc>1)require(restoredAgain.getModelInfo(1).state==PrimoPreNamAudioProcessor::ModelState::ready,"later valid slot failed");
  juce::MemoryBlock missingState;restoredAgain.getStateInformation(missingState);require(missingState.getSize()>0,"missing model state save");
  restoredAgain.applyFactoryPreset(1);require(std::abs(restoredAgain.apvts.getRawParameterValue("hpfFreq")->load()-80)<0.1f,"factory preset failed");
  for(int slot=0;slot<4;++slot)require(restoredAgain.getModelInfo(slot).state==PrimoPreNamAudioProcessor::ModelState::bypass,"factory left active NAM");
  if(argc>1){restoredAgain.loadModelAsync(2,juce::File(juce::String(argv[1])));
   for(int i=0;i<500 && restoredAgain.getModelInfo(2).loading;++i)std::this_thread::sleep_for(std::chrono::milliseconds(10));
   require(!restoredAgain.getModelInfo(2).loading && restoredAgain.getModelInfo(2).state==PrimoPreNamAudioProcessor::ModelState::ready,"background NAM load failed");
  }
  // Concurrent recall stress: callback sees a complete bank and never dereferences a retired network.
  PrimoPreNamAudioProcessor concurrent;concurrent.prepareToPlay(48000,64);juce::MemoryBlock clean;concurrent.getStateInformation(clean);
  auto active=concurrent.apvts.copyState();if(argc>1)active.setProperty("nam0",juce::String(argv[1]),nullptr);juce::MemoryBlock activeState;auto activeXml=active.createXml();juce::AudioProcessor::copyXmlToBinary(*activeXml,activeState);
  std::atomic<bool> audioOk{true};std::thread render([&]{juce::AudioBuffer<float> block(2,64);juce::MidiBuffer events;for(int k=0;k<3000;++k){for(int i=0;i<64;++i){block.setSample(0,i,0.05f);block.setSample(1,i,0);}concurrent.processBlock(block,events);for(int i=0;i<64;++i)if(!std::isfinite(block.getSample(0,i)))audioOk=false;}});
  for(int i=0;i<40;++i){auto& recall=i%2?clean:activeState;concurrent.setStateInformation(recall.getData(),(int)recall.getSize());}render.join();require(audioOk.load(),"concurrent state recall failed");
  // Old presets acquire default values for parameters introduced in 1.0.1.
  auto legacy=concurrent.apvts.copyState();auto sendEntry=legacy.getChildWithProperty("id","send_gain");legacy.removeChild(sendEntry,nullptr);auto legacyXml=legacy.createXml();juce::MemoryBlock legacyData;juce::AudioProcessor::copyXmlToBinary(*legacyXml,legacyData);param(concurrent,"send_gain",12);concurrent.setStateInformation(legacyData.getData(),(int)legacyData.getSize());require(std::abs(concurrent.apvts.getRawParameterValue("send_gain")->load())<0.01f,"legacy send gain migration");
  // Clip latch, including non-finite returns, clears only on explicit reset.
  for(int i=0;i<64;++i){a.clear();a.setSample(2,0,1.1f);first.processBlock(a,midi);}require(first.hasClipped(),"clip not latched");first.clearClip();require(!first.hasClipped(),"clip reset failed");
  if(argc>1){
   PrimoPreNamAudioProcessor stress;stress.prepareToPlay(48000,512);
   for(int slot=0;slot<4;++slot)require(stress.loadModel(slot,juce::File(juce::String(argv[1]))).isEmpty(),"four-slot model load");
   juce::AudioBuffer<float> block(2,512);block.clear();for(int k=0;k<10;++k)stress.processBlock(block,midi);
   // Prove the CRT interposition is live before trusting the zero counts below.
   resetAllocationCounters();countNew=true;
   { volatile void* probe=std::malloc(32); require(probe!=nullptr,"allocation probe malloc failed"); std::free(const_cast<void*>(probe)); }
   { volatile void* probe=::operator new(32); require(probe!=nullptr,"allocation probe new failed"); ::operator delete(const_cast<void*>(probe)); }
   countNew=false;
   #if defined(__APPLE__)
   require(newCount>0,"CRT malloc/Eigen allocation probe did not count");
#else
   require(heapCount>0 && newCount>0,"CRT malloc/Eigen allocation probe did not count");
#endif
   std::cout<<"PASS: allocation probe self-check, deliberate malloc/new counted (malloc="<<heapCount<<", new="<<newCount<<")\n";
   resetAllocationCounters();auto start=std::chrono::steady_clock::now();countNew=true;
   for(int k=0;k<1000;++k){block.clear();block.setSample(0,0,0.1f);stress.processBlock(block,midi);}
   countNew=false;auto seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
   require(newCount==0 && heapCount==0,"heap allocation during steady DSP");
   std::cout<<"BENCH: four stereo LSTM slots, 512000 frames at 48000 Hz, "<<seconds<<" s elapsed, "<<100*seconds/(512000.0/48000)<<"% of realtime; C++ new="<<newCount<<" CRT heap="<<heapCount<<"\n";
   // Chunk-pipeline equivalence: pipelined rendering must be bit-identical
   // to the sequential renderer with the same models, parameters and order.
   {
     auto sequential=std::make_unique<PrimoPreNamAudioProcessor>();auto pipelined=std::make_unique<PrimoPreNamAudioProcessor>(); 
    sequential->setNamPipelineEnabledForTests(false);
    for(auto* proc:{sequential.get(),pipelined.get()}){
      proc->prepareToPlay(48000,512); 
     for(int slot=0;slot<4;++slot)require(proc->loadModel(slot,juce::File(juce::String(argv[1]))).isEmpty(),"pipeline equivalence model load");
     param(*proc,"drive_amount",40.f);
     param(*proc,"dyn_enabled",1.f);
     param(*proc,"dyn_threshold",-20.f);
     param(*proc,"carver_dynamic",50.f);
     param(*proc,"lowGain",3.f);
     param(*proc,"highGain",-2.f);
      require(proc->setSectionOrder({2,0,4,1,5,3}),"pipeline equivalence section order"); 
    }
    juce::AudioBuffer<float> inA(2,512),inB(2,512),outA(2,512),outB(2,512);
    unsigned int lcg=0x1234567u;
    auto noise=[&]{lcg=lcg*1664525u+1013904223u;return (float)((lcg>>9)&0x3fff)/16384.f*0.4f-0.2f;};
    double maxDiff=0;
    for(int k=0;k<60;++k){
     inA.clear();inB.clear();
     for(int i=0;i<512;++i){const float left=noise(),right=noise();inA.setSample(0,i,left);inA.setSample(1,i,right);inB.setSample(0,i,left);inB.setSample(1,i,right);}
     outA.makeCopyOf(inA);outB.makeCopyOf(inB);
      sequential->processBlock(outA,midi); 
     pipelined->processBlock(outB,midi); 
     for(int c=0;c<2;++c)for(int i=0;i<512;++i){const double diff=std::abs((double)outA.getSample(c,i)-(double)outB.getSample(c,i));if(diff>maxDiff)maxDiff=diff;}
    }
    require(maxDiff==0.0,"chunk pipeline output differs from sequential rendering");
    const bool engaged=pipelined->lastBlockUsedNamPipelineForTests();
    std::cout<<"PASS: chunk-pipeline NAM rendering bit-identical to sequential ("<<(engaged?"engaged":"not engaged")<<", max diff "<<maxDiff<<")\n";
    if(pipelined->namPipelineWorkersAvailableForTests())
     require(engaged,"chunk pipeline never engaged with four NAM slots and 512-sample blocks");
   }
  }
  {
   std::array<float,PrimoPreNamAudioProcessor::golaySize> a{},b{};
   PrimoPreNamAudioProcessor::generateGolayPair(a,b);
   double energy=0;for(float x:a)energy+=x*x;for(float x:b)energy+=x*x;
   require(energy>0,"Golay pair is silent");
   for(int lag=1;lag<PrimoPreNamAudioProcessor::golaySize;++lag){
    double sum=0;
    for(int i=0;i+lag<PrimoPreNamAudioProcessor::golaySize;++i)
     sum+=(double)a[(size_t)i]*a[(size_t)(i+lag)]+(double)b[(size_t)i]*b[(size_t)(i+lag)];
    require(std::abs(sum)<energy*1.e-6,"Golay autocorrelation sidelobe");
   }
   std::cout<<"PASS: complementary Golay pair, zero autocorrelation sidelobes\n";
  }
  {
   PrimoPreNamAudioProcessor golay;auto layout=golay.getBusesLayout();layout.inputBuses.set(1,juce::AudioChannelSet::stereo());layout.outputBuses.set(1,juce::AudioChannelSet::stereo());
   require(golay.setBusesLayout(layout),"Golay ping auxiliary layout refused");
   param(golay,"hw_routing",2);param(golay,"hw_insert",1);param(golay,"ping_probe",1);
   golay.prepareToPlay(48000,64);
   juce::AudioBuffer<float> block(4,64);
   constexpr int delayLength=256;
   std::array<std::array<float,delayLength>,2> delay{};
   int cursor=0;const int golayBaselineLatency=golay.getLatencySamples();golay.triggerPingDetection();
   for(int n=0;n<700 && golay.isPingInProgress();++n){
    block.clear();
    for(int c=0;c<2;++c)for(int i=0;i<64;++i)block.setSample(c,i,0.125f);
    for(int c=0;c<2;++c)for(int i=0;i<64;++i)block.setSample(2+c,i,delay[c][(cursor+i)%delayLength]);
    golay.processBlock(block,midi);
    for(int c=0;c<2;++c)for(int i=0;i<64;++i)delay[c][(cursor+i)%delayLength]=block.getSample(2+c,i);
    cursor=(cursor+64)%delayLength;
    golay.serviceControlUpdates();
   }
   require(!golay.isPingInProgress(),"Golay ping did not complete");
   require(golay.getLatencySamples()==golayBaselineLatency+delayLength,"Golay ping/PDC did not detect known loopback");
   std::cout<<"PASS: Golay-pair stereo ping, 256-sample loopback PDC\n";
  }
  if(argc>2){std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());editor->setSize(1260,705);auto image=editor->createComponentSnapshot(editor->getLocalBounds());juce::FileOutputStream stream{juce::File(juce::String(argv[2]))};stream.setPosition(0);stream.truncate();juce::PNGImageFormat png;require(png.writeImageToStream(image,stream),"GUI snapshot failed");}
  std::cout<<"PASS: IDs, sample rates, oversized block, channel isolation, meter, state, invalid state, latency, NAM load/process/error/rate change/known weights/state, aux buses, chirp and Golay 256-sample ping/PDC, mono, empty block, send/output separation, physical units, per-slot errors, factory reset, background load, concurrent recall, clip latch\n";
 }catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}return 0;
}
