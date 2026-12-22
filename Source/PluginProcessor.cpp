#include "PluginProcessor.h"

#include "GUI/PluginEditor.h"

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#include <immintrin.h>
#endif

#include "PrimoSkin.h"

#include "PresetBundle.h"

namespace {

constexpr int currentSchema=8;

constexpr double pingWindowSeconds=5.0;

constexpr int maxHardwareDelaySamples=96000;

float finiteAudio(float sample) noexcept {return std::isfinite(sample)?sample:0.f;}

}

PrimoPreNamAudioProcessor::SectionOrder PrimoPreNamAudioProcessor::decodeOrder(int code){

 // Codes 0..119 retain their historical order with PRE first.

 code=juce::jlimit(0,719,code);std::array<int,5> inner{1,2,3,4,5};

 for(int i=0;i<code%120;++i)std::next_permutation(inner.begin(),inner.end());

 SectionOrder order{};int k=0;for(int i=0;i<6;++i)order[i]=i==code/120?0:inner[k++];return order;

}

int PrimoPreNamAudioProcessor::encodeOrder(SectionOrder target){for(int i=0;i<720;++i)if(decodeOrder(i)==target)return i;return -1;}

int PrimoPreNamAudioProcessor::crossfadeSamples() const noexcept{

 const double ms=juce::jlimit(10.0,50.0,(double)value("route_crossfade_ms"));

 return juce::jmax(1,juce::roundToInt(rate*ms*0.001));

}

void PrimoPreNamAudioProcessor::generateGolayPair(std::array<float,golaySize>& a,std::array<float,golaySize>& b){

 a.fill(0);b.fill(0);a[0]=b[0]=1;

 // Standard recursion: (A,B) -> ([A B],[A -B]) keeps the pair complementary.

 for(int length=1;length<golaySize;length*=2)

  for(int i=0;i<length;++i){

   const float oldA=a[(size_t)i],oldB=b[(size_t)i];

   a[(size_t)i]=oldA;b[(size_t)i]=oldA;

   a[(size_t)(i+length)]=oldB;b[(size_t)(i+length)]=-oldB;

  }

 float peak=0;for(float x:a)peak=juce::jmax(peak,std::abs(x));for(float x:b)peak=juce::jmax(peak,std::abs(x));

 const float scale=0.25f/juce::jmax(1.f,peak);

 for(float& x:a)x*=scale;for(float& x:b)x*=scale;

}

bool PrimoPreNamAudioProcessor::setSectionOrder(SectionOrder order){int code=encodeOrder(order);if(code<0)return false;auto* p=apvts.getParameter("section_order");p->beginChangeGesture();p->setValueNotifyingHost(p->convertTo0to1((float)code));p->endChangeGesture();return true;}

PrimoPreNamAudioProcessor::PrimoPreNamAudioProcessor():AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true).withOutput("Output",juce::AudioChannelSet::stereo(),true)

 .withInput("Guarded Hardware Return",juce::AudioChannelSet::quadraphonic(),false)

 .withInput("Compressor Sidechain",juce::AudioChannelSet::stereo(),false)

 .withOutput("Hardware Send",juce::AudioChannelSet::stereo(),false)) {

 hostRouting.hostNameChanged=[this](const juce::String& name){configureHostBuses(name);};

 trial.refresh();

 namRoot=juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)

     .getChildFile("PrimoAudio/PrimoCSNam/NAM").getFullPathName();

 startTimerHz(20);

}

PrimoPreNamAudioProcessor::~PrimoPreNamAudioProcessor(){stopTimer();stopNamPipelineWorkers();++presetTicket;++modelEpoch;loader.removeAllJobs(true,-1);}

void PrimoPreNamAudioProcessor::configureHostBuses(const juce::String& name){

 if(prepared || !(name.containsIgnoreCase("360") || name.containsIgnoreCase("Solid State Logic")))return;

 while(getBusCount(true)>1)if(!removeBus(true))break;

 while(getBusCount(false)>1)if(!removeBus(false))break;

}

bool PrimoPreNamAudioProcessor::isBusesLayoutSupported(const BusesLayout& l) const {

 if(l.inputBuses.size()==1 && l.outputBuses.size()==1)

  return l.getMainInputChannelSet()==l.getMainOutputChannelSet()

      && (l.getMainInputChannelSet()==juce::AudioChannelSet::mono() || l.getMainInputChannelSet()==juce::AudioChannelSet::stereo());

 // REAPER's monitored returns occupy host channels 5/6. Keep the two

 // guard channels in the auxiliary input so the host cannot collapse

 // the returns to 3/4 and feed the outgoing hardware signal back in.

 const bool stereoHardwareAllowed=!hostRouting.isReaperHost();

 return l.inputBuses.size()==3 && l.outputBuses.size()==2

 && (l.inputBuses[2].isDisabled() || l.inputBuses[2]==juce::AudioChannelSet::mono() || l.inputBuses[2]==juce::AudioChannelSet::stereo())

 && ((l.inputBuses[1].isDisabled() && l.outputBuses[1].isDisabled())

 || (((stereoHardwareAllowed && l.inputBuses[1]==juce::AudioChannelSet::stereo()) || l.inputBuses[1]==juce::AudioChannelSet::quadraphonic()) && l.outputBuses[1]==juce::AudioChannelSet::stereo()))

 && l.getMainInputChannelSet()==l.getMainOutputChannelSet() && (l.getMainOutputChannelSet()==juce::AudioChannelSet::mono() || l.getMainOutputChannelSet()==juce::AudioChannelSet::stereo());

}

double PrimoPreNamAudioProcessor::getTailLengthSeconds() const {

 return 2+(value("ir_enabled")>0.5f&&value("tape_bypass")<0.5f&&value("ir_mix")>0?irTail.load():0);

}

void PrimoPreNamAudioProcessor::prepareToPlay(double sr,int blockSize) {
 if(paramCache.empty()){
  static constexpr const char* cachedIds[] = {"auto_gain", "carver_advanced", "carver_attack_ms", "carver_boxiness", "carver_dynamic", "carver_mode", "carver_q", "carver_recovery", "carver_release_ms", "carver_threshold_db", "drive_amount", "drive_fixed_latency", "drive_legacy", "drive_quality", "drive_type", "dyn_attack", "dyn_enabled", "dyn_knee", "dyn_makeup", "dyn_mix", "dyn_ratio", "dyn_release", "dyn_sc_ext", "dyn_sc_hpf", "dyn_threshold", "gate_enabled", "gate_hold", "gate_release", "gate_threshold", "hpfFreq", "lpfFreq", "lowFreq", "lowGain", "midFreq", "midGain", "midQ", "highFreq", "highGain", "filter_bypass", "eq_bypass", "console_bypass", "tape_bypass", "pre_bypass", "hw_insert", "hw_latency", "hw_position", "hw_return_gain", "hw_routing", "input_gain", "ir_enabled", "ir_gain", "ir_mix", "limiter_ceiling", "limiter_enabled", "limiter_lookahead", "limiter_quality", "limiter_release", "master_preset", "match", "mix", "output_gain", "output_mono", "phase_flip", "ping_probe", "reference_ab", "reference_gain", "route_crossfade_ms", "section_order", "send_gain", "tape_bypass", "trim", "warm"};
  for(auto* id:cachedIds) if(auto* p=apvts.getRawParameterValue(id)) paramCache.emplace(id,p);
 }

 pingReturnLength=juce::jmax(1,(int)(sr*0.005));pingReturnLevel=pingReturnLength;

 referenceDelay.prepare(104192);

 reference.setSize(2,juce::jmax(1,blockSize));

 // Chunk-pipeline scratch and workers are prepared here (never on the audio
 // thread): capacities derive from the host maximum block size, and blocks
 // larger than the prepared capacity fall back to sequential rendering.
 {
  const int maxChunks=(reference.getNumSamples()+NamWrapper::quantum-1)/NamWrapper::quantum;
  if((int)namPipelineChunks.size()!=maxChunks){
   namPipelineChunks.assign((size_t)maxChunks,NamPipelineChunk{});
   namTaskStarted=std::vector<std::atomic<uint64_t>>((size_t)maxChunks*(size_t)namPipelineMaxStages);
   namTaskDone=std::vector<std::atomic<uint64_t>>((size_t)maxChunks*(size_t)namPipelineMaxStages);
  }
  startNamPipelineWorkers();
 }

 namPipelineCooldownBlocks=0;namPipelineStallSweeps=0;

 outgoingAudio.setSize(getMainBusNumOutputChannels(),reference.getNumSamples());

 outgoingRoute.driveStage.prepare(sr,value("drive_fixed_latency")>0.5f,juce::roundToInt(value("drive_quality")));

 // The outgoing route must retain the same history depth as the live route:

 // section switches copy up to the full NAM/Drive latency into these delays.

 outgoingRoute.consoleDryDelay.prepare();

 for(auto* delay:{&outgoingRoute.preDryDelay,&outgoingRoute.eqDryDelay,&outgoingRoute.tapeDryDelay})delay->prepare();

 outgoingRoute.sidechainDelay.prepare(104192);

 parallelSamplesLeft=0;

 parallelWarmupSamples=parallelResyncSamples=parallelResyncTarget=0;parallelReady=true;

 gainCount=0;

 linearHistorySamples=0;

 truePeakLimiter.prepare(sr,getMainBusNumOutputChannels(),juce::roundToInt(value("limiter_quality")),

                         value("limiter_lookahead"),reference.getNumSamples(),value("limiter_enabled")>0.5f);

 referenceMix.reset(sr,0.015);referenceMix.setCurrentAndTargetValue(value("reference_ab"));

 referenceGain.reset(sr,0.015);referenceGain.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(value("reference_gain")));

 if(calibrationRate>0 && calibrationRate!=sr) {

  hardwareNeedsConfirmation=true;

 }

 loudness.prepare(sr);

 rate=sr; gate.prepare(sr);limiter.prepare(sr);gateReduction=0;limiterReduction=0;sidechainDelay.prepare(104192);activeOrder=juce::roundToInt(value("section_order"));routeFadeLength=crossfadeSamples();routeFadeLevel=routeFadeLength;outputWidth.reset(sr,0.015);outputWidth.setCurrentAndTargetValue(value("output_mono")>0.5f?0.f:1.f); tuner.prepare(sr); prepared=true;dynamics.prepare(sr);meterEnergy={};peakHoldSamples=0;peak=0;dynReduction=0;driveStage.prepare(sr,value("drive_fixed_latency")>0.5f,juce::roundToInt(value("drive_quality")));driveStage.setCrossfadeSamples(routeFadeLength);outgoingRoute.driveStage.setCrossfadeSamples(routeFadeLength);preDryDelay.prepare();consoleDryDelay.prepare();eqDryDelay.prepare();tapeDryDelay.prepare();

 driveSuspended=false;driveWarmup=0;driveDrySamples=0;

 driveResumeWet.reset(rate,0.01);driveResumeWet.setCurrentAndTargetValue(1.0f);

 for(auto& resume:namResume){

  resume.suspended=false;resume.warmup=0;

  resume.wet.reset(rate,0.01);resume.wet.setCurrentAndTargetValue(1.0f);

 }

 for(size_t i=0;i<moduleWet.size();++i){moduleWet[i].reset(rate,0.01);moduleWet[i].setCurrentAndTargetValue(1-value(moduleBypass[i]));}updateDriveQuality();

 for(auto* s:{&inputGain,&outputGain,&sendGain,&returnGain,&polarity,&drive,&trim,&match,&mix,&warm}) s->reset(rate,0.03);

 for(size_t i=0;i<eqSmooth.size();++i){eqSmooth[i].reset(rate,0.05);eqSmooth[i].setCurrentAndTargetValue(value(eqIds[i]));}

 inputGain.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(value("input_gain")));

 outputGain.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(value("output_gain")));

 sendGain.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(value("send_gain")));

 returnGain.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(value("hw_return_gain")));

 polarity.reset(rate,0.005);polarity.setCurrentAndTargetValue(value("phase_flip")>0.5f?-1.0f:1.0f);

 drive.setCurrentAndTargetValue(value("drive_amount")/100);trim.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(value("trim")));

 match.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(value("match")));mix.setCurrentAndTargetValue(value("mix")/100);warm.setCurrentAndTargetValue(value("warm")/100);

 for(auto* f:{&hp,&lp,&low,&mid,&high,&carver}) f->reset();

 for(auto& m:models) if(m) m->prepare(rate,NamWrapper::quantum);

 for(auto& m:shadowModels) if(m) m->prepare(rate,NamWrapper::quantum);

 if(modelPreview.model)modelPreview.model->prepare(rate,NamWrapper::quantum);

 previewMix.reset(rate,0.010);

 previewMix.setCurrentAndTargetValue(activePreviewToken!=0?1.f:0.f);

 // A host restart may change the models' resampling latency.

 if(modelPreview.crossfade && modelPreview.model && modelPreview.slot>=0){

  const auto* original=models[(size_t)modelPreview.slot].get();

  modelPreview.crossfade=modelPreview.model->getLatencySamples()==(original?original->getLatencySamples():0);

 }

 if(ir)ir->prepare(rate);

 if(shadowIR)shadowIR->prepare(rate);

 {const juce::ScopedLock lock(stateLock);if(ir){irInfo.state=ir->isReady()?ModelState::ready:ModelState::incompatible;irInfo.detail=ir->description();}for(size_t i=0;i<models.size();++i)if(models[i]){

  modelInfo[i].state=models[i]->compatible?ModelState::ready:ModelState::incompatible;

  modelInfo[i].detail=models[i]->description();

 }}

 energy=carverEnvelope=0;carverSamplesUntilUpdate=0;autoLevel=1;rms=0;for(auto& level:channelRms)level=0;sendLevelRms=0;returnLevelRms=0;sendMeterEnergy=returnMeterEnergy=0;sendLevelRms=0;returnLevelRms=0;sendMeterEnergy=returnMeterEnergy=0;pingActive=false;pingRequested=false;pingInProgress=false;pingResult=-1;syncLatency();

}

void PrimoPreNamAudioProcessor::releaseResources(){rms=0;for(auto& level:channelRms)level=0;sendLevelRms=0;returnLevelRms=0;sendMeterEnergy=returnMeterEnergy=0;sendLevelRms=0;returnLevelRms=0;sendMeterEnergy=returnMeterEnergy=0;dynReduction=0;meterEnergy={};prepared=false;if(pingInProgress){pingRequested=false;pingActive=false;pingResult=-2;}}

void PrimoPreNamAudioProcessor::processBlock(juce::AudioBuffer<float>& full,juce::MidiBuffer& midi) {

 if(!trial.active()){full.clear();midi.clear();return;}

 // Nonblocking for direct callers; JUCE hosts also serialize using this callback lock.

 const juce::ScopedTryLock stateGuard(getCallbackLock());

 if(!stateGuard.isLocked()){full.clear();midi.clear();return;}

 // MIDI passthrough: the incoming buffer is left untouched so the host
 // wrapper forwards it (ReaInsert-style routing). Only the inactive-trial
 // and lock-failure exits above clear it, with the audio.

 if(!prepared || full.getNumSamples()==0)return;

 if(pingInProgress)

  if(auto* hostPlayHead=getPlayHead())

   if(auto position=hostPlayHead->getPosition();position && (position->getIsPlaying() || position->getIsRecording())){

    pingRequested=false;pingActive=false;pingResult=-5;

   }

 outputGainEventIndex=0;

 advanceOutputGainEvent();

 const int channelCount=full.getNumChannels();

 std::array<float*,32> channels{};

 jassert(channelCount<=(int)channels.size());

 if(channelCount>(int)channels.size()){full.clear();return;}

 const int automated=carverAutomation?carverAutomation->count:0;

 struct Cursor { int index=0, offset=0; double value=0; };

 std::array<Cursor,std::size(CarverAutomation::ids)> carverCursors{};

 auto advanceCarver=[&](int i){

  auto& cursor=carverCursors[(size_t)i];

  const auto& events=carverAutomation->parameters[(size_t)i].events;

  cursor.offset=full.getNumSamples();

  while(cursor.index<events.size){

   int offset=0;double normalized=0;

   if(events.read(events.queue,cursor.index++,offset,normalized) &&

      offset>=0 && offset<full.getNumSamples() && std::isfinite(normalized)){

    cursor.offset=offset;

    cursor.value=juce::jlimit(0.0,1.0,normalized);

    break;

   }

  }

 };

 for(int i=0;i<automated;++i)advanceCarver(i);

 std::array<float,3> reductions{};

 for(int offset=0;offset<full.getNumSamples();){

  int nextCarverOffset=full.getNumSamples();

  for(int i=0;i<automated;++i){

   auto& cursor=carverCursors[(size_t)i];

   while(cursor.offset<=offset){

    carverAutomation->apply(*carverAutomation->parameters[(size_t)i].parameter,(float)cursor.value);

    advanceCarver(i);

   }

   nextCarverOffset=std::min(nextCarverOffset,cursor.offset);

  }

  const int requested=juce::roundToInt(value("section_order"));

  const int quality=juce::roundToInt(value("drive_quality"));

  const int requestedFade=crossfadeSamples();

  if(requestedFade!=routeFadeLength && parallelSamplesLeft==0 && parallelWarmupSamples==0

     && routeFadeLevel==routeFadeLength && !driveStage.isCrossfading()

     && !outgoingRoute.driveStage.isCrossfading()){

   routeFadeLength=requestedFade;routeFadeLevel=requestedFade;

   driveStage.setCrossfadeSamples(routeFadeLength);

   outgoingRoute.driveStage.setCrossfadeSamples(routeFadeLength);

  }

  if(parallelSamplesLeft>0 && !canRenderParallelRoute()){parallelSamplesLeft=parallelWarmupSamples=0;}

  if(requested!=activeOrder && parallelSamplesLeft==0 && parallelWarmupSamples==0

     && parallelReady && routeFadeLevel==routeFadeLength && canRenderParallelRoute()){

   static_cast<InternalRouteControls&>(outgoingRoute)=static_cast<const InternalRouteControls&>(*this);

   outgoingRoute.driveStage.forkCurrentPath(driveStage,getMainBusNumInputChannels());

   const int driveLatency=driveStage.getLatencySamples();

   // Preserve the latency-matched dry history for the outgoing graph too.

   // These delays were advanced by the active route, but outgoingRoute is not

   // rendered between transitions, so its previous ring contents are stale.

   outgoingRoute.preDryDelay.copyRecent(preDryDelay,models[0]?models[0]->getLatencySamples():0);

   outgoingRoute.eqDryDelay.copyRecent(eqDryDelay,models[1]?models[1]->getLatencySamples():0);

   outgoingRoute.tapeDryDelay.copyRecent(tapeDryDelay,(ir?ir->latency():0)

      +(models[3]?models[3]->getLatencySamples():0));

   outgoingRoute.consoleDryDelay.copyRecent(consoleDryDelay,driveLatency);

   // Both routes read the live detector bus. Preserve the samples already

   // in flight when Drive precedes the compressor on the outgoing route.

   outgoingRoute.sidechainDelay.copyRecent(sidechainDelay,driveLatency);

   // When the preamp is the only upstream gain, its move can be applied

   // exactly to the retained Drive FIR input and latency-matched dry history.

   if(linearHistorySamples==256 && std::abs(linearHistoryGain)>1.e-6f){

    const auto preBeforeDrive=[](int index){

     const auto order=decodeOrder(index);

     return std::find(order.begin(),order.end(),0)<std::find(order.begin(),order.end(),4);

    };

    const bool wasBefore=preBeforeDrive(activeOrder),willBeBefore=preBeforeDrive(requested);

    if(wasBefore!=willBeBefore){

     const float scale=willBeBefore?linearHistoryGain:1.f/linearHistoryGain;

     driveStage.scaleInputHistory(scale);

     consoleDryDelay.scaleRecent(driveStage.getLatencySamples(),scale);

    }

   }

   alignCompressorAndDrive(requested,driveLatency);

   gainCount=0;

   linearHistorySamples=0;

   outgoingOrder=activeOrder;

   // Keep the banks that produced the live route as the outgoing branch.

   // The already synchronized shadow banks become the candidate and are

   // warmed with the reordered signal while the outgoing route remains audible.

   models.swap(shadowModels);

   std::swap(ir,shadowIR);

   activeOrder=requested;

   parallelSamplesLeft=2*routeFadeLength;

   parallelWarmupSamples=ir?(int)std::ceil(ir->seconds*rate):0;

   int namLatency=0;bool hasNam=false;

   for(const auto& model:models)if(model){hasNam=true;namLatency=juce::jmax(namLatency,model->getLatencySamples());}

   if(hasNam)parallelWarmupSamples=juce::jmax(parallelWarmupSamples,juce::roundToInt(rate*0.05)+2*namLatency);

   parallelResyncTarget=parallelWarmupSamples;parallelResyncSamples=0;parallelReady=false;

   if(driveStage.usesFixedLatency())driveStage.selectForRouteFade(quality,getMainBusNumInputChannels());

  }

  if(driveStage.usesFixedLatency())driveStage.setMode(quality);

  if(requested!=activeOrder && routeFadeLevel==0)activeOrder=requested;

  const bool changing=requested!=activeOrder && parallelSamplesLeft==0;

  int count=juce::jmin(reference.getNumSamples(),nextCarverOffset-offset);

  if(parallelWarmupSamples>0)count=juce::jmin(count,parallelWarmupSamples);

  else if(parallelSamplesLeft>0)count=juce::jmin(count,parallelSamplesLeft);

  if(changing)count=juce::jmin(count,routeFadeLevel);

  for(int c=0;c<channelCount;++c)channels[(size_t)c]=full.getWritePointer(c,offset);

  juce::AudioBuffer<float> slice(channels.data(),channelCount,count);

  processSlice(slice,offset,changing,reductions);

  offset+=count;

 }

 dynReduction=reductions[0];gateReduction=reductions[1];limiterReduction=reductions[2];

}

void PrimoPreNamAudioProcessor::advanceOutputGainEvent(){

 outputGainEventOffset=std::numeric_limits<int>::max();

 while(outputGainEventIndex<outputGainEvents.size){

  int offset=0;double normalized=0;

  if(outputGainEvents.read(outputGainEvents.queue,outputGainEventIndex++,offset,normalized)

     && offset>=0 && std::isfinite(normalized)){

   outputGainEventOffset=offset;outputGainEventValue=juce::jlimit(0.0,1.0,normalized);

   return;

  }

 }

}

void PrimoPreNamAudioProcessor::alignCompressorAndDrive(int requested,int latency){

 if(gainCount<256 || !driveStage.usesFixedLatency() || latency<0 || latency>64)return;

 auto order=decodeOrder(activeOrder);

 const auto drivePosition=std::find(order.begin(),order.end(),4);

 const bool movingEarlier=drivePosition+1!=order.end() && drivePosition[1]==3;

 if(!movingEarlier && (drivePosition==order.begin() || drivePosition[-1]!=3))return;

 std::iter_swap(drivePosition,drivePosition+(movingEarlier?1:-1));

 if(order!=decodeOrder(requested))return;

 // Shift the detector clock by exactly the latency of the crossed Drive.

 // Replay only raw key samples already received from the host.

 auto replay=[&](int age,int samples,float* gainTrace){

  while(samples>0){

   const int count=std::min(samples,64);

   std::array<std::array<float,64>,2> key{},scratch{};

   for(int i=0;i<count;++i){

    const auto frame=sidechainDelay.recent(age-i);

    for(size_t c=0;c<2;++c)key[c][i]=frame[c];

   }

   float* kp[]={key[0].data(),key[1].data()};

   float* sp[]={scratch[0].data(),scratch[1].data()};

   juce::AudioBuffer<float> detector(kp,2,count),silence(sp,2,count);

   dynamics.process(silence,0,count,previousDetectorSettings,&detector,previousDetectorHpf,0,gainTrace);

   samples-=count;age-=count;

   if(gainTrace)gainTrace+=count;

  }

 };

 std::array<float,256> gains;

 if(movingEarlier){

  for(int i=0;i<256-latency;++i)gains[i]=detectorGains[(gainWrite+i+latency)%256];

  replay(latency,latency,gains.data()+256-latency);

 }else{

  // Remove the gain that was present in the retained Drive inputs.

  for(int i=0;i<256;++i){

   const float gain=detectorGains[(gainWrite+i)%256];

   if(gain<1.e-6f)return;

   gains[i]=1.f/gain;

  }

  if(latency>0){

   const auto& checkpoint=detectorCheckpoints[detectorCheckpoints[0].age>=latency?0:1];

   if(checkpoint.age<latency)return;

   dynamics=checkpoint.state;

   replay(checkpoint.age,checkpoint.age-latency,nullptr);

  }

 }

 driveStage.scaleInputHistory(gains);

 consoleDryDelay.scaleRecent(latency,gains);

}

bool PrimoPreNamAudioProcessor::canRenderParallelRoute() const {

 const bool namBanksReady=std::equal(models.begin(),models.end(),shadowModels.begin(),

  [](const auto& primary,const auto& shadow){return !primary || (shadow && primary->path==shadow->path);});

 const bool irBanksReady=!ir || (shadowIR && shadowIR->path==ir->path);

 // A single physical insert cannot consume two divergent histories. Keep that

 // case on the existing serial fade path; only software NAM/IR are shadowed.

 return namBanksReady && irBanksReady && modelPreview.slot<0 && !pingInProgress && !effectiveHardware

     && value("hw_insert")<0.5f;

}

static void namPipelineSpinPause(int& spin) noexcept {
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
 _mm_pause();
#else
 std::atomic_signal_fence(std::memory_order_seq_cst);
#endif
 if(++spin>=1024){spin=0;std::this_thread::yield();}
}

void PrimoPreNamAudioProcessor::startNamPipelineWorkers(){

 if(namPipelineWorkersStarted.load()||!namPipelineOption.load())return;

 if(std::thread::hardware_concurrency()<4)return;

 namPipelineShutdown.store(false);

 try{
  for(int slot=0;slot<4;++slot)
   namPipelineWorkers[(size_t)slot]=std::thread([this,slot]{namPipelineWorkerLoop(slot);});
 }catch(...){
  stopNamPipelineWorkers();
  return;
 }

 namPipelineWorkersStarted.store(true);

}

void PrimoPreNamAudioProcessor::stopNamPipelineWorkers(){

 namPipelineShutdown.store(true);

 {std::lock_guard<std::mutex> lock(namPipelineMutex);}

 namPipelineCv.notify_all();

 for(auto& worker:namPipelineWorkers)if(worker.joinable())worker.join();

 namPipelineWorkersStarted.store(false);

}

bool PrimoPreNamAudioProcessor::namTaskReady(int chunk,int stage,const NamStageDef& def,uint64_t generation) const {

 const auto index=(size_t)chunk*(size_t)namPipelineMaxStages+(size_t)stage;

 if(namTaskStarted[index].load()==generation)return false;

 if(stage>0&&namTaskDone[index-1].load()!=generation)return false;

 if(chunk>0&&namTaskDone[index-(size_t)namPipelineMaxStages].load()!=generation)return false;

 if(chunk>0&&def.extraDep>=0&&namTaskDone[(size_t)(chunk-1)*(size_t)namPipelineMaxStages+(size_t)def.extraDep].load()!=generation)return false;

 return true;

}

void PrimoPreNamAudioProcessor::namPipelineWorkerLoop(int slot){

 uint64_t seenGeneration=0;

 while(true){

  NamPipelineContext context;
  std::array<NamStageDef,namPipelineMaxStages> stages{};
  int chunkCount=0,stageCount=0;
  uint64_t generation=0;

  {
   std::unique_lock<std::mutex> lock(namPipelineMutex);

   namPipelineCv.wait(lock,[&]{return namPipelineShutdown.load()||namPipelineGeneration>seenGeneration;});

   if(namPipelineShutdown.load())return;

   generation=namPipelineGeneration;seenGeneration=generation;
   context=namPipelineContext;stages=namPipelineStages;
   chunkCount=namPipelineChunkCount;stageCount=namPipelineStageCount;
  }

  int myStage=-1;

  for(int s=0;s<stageCount;++s)if(stages[(size_t)s].worker==slot){myStage=s;break;}

  if(myStage<0||context.buffer==nullptr||context.routeModels==nullptr)continue;

  const auto& def=stages[(size_t)myStage];
  int spin=0;

  for(int chunk=0;chunk<chunkCount;){
   if(namTaskReady(chunk,myStage,def,generation)){
    namTaskStarted[(size_t)chunk*(size_t)namPipelineMaxStages+(size_t)myStage].store(generation);
    const int offset=chunk*NamWrapper::quantum;
    const int count=std::min(NamWrapper::quantum,context.sliceSamples-offset);
    runNamPipelineStage(*context.buffer,context.channels,offset,count,slot,(*context.routeModels)[(size_t)slot],namPipelineChunks[(size_t)chunk]);
    namTaskDone[(size_t)chunk*(size_t)namPipelineMaxStages+(size_t)myStage].store(generation);
    namPipelineCompleted.fetch_add(1);
    ++chunk;
   }else{
    namPipelineSpinPause(spin);
   }
  }

 }

}

void PrimoPreNamAudioProcessor::runNamPipelineStage(juce::AudioBuffer<float>& b,int channels,int offset,int count,int slot,NamWrapper* model,NamPipelineChunk& ctx){

 if(!model||!ctx.namRender[(size_t)slot])return;

 auto renderNam=[&](NamWrapper& m){

  if(channels!=2||!ctx.msMode[(size_t)slot]){m.process(b,offset,count);return;}

  auto* midChannel=b.getWritePointer(0,offset);

  auto* side=b.getWritePointer(1,offset);

  for(int i=0;i<count;++i){

   const float left=midChannel[i],right=side[i];

   midChannel[i]=0.5f*(left+right);

   side[i]=0.5f*(left-right);

  }

  m.process(b,offset,count);

  const float balance=ctx.msBalance[(size_t)slot];

  const float midGain=1.f-std::max(0.f,balance);

  const float sideGain=1.f+std::min(0.f,balance);

  for(int i=0;i<count;++i){

   const float mid=midChannel[i]*midGain,sideGainSample=side[i]*sideGain;

   midChannel[i]=mid+sideGainSample;

   side[i]=mid-sideGainSample;

  }

 };

 if(modelPreview.slot!=slot||!modelPreview.crossfade){renderNam(*model);return;}

 auto* original=models[(size_t)slot].get();

 if(!previewMix.isSmoothing()&&previewMix.getCurrentValue()==0.f){

  if(original)renderNam(*original);

  return;

 }

 NamDryBlock input{},preview{};

 auto capture=[&](NamDryBlock& dry){
  for(int c=0;c<channels;++c)std::copy_n(b.getReadPointer(c,offset),count,dry[(size_t)c].begin());
 };

 capture(input);

 // The preview capture renders the stored preview model, which is null in
 // the commit-remaining state (slot was empty): the capture then holds the
 // untouched input, preserving the ramp slope exactly as before.
 if(modelPreview.model)renderNam(*modelPreview.model);

 capture(preview);

 for(int c=0;c<channels;++c)std::copy_n(input[(size_t)c].begin(),count,b.getWritePointer(c,offset));

 if(original)renderNam(*original);

 for(int i=0;i<count;++i){

  const auto mixValue=previewMix.getNextValue();

  for(int c=0;c<channels;++c){

   const auto sample=b.getSample(c,offset+i);

   b.setSample(c,offset+i,juce::jmap(mixValue,sample,preview[(size_t)c][(size_t)i]));

  }

 }

}

void PrimoPreNamAudioProcessor::processSlice(juce::AudioBuffer<float>& full,int blockOffset,bool fadingOut,std::array<float,3>& reductions){

 auto b=getBusBuffer(full,false,0);

 juce::ScopedNoDenormals denormals;

 pingMuteEnd=0;

 int channels=getMainBusNumInputChannels(), n=b.getNumSamples();

 for(int c=channels;c<b.getNumChannels();++c)b.clear(c,0,n);

 if(!n || !channels)return;

 const bool parallelSyncingThisBlock=parallelSamplesLeft==0 && parallelWarmupSamples==0;

 // Reject non-finite upstream samples before they can poison recurrent models or IIR history.

 for(int c=0;c<channels;++c)for(int i=0;i<n;++i)if(!std::isfinite(b.getSample(c,i))){b.setSample(c,i,0);clipped=true;}

 tuner.push(b,channels);

 const int referenceLatency=getLatencySamples()-truePeakLimiter.getLatency();

 const bool captureReference=n<=reference.getNumSamples();

 if(captureReference){

  for(int i=0;i<n;++i){

   const auto dry=referenceDelay.tick({b.getSample(0,i),channels==2?b.getSample(1,i):0.0f},referenceLatency);

   for(int c=0;c<channels;++c)reference.setSample(c,i,dry[(size_t)c]);

  }

 }

 referenceMix.setTargetValue(value("reference_ab"));

 referenceGain.setTargetValue(juce::Decibels::decibelsToGain(value("reference_gain")));

 if(outputGainEvents.size==0)outputGain.setTargetValue(juce::Decibels::decibelsToGain(value("output_gain")));

 sendGain.setTargetValue(juce::Decibels::decibelsToGain(value("send_gain")));

 returnGain.setTargetValue(juce::Decibels::decibelsToGain(value("hw_return_gain")));

 float blockReduction=0,blockGateReduction=0;

 const int requestedPosition=juce::roundToInt(value("hw_position"));

 const bool zeroLatencyRoute=!pingInProgress && effectiveHardwareLatency==0 && requestedPosition<13 && value("hw_latency")==0;

 const int hardwarePosition=zeroLatencyRoute?requestedPosition:effectiveHardwarePosition;

 const int hardwareMode=zeroLatencyRoute?juce::roundToInt(value("hw_routing")):effectiveHardwareMode;

 const bool hardwareEnabled=!pingInProgress && hardwareAllowed() && (zeroLatencyRoute||effectiveHardware);

 const int replacedSection=hardwareEnabled && hardwarePosition>=13 ? hardwarePosition-13 : -1;

 auto renderRoute=[&](InternalRouteState& path,juce::AudioBuffer<float>& b,int order,bool outgoing,

                      const std::array<NamWrapper*,4>& routeModels,IRStage* routeIR){

 for(size_t i=0;i<path.eqSmooth.size();++i)path.eqSmooth[i].setTargetValue(value(eqIds[i]));

 path.inputGain.setTargetValue(juce::Decibels::decibelsToGain(value("input_gain")));

 path.polarity.setTargetValue(value("phase_flip")>0.5f?-1.0f:1.0f);

 const bool autoEnabled=value("auto_gain")>0.5f, asymmetric=value("drive_type")>0.5f;

 path.drive.setTargetValue(value("drive_amount")/100);path.trim.setTargetValue(juce::Decibels::decibelsToGain(value("trim")));

 path.match.setTargetValue(juce::Decibels::decibelsToGain(value("match")));path.mix.setTargetValue(value("mix")/100);path.warm.setTargetValue(value("warm")/100);

 const float inputPole=(float)std::exp(-1/(rate*0.3));

 const bool advancedCarver=value("carver_advanced")>0.5f;

 const float attackPole=(float)std::exp(-1/(rate*(advancedCarver?value("carver_attack_ms")*0.001:0.005)));

 const float threshold=advancedCarver?juce::Decibels::decibelsToGain(value("carver_threshold_db")):1.f;

 const float carverQ=advancedCarver?value("carver_q"):0.8f;

 const float carverDepth=value("carver_dynamic");

 const float carverFrequency=150+value("carver_boxiness")*6.5f;

 const int carverType=value("carver_mode")>0.5f?3:2;

 const float recoveryPole=advancedCarver?(float)std::exp(-1/(rate*value("carver_release_ms")*0.001)):(float)std::exp(-1/(rate*(0.02+value("carver_recovery")*0.0098)));

 const auto processingOrder=decodeOrder(order);

 for(size_t i=0;i<path.moduleWet.size();++i)path.moduleWet[i].setTargetValue(1-value(moduleBypass[i]));

 auto sidechain=getBusCount(true)>2?getBusBuffer(full,true,2):juce::AudioBuffer<float>{};

 const bool externalAvailable=sidechain.getNumChannels()>0;

 const bool useExternal=externalAvailable && value("dyn_sc_ext")>0.5f;

 const float detectorHpf=value("dyn_sc_hpf");


 auto captureDry=[&](NamDryBlock& dry,int offset,int count){

  for(int c=0;c<channels;++c)std::copy_n(b.getReadPointer(c,offset),count,dry[(size_t)c].begin());

 };

 auto decideNam=[&](size_t slot,size_t module,NamPipelineChunk& ctx){
  auto& resume=path.namResume[slot];
  ctx.msMode[slot]=value(namMsModeIds[slot])>0.5f;
  ctx.msBalance[slot]=value(namMsBalanceIds[slot]);
  auto* model=routeModels[slot];
  if(!model){resume.suspended=false;resume.warmup=0;resume.wet.setCurrentAndTargetValue(1);ctx.namRender[slot]=false;return;}
  if(path.moduleWet[module].getCurrentValue()==0 && path.moduleWet[module].getTargetValue()==0){
   resume.suspended=true;
   ctx.namRender[slot]=false;
   return;
  }
  if(resume.suspended){
   resume.suspended=false;
   resume.warmup=juce::roundToInt(rate*0.05)+2*model->getLatencySamples();
   resume.wet.setCurrentAndTargetValue(0);
  }
  ctx.namRender[slot]=true;
 };

 auto blendModule=[&](const NamDryBlock& dry,StereoDelay& delay,int samples,size_t module,size_t slot,int offset,int count){

  auto& resume=path.namResume[slot];

  for(int i=0;i<count;++i){

   const auto aligned=delay.tick({dry[0][(size_t)i],dry[1][(size_t)i]},samples);

   float wet=path.moduleWet[module].getNextValue();

   if(wet>0){

    if(resume.warmup>0){--resume.warmup;wet=0;}

    else if(resume.wet.getCurrentValue()<1){resume.wet.setTargetValue(1);wet*=resume.wet.getNextValue();}

   }

   if(wet<1)for(int c=0;c<channels;++c)b.setSample(c,offset+i,juce::jmap(wet,aligned[(size_t)c],b.getSample(c,offset+i)));

  }

 };

 const auto& processingModels=routeModels;

 if(!outgoing){

  const float gain=juce::jmap(path.moduleWet[4].getCurrentValue(),1.f,path.inputGain.getCurrentValue()*path.polarity.getCurrentValue());

  const bool stable=canRenderParallelRoute() && !autoEnabled && path.autoLevel==1.f

      && !path.driveSuspended && !path.inputGain.isSmoothing() && !path.polarity.isSmoothing()

      && !path.moduleWet[4].isSmoothing() && path.moduleWet[0].getCurrentValue()==0.f

      && path.moduleWet[0].getTargetValue()==0.f && path.moduleWet[1].getCurrentValue()==0.f

      && path.moduleWet[1].getTargetValue()==0.f && value("gate_enabled")<0.5f

      && value("dyn_enabled")<0.5f && path.gate.isFullyDry() && path.dynamics.isFullyDry()

      && path.moduleWet[2].getCurrentValue()==1.f && path.moduleWet[2].getTargetValue()==1.f

      && path.mix.getCurrentValue()>0.f && path.mix.getTargetValue()>0.f;

  if(!stable || gain!=linearHistoryGain)linearHistorySamples=0;

  if(stable)linearHistorySamples=std::min(256,linearHistorySamples+std::min(256,n));

  linearHistoryGain=gain;

 }

  const int chunkCount=(n+NamWrapper::quantum-1)/NamWrapper::quantum;

  int activeNamModels=0;for(auto* m:routeModels)if(m)++activeNamModels;

  // The four NAM slots form a serial chain, so a NAM stage cannot run in
  // parallel with the previous stage of the same chunk. Parallelism comes
  // from pipelining across chunks: slot workers process chunk c of their
  // stage while the audio thread advances chunk c+1 through the stages it
  // owns. Eligibility is conservative; transitions, previews, ping and
  // parallel-route warmup always take the sequential path.
  const bool pipelineWanted=!outgoing&&namPipelineWorkersStarted.load()&&namPipelineOption.load()
   &&!pingInProgress.load()&&modelPreview.model==nullptr
   &&parallelSamplesLeft==0&&parallelWarmupSamples==0&&!fadingOut
   &&chunkCount>=4&&chunkCount<=(int)namPipelineChunks.size()
   &&activeNamModels>=2&&channels>=1&&channels<=2;

  // Adaptive fallback: after a slice in which the audio thread stalled
  // excessively waiting for workers (see the wait loop below), run the
  // bit-identical sequential renderer for a bounded cooldown instead of
  // repeatedly paying the publish/notify/spin overhead (the failure mode
  // at small host buffers). Cooldown is counted in slices and only ever
  // moves in the sequential direction, so output cannot change.
  bool usePipeline=pipelineWanted;
  if(usePipeline&&namPipelineCooldownBlocks>0){--namPipelineCooldownBlocks;usePipeline=false;}

  if(!outgoing)lastBlockUsedNamPipeline.store(usePipeline);

  NamPipelineChunk localChunk{};

  auto ctxFor=[&](int c)->NamPipelineChunk&{return usePipeline?namPipelineChunks[(size_t)c]:localChunk;};

  std::array<NamStageDef,namPipelineMaxStages> stageDefs{};
  int stageCount=0;

  auto addStage=[&](NamStageKind kind,int worker,int slot,int module,int section,int latencySamples){
   const int index=stageCount++;
   stageDefs[(size_t)index]={kind,slot,module,worker,-1,section,latencySamples};
   return index;
  };

  const int setupStage=addStage(NamStageKind::setup,-1,-1,-1,-1,0);

  int preGainStage=-1,eqDspStage=-1,irDspStage=-1,drivePreStage=-1;
  int blendPreStage=-1,blendEqStage=-1,blendTapeStage=-1,drivePostStage=-1;

  for(int section:processingOrder){

   const bool before=hardwarePosition==section+1||hardwarePosition==section+13;

   if(before)addStage(NamStageKind::hardwareBefore,-1,-1,-1,section,0);

   if(section!=replacedSection)switch(section){

    case 0:{
     preGainStage=addStage(NamStageKind::preGain,-1,0,4,section,0);
     if(processingModels[0])addStage(NamStageKind::nam,0,0,-1,section,0);
     blendPreStage=addStage(NamStageKind::blend,-1,0,4,section,processingModels[0]?processingModels[0]->getLatencySamples():0);
     break;}

    case 1:{addStage(NamStageKind::filter,-1,-1,-1,section,0);break;}

    case 2:{
     eqDspStage=addStage(NamStageKind::eqDsp,-1,1,1,section,0);
     if(processingModels[1])addStage(NamStageKind::nam,1,1,-1,section,0);
     blendEqStage=addStage(NamStageKind::blend,-1,1,1,section,processingModels[1]?processingModels[1]->getLatencySamples():0);
     break;}

    case 3:{addStage(NamStageKind::dynamics,-1,-1,-1,section,0);break;}

    case 4:{
     drivePreStage=addStage(NamStageKind::drivePre,-1,2,2,section,0);
     if(processingModels[2])addStage(NamStageKind::nam,2,2,-1,section,0);
     drivePostStage=addStage(NamStageKind::drivePost,-1,2,2,section,0);
     break;}

    case 5:{
     irDspStage=addStage(NamStageKind::irDsp,-1,3,3,section,0);
     if(processingModels[3])addStage(NamStageKind::nam,3,3,-1,section,0);
     const int tapeLatency=(routeIR?routeIR->latency():0)+(processingModels[3]?processingModels[3]->getLatencySamples():0);
     blendTapeStage=addStage(NamStageKind::blend,-1,3,3,section,tapeLatency);
     break;}

   }

   if(hardwarePosition==section+7)addStage(NamStageKind::hardwareAfter,-1,-1,-1,section,0);

  }

  if(hardwarePosition==0)addStage(NamStageKind::hardwareFinal,-1,-1,-1,-1,0);

  // Cross-chunk state also flows through the blend/drive-post stages that
  // advance the module smoothers and NAM resume state read by the next
  // chunk's deciding stage; encode those edges explicitly.
  // The EQ stage reads the live smoothed EQ values (neutral check), so the
  // next chunk's EQ skip must wait for the previous chunk's EQ stage.
  if(setupStage>=0&&eqDspStage>=0)stageDefs[(size_t)setupStage].extraDep=eqDspStage;
  if(preGainStage>=0&&blendPreStage>=0)stageDefs[(size_t)preGainStage].extraDep=blendPreStage;
  if(eqDspStage>=0&&blendEqStage>=0)stageDefs[(size_t)eqDspStage].extraDep=blendEqStage;
  if(irDspStage>=0&&blendTapeStage>=0)stageDefs[(size_t)irDspStage].extraDep=blendTapeStage;
  if(drivePreStage>=0&&drivePostStage>=0)stageDefs[(size_t)drivePreStage].extraDep=drivePostStage;

  auto runMainStage=[&](const NamStageDef& def,int chunk){

   auto& ctx=ctxFor(chunk);

   const int offset=chunk*NamWrapper::quantum;

   const int count=std::min(NamWrapper::quantum,n-offset);

   switch(def.kind){

   case NamStageKind::setup:{

    ctx.upstreamLatency=0;

    for(size_t i=0;i<ctx.eq.size();++i)ctx.eq[i]=path.eqSmooth[i].skip(count);

    break;}

   case NamStageKind::hardwareBefore:{

    if(!outgoing)processHardware(full,b,offset,count,hardwareEnabled,hardwareMode);

    if(hardwareEnabled)ctx.upstreamLatency+=effectiveHardwareLatency;

    break;}

   case NamStageKind::hardwareAfter:{

    if(!outgoing){processHardware(full,b,offset,count,hardwareEnabled,hardwareMode);if(hardwareEnabled)ctx.upstreamLatency+=effectiveHardwareLatency;}

    break;}

   case NamStageKind::hardwareFinal:{

    if(!outgoing)processHardware(full,b,offset,count,hardwareEnabled,hardwareMode);

    break;}

   case NamStageKind::preGain:{

    captureDry(ctx.dry[0],offset,count);

    for(int i=offset;i<offset+count;++i) {

     float gain=path.inputGain.getNextValue(), power=0;

     for(int c=0;c<channels;++c){auto x=b.getSample(c,i)*gain;power+=x*x;}

     path.energy=inputPole*path.energy+(1-inputPole)*power/(float)channels;

     // Auto gain targets -18 dBFS RMS, capped at +/- 18 dB; noise gate prevents silence pumping.

     float target=autoEnabled && path.energy>1e-8f ? juce::jlimit(0.1258925f,7.943282f,0.1258925f/std::sqrt(path.energy)):1;

     path.autoLevel=inputPole*path.autoLevel+(1-inputPole)*target;

     gain*=path.polarity.getNextValue();

     for(int c=0;c<channels;++c)b.setSample(c,i,b.getSample(c,i)*gain*path.autoLevel);

    }

    decideNam(0,4,ctx);

    break;}

   case NamStageKind::blend:{

    auto& delay=def.slot==0?path.preDryDelay:def.slot==1?path.eqDryDelay:path.tapeDryDelay;

    blendModule(ctx.dry[(size_t)def.slot],delay,def.latencySamples,(size_t)def.module,(size_t)def.slot,offset,count);

    ctx.upstreamLatency+=def.latencySamples;

    break;}

   case NamStageKind::filter:{

    path.hp.set(rate,ctx.eq[0],0.7071f,0,0);path.lp.set(rate,ctx.eq[1],0.7071f,0,1);

    auto& filters=path.moduleWet[0];

    const bool filtersSuspended=filters.getCurrentValue()==0.f && filters.getTargetValue()==0.f;

    if(!filtersSuspended)for(int i=offset;i<offset+count;++i) {

     const float filterWet=filters.getNextValue();

     for(int c=0;c<channels;++c){

      const float dry=b.getSample(c,i);

      b.setSample(c,i,juce::jmap(filterWet,dry,path.lp.tick(c,path.hp.tick(c,dry))));

     }

    }

    break;}

   case NamStageKind::eqDsp:{

    captureDry(ctx.dry[1],offset,count);

    path.low.set(rate,ctx.eq[2],0.7071f,ctx.eq[3],3);path.mid.set(rate,ctx.eq[4],ctx.eq[6],ctx.eq[5],2);path.high.set(rate,ctx.eq[7],0.7071f,ctx.eq[8],4);

    if(!advancedCarver){

     path.carverSamplesUntilUpdate=0;

     const float response=path.carverEnvelope/0.1258925f;

     const float cut=-12*carverDepth/100*juce::jlimit(0.0f,1.0f,response);

     path.carver.set(rate,carverFrequency,carverQ,cut,carverType);

    }

    const auto neutral=[&](int i){return path.eqSmooth[(size_t)i].getCurrentValue()==0.f

        && path.eqSmooth[(size_t)i].getTargetValue()==0.f;};

    const bool eqSuspended=carverDepth<=0.f && neutral(3) && neutral(5) && neutral(8)

        && path.moduleWet[1].getCurrentValue()==0.f && path.moduleWet[1].getTargetValue()==0.f;

    if(eqSuspended){path.carverEnvelope=0;path.carverSamplesUntilUpdate=0;}

    else for(int i=offset;i<offset+count;++i){

     // The coefficient clock follows EQ samples across host callback boundaries.

     if(advancedCarver && path.carverSamplesUntilUpdate--==0){

      const float response=juce::Decibels::gainToDecibels(path.carverEnvelope/threshold)/12.f;

      const float cut=-12*carverDepth/100*juce::jlimit(0.0f,1.0f,response);

      path.carver.set(rate,carverFrequency,carverQ,cut,carverType);

      path.carverSamplesUntilUpdate=NamWrapper::quantum-1;

     }

     float power=0;

     for(int c=0;c<channels;++c){

      const float x=b.getSample(c,i);power+=x*x;

      b.setSample(c,i,path.carver.tick(c,path.high.tick(c,path.mid.tick(c,path.low.tick(c,x)))));

     }

     float e=std::sqrt(power/(float)channels);float pole=e>path.carverEnvelope?attackPole:recoveryPole;

     path.carverEnvelope=pole*path.carverEnvelope+(1-pole)*e;

    }

    decideNam(1,1,ctx);

    break;}

   case NamStageKind::dynamics:{

    path.gate.process(b,offset,count,value("gate_enabled")>0.5f,value("gate_threshold"),value("gate_hold"),value("gate_release"));blockGateReduction=juce::jmax(blockGateReduction,path.gate.getReductionDb());

    NamDryBlock keyData{};float* keyPointers[]={keyData[0].data(),keyData[1].data()};juce::AudioBuffer<float> alignedKey(keyPointers,2,count);

    for(int i=0;i<count;++i){

     std::array<float,2> sample{};

     if(externalAvailable){

      sample[0]=finiteAudio(sidechain.getSample(0,offset+i));

      sample[1]=sidechain.getNumChannels()==2?finiteAudio(sidechain.getSample(1,offset+i)):sample[0];

     }

     const auto key=path.sidechainDelay.tick(sample,ctx.upstreamLatency);

     if(useExternal)for(int ch=0;ch<2;++ch)alignedKey.setSample(ch,i,key[(size_t)ch]);

    }

    const DynamicsStage::Settings settings={value("dyn_enabled")>0.5f,value("dyn_threshold"),value("dyn_ratio"),value("dyn_attack"),value("dyn_release"),value("dyn_knee"),value("dyn_makeup"),value("dyn_mix")};

    const bool trace=!outgoing && useExternal && settings.enabled && path.gate.isFullyDry()

        && !path.driveSuspended && canRenderParallelRoute() && path.driveStage.usesFixedLatency()

        && (ctx.upstreamLatency==0 || ctx.upstreamLatency==path.driveStage.getLatencySamples());

    if(trace && ctx.upstreamLatency==0){

     if(gainCount==0){

      for(auto& checkpoint:detectorCheckpoints)checkpoint.age=-1;

     }

     if(detectorCheckpoints[0].age<0 || detectorCheckpoints[0].age>=64){

      detectorCheckpoints[1]=detectorCheckpoints[0];

      detectorCheckpoints[0]={path.dynamics,0};

     }

     for(auto& checkpoint:detectorCheckpoints)if(checkpoint.age>=0)checkpoint.age+=count;

    }

    std::array<float,64> gains;

    path.dynamics.process(b,offset,count,settings,useExternal?&alignedKey:nullptr,detectorHpf,0,trace?gains.data():nullptr);

    if(!outgoing){

     if(!trace || previousDetectorSettings!=settings || previousDetectorHpf!=detectorHpf)gainCount=0;

     if(trace){

      previousDetectorSettings=settings;

      previousDetectorHpf=detectorHpf;

      for(int i=0;i<count;++i){detectorGains[gainWrite]=gains[i];gainWrite=(gainWrite+1)%256;}

      gainCount=std::min(256,gainCount+count);

     }

    }

    blockReduction=juce::jmax(blockReduction,path.dynamics.getReductionDb());

    break;}

   case NamStageKind::drivePre:{

    for(int i=0;i<count;++i){float t=path.trim.getNextValue();for(int c=0;c<channels;++c){ctx.dry[2][(size_t)c][(size_t)i]=b.getSample(c,offset+i);b.setSample(c,offset+i,b.getSample(c,offset+i)*t);}}

    for(int i=0;i<count;++i){ctx.driveAmounts[(size_t)i]=path.drive.getNextValue();ctx.driveWarms[(size_t)i]=path.warm.getNextValue();ctx.driveWetLevels[(size_t)i]=path.mix.getNextValue()*path.moduleWet[2].getNextValue();ctx.driveMatches[(size_t)i]=path.match.getNextValue();}

    const auto end=std::make_reverse_iterator(ctx.driveWetLevels.begin());

    const auto start=std::make_reverse_iterator(ctx.driveWetLevels.begin()+count);

    const int trailingDry=(int)std::distance(start,std::find_if(start,end,[](float wet){return wet>0.0f;}));

    const bool audible=trailingDry<count;

    // A short zero crossing in automation must not suspend the Drive path.

    path.driveDrySamples=audible?trailingDry:juce::jmin(NamWrapper::quantum,path.driveDrySamples+count);

    auto* driveModel=processingModels[2];

    const int modelLatency=driveModel?driveModel->getLatencySamples():0;

    const int firLatency=path.driveStage.getLatencySamples();

    const bool suspend=!audible && ((!driveModel && firLatency==0) || path.driveDrySamples>=NamWrapper::quantum);

    if(!outgoing && suspend)gainCount=0;

    if(!suspend){

     if(path.driveSuspended){

      path.driveStage.resetHistory();

      // Feed the retained NAM state new input while its output is still muted.

      path.driveWarmup=(driveModel?juce::roundToInt(rate*0.05)+2*modelLatency:0)+2*firLatency;

      path.driveResumeWet.setCurrentAndTargetValue(0.0f);

      path.driveSuspended=false;

     }

    }else if(driveModel || firLatency!=0){

     path.driveSuspended=true;

    }

    ctx.driveSuspend=suspend;

    ctx.driveParallelDelay=firLatency+modelLatency;

    ctx.msMode[2]=value(namMsModeIds[2])>0.5f;

    ctx.msBalance[2]=value(namMsBalanceIds[2]);

    ctx.namRender[2]=!suspend && driveModel!=nullptr;

    break;}

   case NamStageKind::drivePost:{

    if(!ctx.driveSuspend)path.driveStage.process(b,offset,count,ctx.driveAmounts,ctx.driveWarms,asymmetric,value("drive_legacy")>0.5f);

    for(int i=0;i<count;++i){auto delayed=path.consoleDryDelay.tick({ctx.dry[2][0][(size_t)i],ctx.dry[2][1][(size_t)i]},ctx.driveParallelDelay);

     float wet=ctx.driveWetLevels[(size_t)i];

     if(wet>0.0f){

      if(path.driveWarmup>0){--path.driveWarmup;wet=0.0f;}

      else{

       path.driveResumeWet.setTargetValue(1.0f);

       wet*=path.driveResumeWet.getNextValue();

      }

     }

     for(int c=0;c<channels;++c)b.setSample(c,offset+i,juce::jmap(wet,delayed[(size_t)c],b.getSample(c,offset+i)*ctx.driveMatches[(size_t)i]));

    }

    ctx.upstreamLatency+=ctx.driveParallelDelay;

    break;}

   case NamStageKind::irDsp:{

    captureDry(ctx.dry[3],offset,count);

    const float tapeWet=value("ir_enabled")>0.5f?value("ir_mix")/100:0.f;

    // Always run the stage: its internal wet ramp (30 ms) crossfades enable/disable
    // transitions and its latency-matched dry delay must keep advancing while
    // disabled, otherwise resuming clicks (live finding, Dec 2026). The FIR
    // itself is still skipped inside IRStage once wet has settled to zero.

    if(routeIR)routeIR->process(b,offset,count,tapeWet,value("ir_gain"));

    // Shadow IR is not rendered in lockstep either (see decideNam note):
    // after a bank swap it fills during warmup while the outgoing route plays.

    decideNam(3,3,ctx);

    break;}

   default:
    break;

   }

  };

  if(!usePipeline){

   for(int chunk=0;chunk<chunkCount;++chunk){

    const int offset=chunk*NamWrapper::quantum;

    const int count=std::min(NamWrapper::quantum,n-offset);

    for(int s=0;s<stageCount;++s){

     const auto& def=stageDefs[(size_t)s];

     if(def.kind==NamStageKind::nam)
      runNamPipelineStage(b,channels,offset,count,def.slot,processingModels[(size_t)def.slot],ctxFor(chunk));
     else
      runMainStage(def,chunk);

    }

   }

  }else{

   uint64_t generation=0;

   {
    NamPipelineContext context;
    context.buffer=&b;
    context.routeModels=&routeModels;
    context.channels=channels;
    context.sliceSamples=n;

    std::lock_guard<std::mutex> lock(namPipelineMutex);
    namPipelineContext=context;
    namPipelineStages=stageDefs;
    namPipelineChunkCount=chunkCount;
    namPipelineStageCount=stageCount;
    namPipelineCompleted.store(0);
    generation=++namPipelineGeneration;
   }

   namPipelineCv.notify_all();

   const uint64_t totalTasks=(uint64_t)chunkCount*(uint64_t)stageCount;
   int spin=0;
   uint64_t stallSweeps=0;

   while(namPipelineCompleted.load()<totalTasks){

    bool progressed=false;

    for(int chunk=0;chunk<chunkCount;++chunk){

     for(int s=0;s<stageCount;++s){

      const auto& def=stageDefs[(size_t)s];

      if(def.worker!=-1)continue;

      if(!namTaskReady(chunk,s,def,generation))continue;

      namTaskStarted[(size_t)chunk*(size_t)namPipelineMaxStages+(size_t)s].store(generation);

      runMainStage(def,chunk);

      namTaskDone[(size_t)chunk*(size_t)namPipelineMaxStages+(size_t)s].store(generation);

      namPipelineCompleted.fetch_add(1);

      progressed=true;

     }

     if(namPipelineCompleted.load()>=totalTasks)break;

    }

    if(namPipelineCompleted.load()<totalTasks&&!progressed){++stallSweeps;namPipelineSpinPause(spin);}

   }

   namPipelineStallSweeps+=stallSweeps;

   // A sweep is a full chunk x stage scan with no main-thread progress:
   // thousands of them in one slice mean the workers are the bottleneck
   // and the scheduling overhead rivals the work itself. Cool down to
   // sequential rendering rather than risking deadline misses; the two
   // renderers are required to be bit-identical.
   // Only small blocks cool down: there the publish/notify overhead can
   // rival the work itself. At larger blocks the audio thread legitimately
   // waits on NAM workers (that is the pipeline working as intended), so
   // stall sweeps alone must not disable it.
   if(chunkCount<=4&&stallSweeps>32768)namPipelineCooldownBlocks=512;

  }

 };



 const std::array<NamWrapper*,4> mainModels{activeModel(0),activeModel(1),activeModel(2),activeModel(3)};

 const std::array<NamWrapper*,4> oldRouteModels{shadowModels[0].get(),shadowModels[1].get(),shadowModels[2].get(),shadowModels[3].get()};

 if(parallelSamplesLeft>0){

  for(int c=0;c<channels;++c)outgoingAudio.copyFrom(c,0,b,c,0,n);

  juce::AudioBuffer<float> previous(outgoingAudio.getArrayOfWritePointers(),channels,n);

  renderRoute(outgoingRoute,previous,outgoingOrder,true,oldRouteModels,shadowIR.get());

 }

 renderRoute(*this,b,activeOrder,false,mainModels,ir.get());

 reductions[0]=std::max(reductions[0],blockReduction);reductions[1]=std::max(reductions[1],blockGateReduction);

 auto* gainParameter=outputGainEvents.size>0?apvts.getParameter("output_gain"):nullptr;

 for(int i=0;i<n;++i){

  while(outputGainEventOffset<=blockOffset+i){

   outputGain.setTargetValue(juce::Decibels::decibelsToGain(gainParameter->convertFrom0to1((float)outputGainEventValue)));

   advanceOutputGainEvent();

  }

  routeFadeLevel=juce::jlimit(0,routeFadeLength,routeFadeLevel+(fadingOut?-1:1));

  if(parallelWarmupSamples>0){

   // Keep the old audio audible while the candidate NAM/IR history fills.

   for(int c=0;c<channels;++c)b.setSample(c,i,outgoingAudio.getSample(c,i));

   --parallelWarmupSamples;

  }else if(parallelSamplesLeft>0){

   const int length=2*routeFadeLength;

   const float phase=juce::MathConstants<float>::halfPi*(float)(length-parallelSamplesLeft+1)/(float)length;

   const float oldGain=std::cos(phase),newGain=std::sin(phase);

   for(int c=0;c<channels;++c)

    b.setSample(c,i,oldGain*outgoingAudio.getSample(c,i)+newGain*b.getSample(c,i));

   --parallelSamplesLeft;

  }else if(routeFadeLevel<routeFadeLength){

   // Bridge the serial graph change before the output gain, reference mix and limiter.

   const float phase=juce::MathConstants<float>::halfPi*(float)routeFadeLevel/(float)routeFadeLength;

   const float wet=std::sin(phase);

   const float dry=std::cos(phase);

   for(int c=0;c<channels;++c){

    const float aligned=captureReference && !hardwareEnabled?reference.getSample(c,i):0.f;

    b.setSample(c,i,wet*b.getSample(c,i)+dry*aligned);

   }

  }

  const float g=outputGain.getNextValue();

  for(int c=0;c<channels;++c){

   const float x=b.getSample(c,i)*g;

   if(!std::isfinite(x))clipped=true;

   b.setSample(c,i,finiteAudio(x));

  }

 }

 if(!parallelReady && parallelSyncingThisBlock){

  parallelResyncSamples=juce::jmin(parallelResyncTarget,parallelResyncSamples+n);

  if(parallelResyncSamples>=parallelResyncTarget)parallelReady=true;

 }

 if(captureReference){

  for(int i=0;i<n;++i){

   const auto amount=referenceMix.getNextValue(), gain=referenceGain.getNextValue();

   if(amount>0)for(int c=0;c<channels;++c)

    b.setSample(c,i,juce::jmap(amount,b.getSample(c,i),reference.getSample(c,i)*gain));

  }

 }

 outputWidth.setTargetValue(value("output_mono")>0.5f?0.f:1.f);

 for(int i=0;i<n;++i){const float width=outputWidth.getNextValue();if(channels==2&&width<1.f){float left=b.getSample(0,i),right=b.getSample(1,i),mid=left*0.5f+right*0.5f;b.setSample(0,i,mid+width*(left-mid));b.setSample(1,i,mid+width*(right-mid));}}

 const bool limit=value("limiter_enabled")>0.5f;

 const float ceiling=value("limiter_ceiling"), release=value("limiter_release");

 if(truePeakLimiter.getLatency()>0)

  reductions[2]=std::max(reductions[2],truePeakLimiter.process(b,limit,ceiling,release));

 else {

  limiter.process(b,limit,ceiling,release);

  reductions[2]=std::max(reductions[2],limiter.getReductionDb());

 }

  for(int i=0;i<n;++i){

  pingReturnLevel=i<pingMuteEnd?0:juce::jmin(pingReturnLength,pingReturnLevel+1);

  const float gain=(float)pingReturnLevel/(float)pingReturnLength;

  for(int c=0;c<channels;++c)b.setSample(c,i,finiteAudio(b.getSample(c,i)*gain));

 }

 updateOutputMeters(b);

}

void PrimoPreNamAudioProcessor::updateOutputMeters(const juce::AudioBuffer<float>& b){

 const int channels=juce::jmin(2,b.getNumChannels()),count=b.getNumSamples();if(!channels||!count)return;float blockPeak=0;

 loudness.process(b,channels);

 // RMS power detector: 99% settling in ~300 ms. Each channel is measured separately;

 // the single VU displays the louder channel, avoiding a 3 dB drop for a hard-panned source.

 const double pole=std::exp(-1/(rate*(0.3/std::log(100.0))));

 for(int i=0;i<count;++i)for(int c=0;c<channels;++c){double x=b.getSample(c,i);if(!std::isfinite(x)){x=0;clipped=true;}blockPeak=juce::jmax(blockPeak,(float)std::abs(x));meterEnergy[(size_t)c]=pole*meterEnergy[(size_t)c]+(1-pole)*x*x;}

 if(blockPeak>=1)clipped=true;auto previous=peak.load();

 if(blockPeak>=previous){peak=blockPeak;peakHoldSamples=juce::roundToInt(rate*0.75);}

 else if(peakHoldSamples>0)peakHoldSamples=juce::jmax(0,peakHoldSamples-count);

 else peak=juce::jmax(blockPeak,previous*(float)std::exp(-count/(rate*0.3)));

 for(int c=0;c<2;++c)channelRms[(size_t)c]=c<channels?(float)std::sqrt(meterEnergy[(size_t)c]):0;

 double energyMax=channels==2?juce::jmax(meterEnergy[0],meterEnergy[1]):meterEnergy[0];rms=(float)std::min(std::sqrt(energyMax),(double)std::numeric_limits<float>::max());

}

juce::String PrimoPreNamAudioProcessor::loadModel(int slot,const juce::File& file) {

 if(slot<0||slot>=4)return "Invalid slot";

 const juce::ScopedLock operation(controlLock);++slotEpoch[(size_t)slot];loading[(size_t)slot]=false;

 return loadModelImpl(slot,file);

}

juce::String PrimoPreNamAudioProcessor::loadModelImpl(int slot,const juce::File& source) {

 auto file=relocatedFile(source);

 try {

  double sr;{const juce::ScopedLock lock(getCallbackLock());sr=prepared?rate:0;}

  auto fresh=NamWrapper::load(file,sr,NamWrapper::quantum);

  auto shadow=NamWrapper::load(file,sr,NamWrapper::quantum);

  ModelPreview retired;

  {const juce::ScopedLock lock(getCallbackLock());

   if((prepared?rate:0)!=sr)throw std::runtime_error("Host sample rate changed: retry loading.");

   if(modelPreview.slot==slot){retired=std::move(modelPreview);modelPreview={};activePreviewToken=0;}

   models[(size_t)slot].swap(fresh);shadowModels[(size_t)slot].swap(shadow);

   parallelSamplesLeft=parallelWarmupSamples=parallelResyncSamples=parallelResyncTarget=0;parallelReady=true;syncLatency();

   const juce::ScopedLock state(stateLock);paths[(size_t)slot]=file.getFullPathName();apvts.state.removeProperty("namRelative"+juce::String(slot),nullptr);

   modelInfo[(size_t)slot]={paths[(size_t)slot],models[(size_t)slot]->description(),ModelState::ready,false,models[(size_t)slot]->gear};status="Loaded "+file.getFileName();

  }

  return {};

 }catch(const std::exception& e){const juce::ScopedLock lock(stateLock);

  auto& info=modelInfo[(size_t)slot];info.detail="Load failed: "+juce::String(e.what());

  if(info.state!=ModelState::ready)info.state=file.existsAsFile()?ModelState::error:ModelState::missing;

  status=info.detail;return status;

 }

}

void PrimoPreNamAudioProcessor::loadModelAsync(int slot,const juce::File& file){

 if(slot<0||slot>=4)return;

 const auto index=(size_t)slot;const auto epoch=modelEpoch.load(),ticket=++slotEpoch[index];loading[index]=true;

 loader.addJob([this,slot,index,file,epoch,ticket]{

  const juce::ScopedLock operation(controlLock);

  if(epoch==modelEpoch.load() && ticket==slotEpoch[index].load())loadModelImpl(slot,file);

  if(ticket==slotEpoch[index].load())loading[index]=false;

 });

}

uint64_t PrimoPreNamAudioProcessor::previewModelAsync(int slot,const juce::File& source){

 if(slot<0||slot>=4)return 0;

 const auto token=++previewSequence;

 requestedPreview=token;

 const auto epoch=modelEpoch.load(),ticket=slotEpoch[(size_t)slot].load();

 loader.addJob([this,slot,source,token,epoch,ticket]{

  const juce::ScopedLock operation(controlLock);

  if(token!=requestedPreview || epoch!=modelEpoch || ticket!=slotEpoch[(size_t)slot])return;

  try {

   const auto file=relocatedFile(source);

   double sr;

   {const juce::ScopedLock audio(getCallbackLock());sr=prepared?rate:0;}

   auto fresh=NamWrapper::load(file,sr,NamWrapper::quantum);

   ModelPreview retired;

   {const juce::ScopedLock audio(getCallbackLock());

    if(token!=requestedPreview || ticket!=slotEpoch[(size_t)slot])return;

    if((prepared?rate:0)!=sr)throw std::runtime_error("Host sample rate changed: retry preview.");

    retired=std::move(modelPreview);

    const auto* original=models[(size_t)slot].get();

    const bool crossfade=fresh->getLatencySamples()==(original?original->getLatencySamples():0);

    modelPreview={std::move(fresh),file,slot,token,crossfade};

    previewMix.reset(sr>0?sr:48000.0,0.010);

    previewMix.setCurrentAndTargetValue(crossfade?0.f:1.f);

    previewMix.setTargetValue(1.f);

    syncLatency();

    const juce::ScopedLock state(stateLock);status="Preview: "+file.getFileName();activePreviewToken=token;

   }

  }catch(const std::exception& e){const juce::ScopedLock lock(stateLock);status="Preview failed: "+juce::String(e.what());}

 });

 return token;

}

void PrimoPreNamAudioProcessor::finishModelPreview(uint64_t token,bool keep){

 if(!token)return;

 if(!keep){

  auto requested=token;

  requestedPreview.compare_exchange_strong(requested,0);

 }

 loader.addJob([this,token,keep]{

  const juce::ScopedLock operation(controlLock);

  ModelPreview retired;

  std::unique_ptr<NamWrapper> original;

  {const juce::ScopedLock audio(getCallbackLock());

   if(modelPreview.token!=token)return;

   const auto slot=(size_t)modelPreview.slot;

   if(keep){

    retired=std::move(modelPreview);

    original=std::move(models[slot]);

    models[slot]=std::move(retired.model);

    modelPreview={};

    if(retired.crossfade && previewMix.getCurrentValue()<1.f){

     modelPreview={std::move(original),{},(int)slot,0,true};

     const float remaining=1.f-previewMix.getCurrentValue();

     // Keep the preview ramp's own 10 ms timescale so the slope is unchanged

      // when the candidate is committed early; route crossfade does not apply.

      const int fadeSamples=juce::jmax(1,(int)std::floor(rate*0.010));

     previewMix.reset(juce::jmax(1,juce::roundToInt(remaining*fadeSamples)));

     previewMix.setCurrentAndTargetValue(remaining);

     previewMix.setTargetValue(0.f);

    }

   }else if(modelPreview.crossfade){

    modelPreview.token=0;

    previewMix.setTargetValue(0.f);

   }else{

    retired=std::move(modelPreview);

    modelPreview={};

   }

   activePreviewToken=0;

   syncLatency();

   const juce::ScopedLock state(stateLock);

   if(keep){

    paths[slot]=retired.file.getFullPathName();

    apvts.state.removeProperty("namRelative"+juce::String((int)slot),nullptr);

    modelInfo[slot]={paths[slot],models[slot]->description(),

                    models[slot]->compatible?ModelState::ready:ModelState::incompatible,false,models[slot]->gear};

   }

   status=keep?"Loaded "+retired.file.getFileName():juce::String("Preview dismissed");

  }

 });

}

bool PrimoPreNamAudioProcessor::isModelPreviewActive(uint64_t token) const{

 return token!=0 && activePreviewToken.load()==token;

}

void PrimoPreNamAudioProcessor::clearModel(int slot){

 if(slot<0||slot>=4)return;

 const juce::ScopedLock operation(controlLock);++slotEpoch[(size_t)slot];loading[(size_t)slot]=false;

 std::unique_ptr<NamWrapper> old,oldShadow;

 ModelPreview retired;

 {const juce::ScopedLock lock(getCallbackLock());

  if(modelPreview.slot==slot){retired=std::move(modelPreview);modelPreview={};activePreviewToken=0;}

  old.swap(models[(size_t)slot]);oldShadow.swap(shadowModels[(size_t)slot]);parallelSamplesLeft=parallelWarmupSamples=parallelResyncSamples=parallelResyncTarget=0;parallelReady=true;syncLatency();const juce::ScopedLock state(stateLock);paths[(size_t)slot].clear();apvts.state.removeProperty("namRelative"+juce::String(slot),nullptr);modelInfo[(size_t)slot]={};}

}

bool PrimoPreNamAudioProcessor::modelNameSuggestsCabinet(juce::StringRef pathOrName,juce::StringRef metadata){

 const auto haystack=(juce::String(pathOrName)+" "+juce::String(metadata)).toLowerCase();

 // Deliberately narrow tokens: a head-only capture plus an IR is legitimate
 // signal flow, so only names that explicitly advertise a baked-in cabinet
 // (or a combo amp, whose capture necessarily includes its speaker) warn.
 static constexpr const char* tokens[]={"amp+cab","amp + cab","amp_cab","amp-cab","amp & cab","amp and cab","with cab","with cabinet","combo"};

 for(const char* token:tokens)if(haystack.contains(token))return true;

 return false;

}

bool PrimoPreNamAudioProcessor::isDoubleCabinetRisk() const {

 if(value("reference_ab")>0.5f)return false;
 if(value("console_bypass")>0.5f||value("tape_bypass")>0.5f)return false;
 if(value("ir_enabled")<0.5f||value("ir_mix")<=0.f)return false;

 const auto amp=getModelInfo(2);

 if(amp.state!=ModelState::ready||!modelNameSuggestsCabinet(amp.path,amp.gear+" "+amp.detail))return false;

 return getIRInfo().state==ModelState::ready;

}

PrimoPreNamAudioProcessor::ModelInfo PrimoPreNamAudioProcessor::getModelInfo(int slot) const {

 if(slot<0||slot>=4)return {};

 const juce::ScopedLock lock(stateLock);auto info=modelInfo[(size_t)slot];info.loading=loading[(size_t)slot].load();return info;

}

juce::String PrimoPreNamAudioProcessor::modelName(int slot) const {const juce::ScopedLock lock(stateLock);return paths[(size_t)slot].isEmpty()?"Bypass / load .nam":juce::File(paths[(size_t)slot]).getFileName();}

juce::String PrimoPreNamAudioProcessor::getStatus() const {const juce::ScopedLock lock(stateLock);auto text=hardwareNeedsConfirmation?status+" | Hardware calibration needs confirmation.":status;return trial.description().isEmpty()?text:trial.description()+" | "+text;}

void PrimoPreNamAudioProcessor::getStateInformation(juce::MemoryBlock& data){

 const juce::ScopedLock operation(controlLock);

 juce::ValueTree tree;

 {const juce::ScopedLock audio(getCallbackLock());tree=apvts.copyState();tree.setProperty("schemaVersion",currentSchema,nullptr);const juce::ScopedLock lock(stateLock);for(int s=0;s<4;++s)tree.setProperty("nam"+juce::String(s),paths[(size_t)s],nullptr);}

 auto xml=tree.createXml();copyXmlToBinary(*xml,data);

}

void PrimoPreNamAudioProcessor::setStateInformation(const void* data,int size){

 auto xml=getXmlFromBinary(data,size);if(!xml || !xml->hasTagName("Parameters"))return;

 const juce::ScopedLock operation(controlLock);++presetTicket;installState(juce::ValueTree::fromXml(*xml));

}

void PrimoPreNamAudioProcessor::stampCurrentHardwareInsert(juce::ValueTree& tree) const {

 for(const char* id:{"hw_insert","hw_routing","hw_latency"}){

  if(auto* parameter=apvts.getRawParameterValue(id)){

   if(auto entry=tree.getChildWithProperty("id",id);entry.isValid())
    entry.setProperty("value",parameter->load(),nullptr);

  }

 }

}

void PrimoPreNamAudioProcessor::reconfirmPreservedHardwareInsert(){

 if(apvts.getRawParameterValue("hw_insert")->load()>0.5f)
  confirmHardwareCalibration();

}

bool PrimoPreNamAudioProcessor::installState(juce::ValueTree tree,bool strict){

 const int schema=(int)tree.getProperty("schemaVersion",0);

 if(schema<0 || schema>currentSchema){

  const juce::ScopedLock lock(stateLock);status="Unsupported project state version.";return false;

 }

 tree=tree.createCopy();

 tree.setProperty("schemaVersion",currentSchema,nullptr);

 for(auto* parameter:getParameters())if(auto* ranged=dynamic_cast<juce::RangedAudioParameter*>(parameter)){

  auto entry=tree.getChildWithProperty("id",ranged->paramID);

  if(!entry.isValid()){entry=juce::ValueTree("PARAM");entry.setProperty("id",ranged->paramID,nullptr);entry.setProperty("value",ranged->convertFrom0to1(ranged->getDefaultValue()),nullptr);tree.addChild(entry,-1,nullptr);}

  if(schema<5 && ranged->paramID=="drive_legacy")entry.setProperty("value",1,nullptr);

  // Schema 8: sessions saved with the old sample-peak limiter default are
  // migrated to true-peak 4x so the ceiling holds between samples. An
  // explicit sample-peak choice made after this migration (schema>=8
  // state) is honoured unchanged.
  if(schema<8 && ranged->paramID=="limiter_quality" && (float)entry.getProperty("value")==0.f)entry.setProperty("value",1,nullptr);

  float x=(float)entry.getProperty("value");if(!std::isfinite(x))x=ranged->convertFrom0to1(ranged->getDefaultValue());

  const auto& range=ranged->getNormalisableRange();entry.setProperty("value",juce::jlimit(range.start,range.end,x),nullptr);

 }

 ++modelEpoch;++irTicket;irLoading=false;for(auto& flag:loading)flag=false;

 // All disk I/O, network construction and prewarm happen before taking the audio lock.

 ModelBank staged,stagedShadow;std::array<ModelInfo,4> infos;std::array<juce::String,4> wanted;

 double sr;{const juce::ScopedLock audio(getCallbackLock());sr=prepared?rate:0;}

 for(int slot=0;slot<4;++slot){const auto i=(size_t)slot;wanted[i]=tree.getProperty("nam"+juce::String(slot)).toString();infos[i].path=wanted[i];

  if(wanted[i].isEmpty())continue;

  juce::File file=relocatedFile(juce::File(wanted[i]));wanted[i]=file.getFullPathName();infos[i].path=wanted[i];tree.setProperty("nam"+juce::String(slot),wanted[i],nullptr);

  try{staged[i]=NamWrapper::load(file,sr,NamWrapper::quantum);stagedShadow[i]=NamWrapper::load(file,sr,NamWrapper::quantum);infos[i].state=ModelState::ready;infos[i].detail=staged[i]->description();infos[i].gear=staged[i]->gear;}

  catch(const std::exception& e){infos[i].state=!file.existsAsFile()?ModelState::missing:(juce::String(e.what()).containsIgnoreCase("sample rate")?ModelState::incompatible:ModelState::error);infos[i].detail=e.what();}

 }

 std::unique_ptr<IRStage> stagedIR,stagedShadowIR;ModelInfo stagedIRInfo;stagedIRInfo.path=tree.getProperty("irPath").toString();

 if(stagedIRInfo.path.isNotEmpty())try{auto resolved=relocatedFile(juce::File(stagedIRInfo.path));stagedIRInfo.path=resolved.getFullPathName();tree.setProperty("irPath",stagedIRInfo.path,nullptr);stagedIR=IRStage::load(resolved,sr);stagedShadowIR=IRStage::load(resolved,sr);stagedIRInfo.state=ModelState::ready;stagedIRInfo.detail=stagedIR->description();}catch(const std::exception& e){stagedIRInfo.state=ModelState::error;stagedIRInfo.detail=e.what();if(strict){const juce::ScopedLock lock(stateLock);status="Preset IR failed: "+stagedIRInfo.detail;return false;}}

 if(strict)for(const auto& info:infos)if(info.state==ModelState::error||info.state==ModelState::missing||info.state==ModelState::incompatible){const juce::ScopedLock lock(stateLock);status="Preset non caricato: "+info.detail;return false;}

 ModelPreview retiredPreview;

 {const juce::ScopedLock audio(getCallbackLock());

  if((prepared?rate:0)!=sr){const juce::ScopedLock lock(stateLock);status="State restore cancelled: host sample rate changed. Retry.";return false;}

  // One publication point for parameters and all four model slots.

  retiredPreview=std::move(modelPreview);modelPreview={};activePreviewToken=0;

  apvts.replaceState(tree);models.swap(staged);shadowModels.swap(stagedShadow);ir.swap(stagedIR);shadowIR.swap(stagedShadowIR);parallelSamplesLeft=parallelWarmupSamples=parallelResyncSamples=parallelResyncTarget=0;parallelReady=true;irTail=ir?ir->seconds:0;lastFactory=juce::roundToInt(value("master_preset"));

  {const juce::ScopedLock lock(stateLock);paths.swap(wanted);modelInfo.swap(infos);irInfo=stagedIRInfo;namRoot=tree.getProperty("namRoot",namRoot).toString();presetDisplay=tree.getProperty("presetName","Custom / legacy").toString();presetNotes=tree.getProperty("presetNotes","Preset salvato dall'utente.").toString();status="Preset restored: "+presetDisplay;if(irInfo.state==ModelState::error)status="Preset restored with IR error: "+irInfo.detail;for(auto& info:modelInfo)if(info.state==ModelState::missing || info.state==ModelState::incompatible || info.state==ModelState::error){status="Preset restored with NAM errors: see each slot.";break;}}

  // A restored project cannot verify the physical I/O behind the host's buses.

  hardwareNeedsConfirmation=value("hw_insert")>0.5f;

  calibrationRate=0;

  pingActive=false;pingRequested=false;pingInProgress=false;pingResult=-1;updateDriveQuality();syncLatency();

 } // staged now owns the previous bank; destruction is off the audio callback.

 return true;

}

bool PrimoPreNamAudioProcessor::savePreset(const juce::File& f){juce::MemoryBlock data;getStateInformation(data);return f.replaceWithData(data.getData(),data.getSize());}

bool PrimoPreNamAudioProcessor::loadPreset(const juce::File& f){

 juce::MemoryBlock data;

 std::array<juce::MemoryBlock,5> embedded;

 const bool portable=f.hasFileExtension("primo-bundle");

 if(portable){

  if(!primo::bundle::read(f,data,embedded)){

   const juce::ScopedLock lock(stateLock);

   status="Portable preset failed integrity validation.";

   return false;

  }

 }else if(!f.loadFileAsData(data))return false;

 if(data.getSize()>static_cast<size_t>(std::numeric_limits<int>::max()))return false;

 auto xml=getXmlFromBinary(data.getData(),static_cast<int>(data.getSize()));

 if(!xml||!xml->hasTagName("Parameters"))return false;

 const juce::ScopedLock operation(controlLock);++presetTicket;auto tree=juce::ValueTree::fromXml(*xml);auto root=getNamLibraryRoot();

 if(portable){

  const auto cache=juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)

      .getChildFile("PrimoAudio/PrimoCSNam/BundleAssets");

  auto materialized=tree.createCopy();

  if(!primo::bundle::restoreAssets(materialized,embedded,cache)){

   materialized=tree.createCopy();

   if(!primo::bundle::restoreAssets(materialized,embedded,f.getSiblingFile(".primo-bundle-assets"))){

    const juce::ScopedLock lock(stateLock);

    status="Portable preset assets could not be cached.";

    return false;

   }

  }

  tree=std::move(materialized);

  tree.setProperty("namRoot",root.getFullPathName(),nullptr);

 }

 bool relative=false;

 const auto resolveRelative=[&](const juce::String& key,const juce::String& target){

  const auto path=tree.getProperty(key).toString();

  if(path.isEmpty())return true;

  const auto file=root.getChildFile(path);

  if(juce::File::isAbsolutePath(path) || !file.isAChildOf(root)){

   const juce::ScopedLock lock(stateLock);

   status="Preset asset path is outside the selected library.";

   return false;

  }

  relative=true;

  tree.setProperty(target,file.getFullPathName(),nullptr);

  return true;

 };

 for(int i=0;i<4;++i)

  if(!resolveRelative("namRelative"+juce::String(i),"nam"+juce::String(i)))return false;

 if(!resolveRelative("irRelative","irPath"))return false;

 if(relative)tree.setProperty("namRoot",root.getFullPathName(),nullptr);

 // File presets preserve this instance's ownership of host routing.

 for(auto key:{"hwRouteOwner","hwSendL","hwSendR","hwReturnL","hwReturnR"}){if(apvts.state.hasProperty(key))tree.setProperty(key,apvts.state.getProperty(key),nullptr);else tree.removeProperty(key,nullptr);}

 // A preset file holds no authority over this instance's physical routing:
 // keep the insert enable/routing and the ping-measured roundtrip latency
 // already validated on this instance's host buses, instead of resetting
 // them. installState still flags the calibration for confirmation, and
 // reconfirmPreservedHardwareInsert() re-validates it below against the
 // unchanged buses (it stays inactive if they are not ready).
 stampCurrentHardwareInsert(tree);

 const bool installed=installState(tree,true);

 if(installed)reconfirmPreservedHardwareInsert();

 return installed;

}

bool PrimoPreNamAudioProcessor::saveUserPreset(const juce::File& f,const juce::String& category){

 const juce::ScopedLock operation(controlLock);juce::MemoryBlock data;getStateInformation(data);auto xml=getXmlFromBinary(data.getData(),(int)data.getSize());if(!xml)return false;auto tree=juce::ValueTree::fromXml(*xml);auto root=getNamLibraryRoot();

 tree.setProperty("presetName",f.getFileNameWithoutExtension(),nullptr);tree.setProperty("presetCategory",category,nullptr);tree.setProperty("presetOrigin","Utente",nullptr);tree.removeProperty("presetId",nullptr);

 for(int i=0;i<4;++i){auto key=juce::String(i);tree.removeProperty("namRelative"+key,nullptr);auto path=tree.getProperty("nam"+key).toString();if(path.isNotEmpty()&&juce::File(path).isAChildOf(root))tree.setProperty("namRelative"+key,juce::File(path).getRelativePathFrom(root).replaceCharacter('\\','/'),nullptr);}

 tree.removeProperty("irRelative",nullptr);auto irPath=tree.getProperty("irPath").toString();if(irPath.isNotEmpty()&&juce::File(irPath).isAChildOf(root))tree.setProperty("irRelative",juce::File(irPath).getRelativePathFrom(root).replaceCharacter('\\','/'),nullptr);

 if(f.hasFileExtension("primo-bundle")){

  std::array<juce::File,5> sources;

  for(size_t i=0;i<sources.size();++i){

   const auto path=tree.getProperty(primo::bundle::keys[i]).toString();

   if(path.isNotEmpty()){

    if(!juce::File::isAbsolutePath(path))return false;

    sources[i]=juce::File(path);

    tree.setProperty("bundleName"+juce::String(static_cast<int>(i)),sources[i].getFileNameWithoutExtension(),nullptr);

   }

   tree.removeProperty(primo::bundle::keys[i],nullptr);

   tree.removeProperty(i<4?juce::Identifier("namRelative"+juce::String(static_cast<int>(i))):juce::Identifier("irRelative"),nullptr);

  }

  for(auto key:{"namRoot","hwRouteOwner","hwSendL","hwSendR","hwReturnL","hwReturnR"})tree.removeProperty(key,nullptr);

  auto state=tree.createXml();

  copyXmlToBinary(*state,data);

  return primo::bundle::save(f,data,sources);

 }

 auto saved=tree.createXml();copyXmlToBinary(*saved,data);return f.replaceWithData(data.getData(),data.getSize());

}

juce::ValueTree PrimoPreNamAudioProcessor::defaultState(int index){

 auto tree=apvts.copyState();

 tree.setProperty("schemaVersion",currentSchema,nullptr);

 for(auto* parameter:getParameters())if(auto* ranged=dynamic_cast<juce::RangedAudioParameter*>(parameter)){

  for(auto child:tree)if(child.getProperty("id").toString()==ranged->paramID)child.setProperty("value",ranged->convertFrom0to1(ranged->getDefaultValue()),nullptr);

 }

 auto set=[&](const char* id,float x){for(auto child:tree)if(child.getProperty("id").toString()==id)child.setProperty("value",x,nullptr);};

 for(int slot=0;slot<4;++slot)tree.setProperty("nam"+juce::String(slot),"",nullptr);

 if(index==1){set("hpfFreq",80);set("carver_dynamic",20);set("carver_boxiness",25);set("highGain",1.5f);}

 if(index==2){set("hpfFreq",35);set("lpfFreq",12000);set("drive_amount",12);set("warm",20);set("drive_type",1);}

 for(int slot=0;slot<4;++slot)tree.removeProperty("namRelative"+juce::String(slot),nullptr);

 tree.setProperty("presetName",juce::StringArray{"Default","Clean voice (legacy)","Warm bass (legacy)"}[index],nullptr);

 tree.setProperty("presetNotes","Preset neutro/legacy. Apri Standard o Personali per i preset con modelli della tua libreria.",nullptr);

 tree.setProperty("presetCategory","Utility",nullptr);tree.setProperty("presetOrigin","Legacy",nullptr);tree.removeProperty("presetId",nullptr);

 tree.setProperty("irPath","",nullptr);tree.removeProperty("irRelative",nullptr);

 set("master_preset",(float)index);return tree;

}

void PrimoPreNamAudioProcessor::resetPreset(){applyFactoryPreset(0);}

juce::AudioProcessorEditor* PrimoPreNamAudioProcessor::createEditor(){return new PrimoPreNamAudioProcessorEditor(*this);}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new PrimoPreNamAudioProcessor();}

juce::AudioProcessorValueTreeState::ParameterLayout PrimoPreNamAudioProcessor::createParameterLayout() {

    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    // Input Gain

    params.push_back(std::make_unique<juce::AudioParameterFloat>(

        "input_gain",

        "Input Gain",

        juce::NormalisableRange<float>(-24.0f, 24.0f, 0.1f),

        0.0f));

    // Phase Flip

    params.push_back(std::make_unique<juce::AudioParameterBool>(

        "phase_flip",

        "Phase Flip",

        false));

    // Auto Gain

    params.push_back(std::make_unique<juce::AudioParameterBool>(

        "auto_gain",

        "Auto Gain",

        false));

    // Dynamic Carver EQ

    params.push_back(std::make_unique<juce::AudioParameterFloat>(

        "carver_dynamic",

        "Carver Dynamic",

        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f),

        0.0f));

    // Carver Mode

    params.push_back(std::make_unique<juce::AudioParameterBool>(

        "carver_mode",

        "Carver Mode",

        false));

    // Carver Boxiness

    params.push_back(std::make_unique<juce::AudioParameterFloat>(

        "carver_boxiness",

        "Carver Boxiness",

        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f),

        50.0f,juce::AudioParameterFloatAttributes()

          .withStringFromValueFunction([](float v,int){return juce::String(150+6.5f*v,0)+" Hz";})

          .withValueFromStringFunction([](const juce::String& s){return juce::jlimit(0.0f,100.0f,(s.getFloatValue()-150)/6.5f);})));

    // Carver Recovery

    params.push_back(std::make_unique<juce::AudioParameterFloat>(

        "carver_recovery", "Carver Recovery",

        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 50.0f,juce::AudioParameterFloatAttributes()

          .withStringFromValueFunction([](float v,int){return juce::String(20+9.8f*v,0)+" ms";})

          .withValueFromStringFunction([](const juce::String& s){return juce::jlimit(0.0f,100.0f,(s.getFloatValue()-20)/9.8f);})));

    // Index 0 was "Native" (unfiltered). It is kept for index stability but
    // now means Auto oversampling (see DriveStage::effectiveMode); the
    // unfiltered path is no longer reachable.
    params.push_back(std::make_unique<juce::AudioParameterChoice>("drive_quality","Drive quality",juce::StringArray{"Auto FIR","2x FIR","4x FIR"},0));

    // Console Drive

    params.push_back(std::make_unique<juce::AudioParameterFloat>(

        "drive_amount", "Drive Amount",

        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 0.0f));

    // Drive Type

    params.push_back(std::make_unique<juce::AudioParameterBool>(

        "drive_type", "Drive Type", false));

    // Output Gain

    params.push_back(std::make_unique<juce::AudioParameterFloat>(

        "output_gain", "Output Gain",

        juce::NormalisableRange<float>(-24.0f, 24.0f, 0.1f), 0.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>("send_gain","Hardware Send Level",-24.0f,24.0f,0.0f));

    // Hardware Insert

    params.push_back(std::make_unique<juce::AudioParameterBool>(

        "hw_insert", "Hardware Insert", false));

    // Hardware Routing

    params.push_back(std::make_unique<juce::AudioParameterChoice>(

        "hw_routing", "Hardware Routing",

        juce::StringArray{ "Off", "Mono", "Stereo" }, 0));

    // Ping Detection

    params.push_back(std::make_unique<juce::AudioParameterBool>(

        juce::ParameterID{"ping_trigger",0}, "Ping Detection", false,

        juce::AudioParameterBoolAttributes().withAutomatable(false)));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(

        juce::ParameterID{"ping_probe",0}, "Ping Probe",

        juce::StringArray{"Log chirp", "Golay pair"}, 0,

        juce::AudioParameterChoiceAttributes().withAutomatable(false)));

    // Master Preset

    params.push_back(std::make_unique<juce::AudioParameterChoice>(

        // Non-automatable: timerCallback factory-resets on change, so host
        // automation must not trigger a full reset (HW insert included).
        juce::ParameterID{"master_preset",0}, "Master Preset", juce::StringArray{ "Default", "Clean voice", "Warm bass" }, 0, juce::AudioParameterChoiceAttributes().withAutomatable(false)));

    // Filtri

    params.push_back(std::make_unique<juce::AudioParameterFloat>("hpfFreq", "HPF Frequency", juce::NormalisableRange<float>(10.0f, 500.0f, 1.0f, 0.3f), 20.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>("lpfFreq", "LPF Frequency", juce::NormalisableRange<float>(1000.0f, 22000.0f, 10.0f, 0.4f), 20000.0f));

    // EQ Parametrico

    params.push_back(std::make_unique<juce::AudioParameterFloat>("lowFreq",  "Low Freq",  juce::NormalisableRange<float>(40.0f, 500.0f, 1.0f), 100.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>("lowGain",  "Low Gain",  juce::NormalisableRange<float>(-24.0f, 24.0f, 0.1f), 0.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>("midFreq",  "Mid Freq",  juce::NormalisableRange<float>(200.0f, 5000.0f, 1.0f), 1000.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>("midGain",  "Mid Gain",  juce::NormalisableRange<float>(-24.0f, 24.0f, 0.1f), 0.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>("midQ",     "Mid Q",     juce::NormalisableRange<float>(0.1f, 10.0f, 0.1f), 1.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>("highFreq", "High Freq", juce::NormalisableRange<float>(2000.0f, 16000.0f, 1.0f), 8000.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>("highGain", "High Gain", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.1f), 0.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>("hw_latency","Hardware roundtrip samples",0.0f,96000.0f,0.0f));

    params.push_back(std::make_unique<juce::AudioParameterBool>("hw_auto_latency","Hardware auto latency",true));

    for (auto id : { "trim", "match" })

        params.push_back(std::make_unique<juce::AudioParameterFloat>(id,id,-24.0f,24.0f,0.0f));

    for (auto id : { "mix", "warm" })

        params.push_back(std::make_unique<juce::AudioParameterFloat>(id,id,0.0f,100.0f, juce::String(id) == "mix" ? 100.0f : 0.0f));

    params.push_back(std::make_unique<juce::AudioParameterBool>("ir_enabled","IR enabled",false));

    params.push_back(std::make_unique<juce::AudioParameterFloat>("ir_mix","IR mix",0.0f,100.0f,100.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>("ir_gain","IR output gain",-24.0f,12.0f,0.0f));

    params.push_back(std::make_unique<juce::AudioParameterBool>("dyn_enabled","Compressor enabled",false));

    params.push_back(std::make_unique<juce::AudioParameterFloat>("dyn_threshold","Compressor threshold",juce::NormalisableRange<float>(-60,0,0.1f),-18));

    params.push_back(std::make_unique<juce::AudioParameterFloat>("dyn_ratio","Compressor ratio",juce::NormalisableRange<float>(1,20,0.1f,0.5f),3));

    params.push_back(std::make_unique<juce::AudioParameterFloat>("dyn_attack","Compressor attack ms",juce::NormalisableRange<float>(0.1f,100,0.1f,0.4f),10));

    params.push_back(std::make_unique<juce::AudioParameterFloat>("dyn_release","Compressor release ms",juce::NormalisableRange<float>(10,2000,1,0.4f),100));

    params.push_back(std::make_unique<juce::AudioParameterFloat>("dyn_knee","Compressor knee dB",juce::NormalisableRange<float>(0,12,0.1f),6));

    params.push_back(std::make_unique<juce::AudioParameterFloat>("dyn_makeup","Compressor makeup dB",juce::NormalisableRange<float>(-12,24,0.1f),0));

    params.push_back(std::make_unique<juce::AudioParameterFloat>("dyn_mix","Compressor parallel mix",0.0f,100.0f,100.0f));

    params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"filter_bypass",2},"Filters bypass",false));

    params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"eq_bypass",2},"EQ bypass",false));

    params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"console_bypass",2},"Drive bypass",false));

    params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"tape_bypass",2},"IR / Tape bypass",false));

    params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"dyn_sc_ext",2},"External compressor sidechain",false));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"dyn_sc_hpf",2},"Sidechain HPF Hz",juce::NormalisableRange<float>(0,500,1,0.5f),0.0f));

    params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"reference_ab",3},"Dry reference",false));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"reference_gain",3},"Dry reference level dB",juce::NormalisableRange<float>(-24,12,0.1f),0.0f));

    params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"gate_enabled",4},"Gate enabled",false));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"gate_threshold",4},"Gate threshold dB",-80.f,0.f,-50.f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"gate_hold",4},"Gate hold ms",0.f,500.f,50.f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"gate_release",4},"Gate release ms",10.f,1000.f,120.f));

    params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"limiter_enabled",4},"Output limiter enabled",false));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"limiter_ceiling",4},"Limiter ceiling dBFS",-12.f,0.f,-1.f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"limiter_release",4},"Limiter release ms",10.f,1000.f,100.f));

    params.push_back(std::make_unique<juce::AudioParameterInt>(juce::ParameterID{"section_order",4},"Section order",0,719,0));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"route_crossfade_ms",4},"Route crossfade ms",

        juce::NormalisableRange<float>(10.f,50.f,1.f),20.f,

        juce::AudioParameterFloatAttributes().withLabel("ms").withAutomatable(false)));

    params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"output_mono",5},"Output mono sum",false));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"hw_return_gain",6},"Hardware return gain dB",-60.0f,12.0f,0.0f));

    juce::StringArray hardwarePositions{"Before Output"};

    for (const auto* prefix : {"Before ", "After ", "Replace "})

     for (const auto* section : {"PRE", "Filters", "EQ", "Dynamics", "Drive / Amp", "IR / Tape"})

      hardwarePositions.add(juce::String(prefix)+section);

    params.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"hw_position",7},"Hardware insert position",hardwarePositions,0));

    params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"drive_legacy",8},"Legacy saturation law",false,

      juce::AudioParameterBoolAttributes().withAutomatable(false)));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(

        juce::ParameterID{"tuner_a4", 9}, "Tuner A4",

        juce::NormalisableRange<float>(430.0f, 450.0f, 0.1f), 440.0f,

        juce::AudioParameterFloatAttributes().withLabel("Hz")));

    params.push_back(std::make_unique<juce::AudioParameterBool>(

        juce::ParameterID{"pre_bypass", 9}, "PRE bypass", false));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(

        juce::ParameterID{"limiter_quality",9}, "Limiter mode (next activation)",

        juce::StringArray{"Sample peak", "True peak 4x", "True peak 8x"}, 1,

        juce::AudioParameterChoiceAttributes().withAutomatable(false)));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(

        juce::ParameterID{"limiter_lookahead",9}, "TP lookahead (next activation)",

        juce::NormalisableRange<float>(1.f,10.f,0.1f),5.f,

        juce::AudioParameterFloatAttributes().withLabel("ms").withAutomatable(false)));

    params.push_back(std::make_unique<juce::AudioParameterBool>(

        juce::ParameterID{"carver_advanced",10}, "Carver parametric mode", false));

    const auto addCarverControl=[&](const char* id,const char* name,float lo,float hi,float step,float initial,const char* unit){

        params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id,10},name,

            juce::NormalisableRange<float>(lo,hi,step),initial,juce::AudioParameterFloatAttributes().withLabel(unit)));

    };

    addCarverControl("carver_threshold_db","Carver threshold",-60.f,0.f,0.1f,-24.f,"dBFS");

    addCarverControl("carver_attack_ms","Carver attack",1.f,50.f,0.1f,5.f,"ms");

    addCarverControl("carver_release_ms","Carver release",10.f,500.f,1.f,150.f,"ms");

    addCarverControl("carver_q","Carver Q",0.3f,3.f,0.01f,0.8f,"");

    params.push_back(std::make_unique<juce::AudioParameterBool>("drive_fixed_latency","Drive fixed latency (next audio start)",false,juce::AudioParameterBoolAttributes().withAutomatable(false)));

    constexpr const char* namSlots[]{"Input","Colour","Drive","Tape"};

    for(size_t slot=0;slot<namMsModeIds.size();++slot){

     const auto name=juce::String("NAM ")+namSlots[slot];

     params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{namMsModeIds[slot],11},

         name+" Mid/Side",false,juce::AudioParameterBoolAttributes().withAutomatable(false)));

     params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{namMsBalanceIds[slot],11},

         name+" M/S balance",juce::NormalisableRange<float>(-1.f,1.f,0.01f),0.f,

         juce::AudioParameterFloatAttributes().withAutomatable(false)));

    }

    return { params.begin(), params.end() };

}

bool PrimoPreNamAudioProcessor::hardwareBusesReady() const {

 return getBus(true,1) && getBus(false,1) && getBus(true,1)->isEnabled() && getBus(false,1)->isEnabled();

}

bool PrimoPreNamAudioProcessor::hardwareAllowed(){

 const bool requested=value("hw_insert")>0.5f;

 const int mode=juce::roundToInt(value("hw_routing"));

 const int returns=hardwareBusesReady()?getBus(true,1)->getNumberOfChannels():0;

 if(calibrationRate>0 && (rate!=calibrationRate || mode!=calibrationMode || returns!=calibrationReturnChannels))

  hardwareNeedsConfirmation=true;

 return requested && !hardwareNeedsConfirmation && mode>0 && returns>0;

}

void PrimoPreNamAudioProcessor::syncLatency(){

 const juce::ScopedLock audio(getCallbackLock());

 const bool active=hardwareAllowed()&&!pingInProgress;

 effectiveHardwareMode=juce::roundToInt(value("hw_routing"));

 const int position=juce::roundToInt(value("hw_position"));

 effectiveHardware=active;

 effectiveHardwarePosition=pingInProgress?pingPositionSetting:position;

 effectiveHardwareLatency=active?juce::roundToInt(value("hw_latency")):0;

 if(effectiveHardwareLatency>0 && calibrationRate==0){

  calibrationRate=rate;calibrationMode=juce::roundToInt(value("hw_routing"));

  calibrationReturnChannels=getBus(true,1)->getNumberOfChannels();

 }

 const int replaced=active && position>=13 ? position-13 : -1;

 int intrinsic=replaced==4 ? 0 : driveStage.getLatencySamples();

 if(replaced!=5 && ir)intrinsic+=ir->latency();

 constexpr int modelSections[]={0,2,4,5};

 for(size_t i=0;i<models.size();++i)

  if(const auto* model=activeModel(i);model && replaced!=modelSections[i])intrinsic+=model->getLatencySamples();

 internalLatency=intrinsic;

 int desired=intrinsic+effectiveHardwareLatency+truePeakLimiter.getLatency();

 if(getLatencySamples()!=desired)setLatencySamples(desired);

}

void PrimoPreNamAudioProcessor::triggerPingDetection()

{

 const juce::ScopedLock control(controlLock);

 if(hostRouting.isReaperHost() && !hostRouting.transportStopped())

 {

  const juce::ScopedLock lock(stateLock);

  status="Stop playback or recording before running Ping Detect.";

  return;

 }

 const juce::ScopedLock audio(getCallbackLock());

 if (pingInProgress)

  return;

 if (!prepared || !getBus(true,1) || !getBus(false,1) || !getBus(true,1)->isEnabled() || !getBus(false,1)->isEnabled()

     || value("hw_routing")<0.5f)

 {

  const juce::ScopedLock lock(stateLock);

  status="Configure the hardware sends and returns before running Ping Detect.";

  return;

 }

 const bool guardedReaper=hostRouting.isReaperHost() && getBus(true,1)->getNumberOfChannels()==4;

 pingDeviceBuffer=guardedReaper ? hostRouting.deviceBufferSamples() : 0;

 if (guardedReaper && pingDeviceBuffer<=0)

 {

  const juce::ScopedLock lock(stateLock);

  status="Ping Detect could not read the host audio buffer size.";

  return;

 }

 pingMode=juce::roundToInt(value("hw_routing"));

 pingPositionSetting=juce::roundToInt(value("hw_position"));

 pingReturnChannels=getBus(true,1)->getNumberOfChannels();

 const int channels=pingMode==1?1:2;

 pingProbeKind=juce::roundToInt(value("ping_probe"))==1?1:0;

 // Build the probe on the control thread for the current host rate.

 if(pingProbeKind==1){

  generateGolayPair(pingGolayA,pingGolayB);

  pingGolayPowerA=pingGolayPowerB=0;

  for(int i=0;i<golaySize;++i){

   pingGolayPowerA+=(double)pingGolayA[(size_t)i]*pingGolayA[(size_t)i];

   pingGolayPowerB+=(double)pingGolayB[(size_t)i]*pingGolayB[(size_t)i];

  }

  pingGolayLags={-1,-1,-1,-1};

  pingGolayScores={};

  pingGolayIndex=0;

  pingDeadline=juce::Time::getMillisecondCounterHiRes()

      +1000.0*2*channels*(pingWindowSeconds+(8192+golaySize)/rate)+1000.0;

 }else{

  const double startHz=rate*0.035;

  const double endHz=std::min(rate*0.28,12000.0);

  const double sweep=std::log(endHz/startHz);

  const double duration=(pingProbeSize-1)/rate;

  pingCodePower=0;

  for(int i=0;i<pingProbeSize;++i){

   const double fraction=(double)i/(pingProbeSize-1);

   const double phase=juce::MathConstants<double>::twoPi*startHz*duration*std::expm1(sweep*fraction)/sweep;

   const double window=0.5-0.5*std::cos(juce::MathConstants<double>::twoPi*fraction);

   const float sample=(float)(0.125*window*std::sin(phase));

   pingCode[(size_t)i]=sample;

   pingCodePower+=(double)sample*sample;

  }

  pingDeadline=juce::Time::getMillisecondCounterHiRes()+1000.0*channels*(pingWindowSeconds+(8192+pingProbeSize)/rate)+500.0;

 }

 pingResult=-1;

 pingInProgress=true;

 // Measure against the same host latency baseline on every run.

 syncLatency();

 pingRequested=true;

 const juce::ScopedLock lock(stateLock);

 status="Measuring hardware round trip...";

}

void PrimoPreNamAudioProcessor::confirmHardwareCalibration(){

 const juce::ScopedLock control(controlLock);

 const juce::ScopedLock audio(getCallbackLock());

 if(!prepared || !hardwareBusesReady() || value("hw_routing")<0.5f || pingInProgress)return;

 hardwareNeedsConfirmation=false;calibrationRate=0;

 syncLatency();

 const juce::ScopedLock lock(stateLock);

 status="Stored hardware delay confirmed for this configuration.";

}

juce::Result PrimoPreNamAudioProcessor::setManualHardwareDelay(double delay,bool milliseconds){

 const juce::ScopedLock control(controlLock);

 if(hostRouting.isReaperHost() && !hostRouting.transportStopped())

  return juce::Result::fail("Stop playback or recording before applying a manual delay.");

 const juce::ScopedLock audio(getCallbackLock());

 if(!prepared || !hardwareBusesReady() || value("hw_routing")<0.5f || pingInProgress)

  return juce::Result::fail("Configure hardware sends and returns and finish the ping before applying a manual delay.");

 const double samples=milliseconds?delay*rate/1000.0:delay;

 if(!std::isfinite(samples) || samples<0.0 || samples>96000.0)

  return juce::Result::fail("Enter a delay from 0 to 96000 samples.");

 const int rounded=juce::roundToInt(samples);

 auto* parameter=apvts.getParameter("hw_latency");

 parameter->beginChangeGesture();

 parameter->setValueNotifyingHost(parameter->convertTo0to1((float)rounded));

 parameter->endChangeGesture();

 hardwareNeedsConfirmation=false;

 calibrationRate=0;

 syncLatency();

 const juce::ScopedLock lock(stateLock);

 status="Manual hardware delay: "+juce::String(rounded)+" samples ("+juce::String(1000.0*rounded/rate,3)+" ms).";

 if(value("hw_insert")<=0.5f)status+=" Enable HW INSERT to use it.";

 return juce::Result::ok();

}

void PrimoPreNamAudioProcessor::cancelPingDetection(){

 const juce::ScopedLock control(controlLock);

 const juce::ScopedLock audio(getCallbackLock());

 if(pingInProgress){pingRequested=false;pingActive=false;pingResult=-4;}

}

void PrimoPreNamAudioProcessor::timerCallback()

{

 const juce::ScopedTryLock operation(controlLock);

 if (!operation.isLocked()) return;

 trial.refresh();

 updateDriveQuality();

 const int selected=juce::roundToInt(value("master_preset"));

 if (selected!=lastFactory) applyFactoryPreset(selected);

 const juce::ScopedLock audio(getCallbackLock());

 int result=pingResult.exchange(-1);

 if (result==-1 && pingInProgress && juce::Time::getMillisecondCounterHiRes()>pingDeadline)

 {

  pingRequested=false;

  pingActive=false;

  result=pingResult.exchange(-1);

  if (result==-1) result=-2;

 }

 if(result>=0 && (!prepared || !hardwareBusesReady() || pingMode!=juce::roundToInt(value("hw_routing"))

     || pingPositionSetting!=juce::roundToInt(value("hw_position"))

     || pingReturnChannels!=getBus(true,1)->getNumberOfChannels()))result=-6;

 if (result!=-1)

 {

  if (result>=0)

  {

   jassert(prepared && hardwareBusesReady());

   hardwareNeedsConfirmation=false;calibrationRate=0;

   // The guarded return carries the measured end-to-end delay already.

   // Do not add an assumed number of driver blocks: that overcompensates

   // at other device buffer sizes and disagrees with REAPER's ReaInsert.

   const int compensation=juce::jlimit(0,96000,result);

   auto* parameter=apvts.getParameter("hw_latency");

   if(value("hw_auto_latency")>0.5f)parameter->setValueNotifyingHost(parameter->convertTo0to1((float)compensation));

   auto* enabled=apvts.getParameter("hw_insert");

   enabled->setValueNotifyingHost(1);

   const juce::ScopedLock lock(stateLock);

   status=value("hw_auto_latency")>0.5f?("Ping Detect applied "+juce::String(compensation)+" samples."):("Ping Detect measured "+juce::String(compensation)+" samples (automatic latency off, not applied).");

  }

  else

  {

   const juce::ScopedLock lock(stateLock);

   status=result==-7 ? "Ping Detect found a return beyond the 96000-sample compensation limit." : result==-6 ? "Hardware routing changed during Ping Detect." : result==-5 ? "Stop playback or recording before running Ping Detect." : result==-4 ? "Ping Detect cancelled." : result==-3 ? "Send/return channels have different delays. Check the stereo routing."

                     : "Ping Detect found no return. Check the hardware routing.";

  }

  pingInProgress=false;

 }

 syncLatency();

}

void PrimoPreNamAudioProcessor::processGolayPing(juce::AudioBuffer<float>& send,juce::AudioBuffer<float>& main,

    const juce::AudioBuffer<float>& returned,int offset,int count,int returnOffset,bool mono)

{

 constexpr int settle=8192;

 const int timeout=juce::roundToInt(rate*pingWindowSeconds);

 const int probes=mono?2:4;

 auto pairResult=[&](int first,int second){

  if(pingGolayLags[(size_t)first]<0 || pingGolayLags[(size_t)second]<0)return -1;

  if(std::abs(pingGolayLags[(size_t)first]-pingGolayLags[(size_t)second])>4)return -3;

  return (pingGolayLags[(size_t)first]+pingGolayLags[(size_t)second]+1)/2;

 };

 for(int i=offset;i<offset+count;++i){

  if(!pingActive){

   send.setSample(0,i,0);send.setSample(1,i,0);

   for(int c=0;c<main.getNumChannels();++c)main.setSample(c,i,0);

   continue;

  }

  const int probe=juce::jlimit(0,probes-1,pingGolayIndex);

  const int channel=mono?0:probe/2;

  const bool second=(probe%2)==1;

  const auto& code=second?pingGolayB:pingGolayA;

  const double codePower=second?pingGolayPowerB:pingGolayPowerA;

  const int position=pingPosition-settle;

  const float sample=position>=0 && position<golaySize?code[(size_t)position]:0.f;

  // Capture the return before writing the send: auxiliary in/out share channels.

  const float receivedLeft=finiteAudio(returned.getSample(returnOffset,i));

  const float receivedRight=finiteAudio(returned.getSample(returnOffset+1,i));

  send.setSample(0,i,channel==0?sample:0.f);

  send.setSample(1,i,!mono && channel==1?sample:0.f);

  for(int c=0;c<main.getNumChannels();++c)main.setSample(c,i,0);

  pingMuteEnd=i+1;

  ++pingPosition;

  if(position<0)continue;

  const float received=channel==0?receivedLeft:receivedRight;

  pingHistory[(size_t)(position%golaySize)]=finiteAudio(received);

  if(position<golaySize-1)continue;

  const int lag=position-(golaySize-1);

  const int first=lag%golaySize;

  double dot=0,power=0;

  for(int k=0;k<golaySize;++k){

   const float x=pingHistory[(size_t)(first+k<golaySize?first+k:first+k-golaySize)];

   dot+=x*code[(size_t)k];

   power+=(double)x*x;

  }

  const double score=power>1.0e-10 && codePower>0?std::abs(dot)/std::sqrt(power*codePower):0;

  if(score>0.70 && lag<=timeout){

   if(pingSearchEnd<0)pingSearchEnd=juce::jmin(timeout,lag+16);

   if(score>pingBestScore){pingBestScore=score;pingBestLag=lag;}

  }

  const bool complete=(pingSearchEnd>=0 && lag>=pingSearchEnd)

      || position>=timeout+golaySize-1;

  if(!complete)continue;

  pingGolayLags[(size_t)probe]=pingBestScore>0.70?pingBestLag:-1;

  pingGolayScores[(size_t)probe]=pingBestScore;

  pingGolayIndex=probe+1;

  pingPosition=0;

  pingBestScore=0;pingBestLag=pingSearchEnd=-1;

  if(pingGolayIndex<probes)continue;

  const int left=mono?pairResult(0,1):pairResult(0,1);

  const int right=mono?left:pairResult(2,3);

  pingActive=false;

  if(left==-3 || right==-3 || (!mono && left>=0 && right>=0 && std::abs(left-right)>4))pingResult=-3;

  else if(left<0 || right<0)pingResult=-2;

  else if(left>maxHardwareDelaySamples || right>maxHardwareDelaySamples)pingResult=-7;

  else pingResult=(left+right+1)/2;

 }

}

void PrimoPreNamAudioProcessor::processHardware(juce::AudioBuffer<float>& full,juce::AudioBuffer<float>& main,int offset,int count,bool insert,int mode)

{

 const bool request=pingRequested.exchange(false);

 if((pingActive || request) && (!hardwareBusesReady() || pingMode!=juce::roundToInt(value("hw_routing"))

     || pingPositionSetting!=juce::roundToInt(value("hw_position")) || pingProbeKind!=juce::roundToInt(value("ping_probe"))

     || pingReturnChannels!=getBus(true,1)->getNumberOfChannels())){

  pingActive=false;pingResult=-6;

 }

 if (!getBus(true,1) || !getBus(false,1) || !getBus(true,1)->isEnabled() || !getBus(false,1)->isEnabled())

 {

  sendGain.skip(count);

  returnGain.skip(count);

  if (request || pingActive) { pingActive=false; pingResult=-2; }

  return;

 }

 auto send=getBusBuffer(full,false,1);

 auto returned=getBusBuffer(full,true,1);

 const int returnOffset=returned.getNumChannels()>=4 ? 2 : 0;

 const bool mono=(pingInProgress?pingMode:mode)==1;

 if (request && pingResult.load()==-1)

 {

  pingActive=true;

  pingPosition=0;

  pingChannel=0;

  pingLeft=-1;

  pingHistory.fill(0);

  pingBestScore=0;pingBestLag=pingSearchEnd=-1;

  if(pingProbeKind==1){

   pingGolayIndex=0;

   pingGolayLags={-1,-1,-1,-1};

   pingGolayScores={};

  }

 }

 if(pingActive && pingProbeKind==1){

  processGolayPing(send,main,returned,offset,count,returnOffset,mono);

  return;

 }

 constexpr int probeSize=pingProbeSize;

 const int timeout=juce::roundToInt(rate*pingWindowSeconds);

 double sendEnergy=0,returnEnergy=0;int meterSamples=0;

 for (int i=offset;i<offset+count;++i)

 {

  const float left=finiteAudio(returned.getSample(returnOffset,i));

  const float right=finiteAudio(returned.getSample(returnOffset+1,i));

  const float sendLevel=sendGain.getNextValue(),returnLevel=returnGain.getNextValue();

  if (pingActive)

  {

   pingMuteEnd=i+1;

   constexpr int settle=8192;

   const int position=pingPosition-settle;

   const float signal=position>=0 && position<probeSize ? pingCode[(size_t)position] : 0.0f;

   send.setSample(0,i,pingChannel==0 ? signal : 0.0f);

   send.setSample(1,i,pingChannel==1 ? signal : 0.0f);

   for (int channel=0;channel<main.getNumChannels();++channel) main.setSample(channel,i,0);

   ++pingPosition;

   if (position<0) continue;

   const float received=pingChannel==0 ? left : right;

   pingHistory[(size_t)(position%probeSize)]=std::isfinite(received) ? received : 0.0f;

   int detected=-1;

   if (position>=probeSize-1)

   {

    const int lag=position-(probeSize-1);

    const int first=lag%probeSize;

    const auto* history=pingHistory.data();

    double dot=0,power=0;

    for(int k=0;k<probeSize;++k)

    {

     const float x=history[first+k<probeSize?first+k:first+k-probeSize];

     dot+=x*pingCode[(size_t)k];

     power+=x*x;

    }

    const double score=power>1.0e-10?std::abs(dot)/std::sqrt(power*pingCodePower):0;

    if(score>0.82 && lag<=timeout)

    {

     if(pingSearchEnd<0)pingSearchEnd=std::min(timeout,lag+16);

     if(score>pingBestScore){pingBestScore=score;pingBestLag=lag;}

    }

    if(pingSearchEnd>=0 && lag>=pingSearchEnd)detected=pingBestLag;

   }

   if (detected>=0 && detected<=maxHardwareDelaySamples && pingChannel==0 && !mono)

   {

    pingLeft=detected;

    pingChannel=1;

    pingPosition=0;

    pingHistory.fill(0);

    pingBestScore=0;pingBestLag=pingSearchEnd=-1;

   }

   else if (detected>=0 || position>=timeout+probeSize-1)

   {

    pingActive=false;

    if (detected<0) pingResult=-2;

    else if (detected>maxHardwareDelaySamples) pingResult=-7;

    else if (pingLeft>=0 && std::abs(pingLeft-detected)>4) pingResult=-3;

    else pingResult=pingLeft>=0 ? (pingLeft+detected+1)/2 : detected;

   }

   continue;

  }

  const float l=main.getSample(0,i),r=main.getNumChannels()>1 ? main.getSample(1,i) : l;

  const float sentL=insert?finiteAudio(l*sendLevel):0.0f;

  const float rightSend=mono ? l : r;

  const float sentR=insert?finiteAudio(rightSend*sendLevel):0.0f;

  send.setSample(0,i,sentL);

  send.setSample(1,i,sentR);

  if(insert){sendEnergy+=sentL*sentL+sentR*sentR;returnEnergy+=left*left+right*right;++meterSamples;

   for (int channel=0;channel<main.getNumChannels();++channel)

    main.setSample(channel,i,finiteAudio((channel==0 || mono ? left : right)*returnLevel));}

 }

 if(meterSamples>0){

  const double pole=std::exp(-1/(rate*(0.3/std::log(100.0))));

  sendMeterEnergy=pole*sendMeterEnergy+(1-pole)*(sendEnergy/(2.0*meterSamples));

  returnMeterEnergy=pole*returnMeterEnergy+(1-pole)*(returnEnergy/(2.0*meterSamples));

  sendLevelRms=(float)std::sqrt(sendMeterEnergy);

  returnLevelRms=(float)std::sqrt(returnMeterEnergy);

 }

}

void PrimoPreNamAudioProcessor::applyFactoryPreset(int index){

 const juce::ScopedLock operation(controlLock);++presetTicket;auto tree=defaultState(juce::jlimit(0,2,index));stampCurrentHardwareInsert(tree);if(installState(tree))reconfirmPreservedHardwareInsert();

}

void PrimoPreNamAudioProcessor::updateDriveQuality(){

 const juce::ScopedLock audio(getCallbackLock());int requested=juce::roundToInt(value("drive_quality"));

 // DriveStage remaps the retired Native choice to a rate-adapted FIR path;
 // compare effective modes so a legacy 0 does not retrigger syncLatency on
 // every timer tick.
 const int effective=DriveStage::effectiveMode(requested,rate>0?rate:48000.0);

 if(effective!=driveStage.getMode()){driveStage.setMode(requested);syncLatency();}

}

ReaperRouting::Selection PrimoPreNamAudioProcessor::getHardwareSelection() const {

 const juce::ScopedLock operation(controlLock);ReaperRouting::Selection selection;

 selection.sendLeft=(int)apvts.state.getProperty("hwSendL",-1);selection.sendRight=(int)apvts.state.getProperty("hwSendR",-1);

 selection.returnLeft=(int)apvts.state.getProperty("hwReturnL",-1);selection.returnRight=(int)apvts.state.getProperty("hwReturnR",-1);selection.mono=juce::roundToInt(value("hw_routing"))==1;return selection;

}

juce::Result PrimoPreNamAudioProcessor::applyHardwareSelection(const ReaperRouting::Selection& selection){

 const juce::ScopedLock operation(controlLock);

 auto ports=hostRouting.getPorts();if(!ports.available)return juce::Result::fail(ports.detail);

 if(!hostRouting.transportStopped())return juce::Result::fail("Stop playback/recording before applying hardware routing.");

 auto* active=apvts.getParameter("hw_insert");const float previousActive=active->getValue();

 active->setValueNotifyingHost(0);

 BusesLayout previous;

 {const juce::ScopedLock audio(getCallbackLock());previous=getBusesLayout();auto layout=previous;layout.inputBuses.set(1,juce::AudioChannelSet::quadraphonic());layout.outputBuses.set(1,juce::AudioChannelSet::stereo());if(!setBusesLayout(layout)){active->setValueNotifyingHost(previousActive);return juce::Result::fail("Host refused Hardware Send/Return buses. Enable the auxiliary buses in the DAW.");}}

 auto owner=apvts.state.getProperty("hwRouteOwner").toString();auto result=hostRouting.apply(selection,owner);

 if(result.failed()){const juce::ScopedLock audio(getCallbackLock());setBusesLayout(previous);active->setValueNotifyingHost(previousActive);syncLatency();return result;}

 if(result.wasOk()){

  apvts.state.setProperty("hwRouteOwner",owner,nullptr);apvts.state.setProperty("hwSendL",selection.sendLeft,nullptr);apvts.state.setProperty("hwSendR",selection.sendRight,nullptr);

  apvts.state.setProperty("hwReturnL",selection.returnLeft,nullptr);apvts.state.setProperty("hwReturnR",selection.returnRight,nullptr);

  auto* routing=apvts.getParameter("hw_routing");routing->beginChangeGesture();routing->setValueNotifyingHost(routing->convertTo0to1(selection.mono?1.0f:2.0f));routing->endChangeGesture();

  {const juce::ScopedLock audio(getCallbackLock());pingRequested=false;pingInProgress=false;pingActive=false;pingResult=-1;hardwareNeedsConfirmation=false;calibrationRate=0;}

  for(auto id:{"hw_insert","hw_latency"}){auto* parameter=apvts.getParameter(id);parameter->beginChangeGesture();parameter->setValueNotifyingHost(parameter->convertTo0to1(0));parameter->endChangeGesture();}syncLatency();

  const juce::ScopedLock lock(stateLock);status="Hardware routes applied. Check the host Send/Return bus connections, then run Ping Detect.";

 }return result;

}

void PrimoPreNamAudioProcessor::processBlockBypassed(juce::AudioBuffer<float>& full,juce::MidiBuffer& midi){

 if(!trial.active()){full.clear();midi.clear();return;}

 // MIDI passthrough also in bypass: routing tools must keep receiving
 // events whether or not the audio effect is engaged.

 const juce::ScopedTryLock guard(getCallbackLock());if(!guard.isLocked()){full.clear();return;}

 if(pingInProgress){pingRequested=false;pingActive=false;pingResult=-4;}

 dynReduction=0;

 auto main=getBusBuffer(full,false,0);

 const int channels=main.getNumChannels(), latency=getLatencySamples();

 if(prepared&&channels>0){

  for(int i=0;i<main.getNumSamples();++i){

   auto sample=[&](int c){const float x=main.getSample(c,i);return std::isfinite(x)?x:0.0f;};

   const auto aligned=referenceDelay.tick({sample(0),channels==2?sample(1):0.0f},latency);

   for(int c=0;c<channels;++c)main.setSample(c,i,aligned[(size_t)c]);

  }

 }

 updateOutputMeters(main);

 if(getBus(false,1) && getBus(false,1)->isEnabled()){auto send=getBusBuffer(full,false,1);send.clear();}

}

juce::Array<juce::var> PrimoPreNamAudioProcessor::getPresetCatalog(){

 static const auto presets=[] {

  const auto json=juce::JSON::parse(juce::String::fromUTF8(PrimoSkin::catalog_json,PrimoSkin::catalog_jsonSize));

  juce::Array<juce::var> result;

  if(auto* entries=json["presets"].getArray())

   for(const auto& entry:*entries)

    if(entry["origin"].toString()!="Pedali")result.add(entry);

  return result;

 }();

 return presets;

}

juce::File PrimoPreNamAudioProcessor::getNamLibraryRoot() const {

 const juce::ScopedLock lock(stateLock);

 return juce::File(namRoot);

}

void PrimoPreNamAudioProcessor::setNamLibraryRoot(const juce::File& root){

 const juce::ScopedLock operation(controlLock);const juce::ScopedLock lock(stateLock);

 namRoot=root.getFullPathName();apvts.state.setProperty("namRoot",namRoot,nullptr);status="NAM library: "+root.getFullPathName();

}

juce::String PrimoPreNamAudioProcessor::getPresetDisplayName() const {const juce::ScopedLock lock(stateLock);return presetDisplay;}

juce::String PrimoPreNamAudioProcessor::getPresetNotes() const {const juce::ScopedLock lock(stateLock);return presetNotes;}

juce::Result PrimoPreNamAudioProcessor::applyCatalogPreset(int index){

 const juce::ScopedLock operation(controlLock);auto entries=getPresetCatalog();

 if(index<0||index>=entries.size())return juce::Result::fail("Preset index non valido");

 auto e=entries[index];auto tree=defaultState(0);auto root=getNamLibraryRoot();

 tree.setProperty("namRoot",root.getFullPathName(),nullptr);

 for(int slot=0;slot<4;++slot){auto rel=e["models"][slot].toString();auto f=root.getChildFile(rel);

  if(rel.isNotEmpty()&&!relocatedFile(f).existsAsFile()){const juce::ScopedLock lock(stateLock);status="Missing NAM: "+f.getFullPathName()+". Choose the NAM library folder froml menu preset.";return juce::Result::fail(status);}

  tree.setProperty("namRelative"+juce::String(slot),rel,nullptr);tree.setProperty("nam"+juce::String(slot),rel.isEmpty()?juce::String{}:f.getFullPathName(),nullptr);

 }

 const auto irRelative=e["ir"].toString();

 if(irRelative.isNotEmpty()){

  tree.setProperty("irRelative",irRelative,nullptr);

  tree.setProperty("irPath",root.getChildFile(irRelative).getFullPathName(),nullptr);

 }

 if(auto* params=e["params"].getDynamicObject())for(auto& prop:params->getProperties()){

  auto entry=tree.getChildWithProperty("id",prop.name.toString());if(!entry.isValid())return juce::Result::fail("Unknown preset parameter");entry.setProperty("value",prop.value,nullptr);

 }

 for(auto key:{"id","name","category","origin","notes"}){auto field=juce::String("preset")+juce::String(key).substring(0,1).toUpperCase()+juce::String(key).substring(1);tree.setProperty(field,e[key],nullptr);}

 // Catalog entries carry no hardware-insert authority (their hw_insert
 // keys, when present, are 0): preserve this instance's configured insert
 // and ping measurement across the preset change, as for file presets.
 stampCurrentHardwareInsert(tree);

 if(!installState(tree,true))return juce::Result::fail(getStatus());

 reconfirmPreservedHardwareInsert();

 return juce::Result::ok();

}

void PrimoPreNamAudioProcessor::applyCatalogPresetAsync(int index){

 const auto ticket=++presetTicket;

 {const juce::ScopedLock lock(stateLock);status="Loading NAM preset...";}

 loader.addJob([this,index,ticket]{const juce::ScopedLock operation(controlLock);if(ticket==presetTicket.load())applyCatalogPreset(index);});

}

PrimoPreNamAudioProcessor::ModelInfo PrimoPreNamAudioProcessor::getIRInfo() const {const juce::ScopedLock lock(stateLock);auto info=irInfo;info.loading=irLoading.load();return info;}

juce::String PrimoPreNamAudioProcessor::loadIR(const juce::File& file){const juce::ScopedLock operation(controlLock);++irTicket;irLoading=false;return loadIRImpl(file);}

juce::String PrimoPreNamAudioProcessor::loadIRImpl(const juce::File& source){

 auto file=relocatedFile(source);

 try{double sr;{const juce::ScopedLock audio(getCallbackLock());sr=prepared?rate:0;}auto fresh=IRStage::load(file,sr);auto shadow=IRStage::load(file,sr);

  {const juce::ScopedLock audio(getCallbackLock());if((prepared?rate:0)!=sr)throw std::runtime_error("Sample rate changed: retry IR load.");ir.swap(fresh);shadowIR.swap(shadow);parallelSamplesLeft=parallelWarmupSamples=parallelResyncSamples=parallelResyncTarget=0;parallelReady=true;irTail=ir->seconds;apvts.state.setProperty("irPath",file.getFullPathName(),nullptr);apvts.state.removeProperty("irRelative",nullptr);apvts.getParameter("ir_enabled")->setValueNotifyingHost(1);syncLatency();const juce::ScopedLock lock(stateLock);irInfo={file.getFullPathName(),ir->description(),ModelState::ready,false};status="Loaded IR: "+file.getFileName();}return {};

 }catch(const std::exception& e){const juce::ScopedLock lock(stateLock);status="IR load failed: "+juce::String(e.what());irInfo.detail=status+(ir?" (previous IR active)":"");if(!ir){irInfo.state=ModelState::error;irInfo.path=file.getFullPathName();}return status;}

}

void PrimoPreNamAudioProcessor::loadIRAsync(const juce::File& file){

 const auto ticket=++irTicket,epoch=modelEpoch.load();irLoading=true;

 loader.addJob([this,file,ticket,epoch]{const juce::ScopedLock operation(controlLock);if(ticket==irTicket.load()&&epoch==modelEpoch.load())loadIRImpl(file);if(ticket==irTicket.load())irLoading=false;});

}

void PrimoPreNamAudioProcessor::clearIR(){

 const juce::ScopedLock operation(controlLock);++irTicket;irLoading=false;std::unique_ptr<IRStage> old,oldShadow;

 {const juce::ScopedLock audio(getCallbackLock());old.swap(ir);oldShadow.swap(shadowIR);parallelSamplesLeft=parallelWarmupSamples=parallelResyncSamples=parallelResyncTarget=0;parallelReady=true;irTail=0;apvts.state.setProperty("irPath","",nullptr);apvts.state.removeProperty("irRelative",nullptr);apvts.getParameter("ir_enabled")->setValueNotifyingHost(0);syncLatency();const juce::ScopedLock lock(stateLock);irInfo={};status="IR bypassed";}

}

void PrimoPreNamAudioProcessor::loadPresetAsync(const juce::File& file){const auto ticket=++presetTicket;{const juce::ScopedLock lock(stateLock);status="Loading preset...";}loader.addJob([this,file,ticket]{const juce::ScopedLock operation(controlLock);if(ticket!=presetTicket.load())return;auto previous=getStatus();if(!loadPreset(file)&&getStatus()==previous){const juce::ScopedLock lock(stateLock);status="Preset load failed: "+file.getFileName();}});}

juce::File PrimoPreNamAudioProcessor::relocatedFile(const juce::File& source) const {

 if(source.existsAsFile())return source;

 static const auto redirects=juce::JSON::parse(juce::String::fromUTF8(PrimoSkin::redirects_json,PrimoSkin::redirects_jsonSize));

 auto root=getNamLibraryRoot();juce::String relative;

 if(source.isAChildOf(root))relative=source.getRelativePathFrom(root);

 else {juce::File original(redirects["originalRoot"].toString());if(source.isAChildOf(original))relative=source.getRelativePathFrom(original);}

 if(relative.isEmpty())return source;relative=relative.replaceCharacter('\\','/');

 auto target=redirects["paths"][juce::Identifier(relative.toLowerCase())].toString();

 if(target.isEmpty())target=relative;auto candidate=root.getChildFile(target);

 return candidate.isAChildOf(root)&&candidate.existsAsFile()?candidate:source;

}

juce::AudioProcessorParameter* primoOutputGainParameter(juce::AudioProcessor* processor){

 if(auto* primo=dynamic_cast<PrimoPreNamAudioProcessor*>(processor))

  return primo->apvts.getParameter("output_gain");

 return nullptr;

}

void primoSetOutputGainEvents(juce::AudioProcessor* processor,OutputGainEvents events){

 if(auto* primo=dynamic_cast<PrimoPreNamAudioProcessor*>(processor))

  primo->setOutputGainEvents(events);

}

void primoSetCarverAutomation(juce::AudioProcessor* processor,const CarverAutomation* events){

 if(auto* primo=dynamic_cast<PrimoPreNamAudioProcessor*>(processor))

  primo->setCarverAutomation(events);

}

