#include "TrialPeriod.h"
#pragma once
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <string>
#include <string_view>
#include <JuceHeader.h>
#include "DSP/TunerCapture.h"
#include "DSP/Biquad.h"
#include "DSP/IRStage.h"
#include "DSP/DynamicsStage.h"
#include "DSP/LoudnessMeter.h"
#include "DSP/GateLimiter.h"
#include "DSP/TruePeakLimiter.h"
#include "NAM/NamWrapper.h"
#include "DSP/DriveStage.h"
#include "Host/ReaperRouting.h"
#include "Host/OutputGainAutomation.h"
struct InternalRouteControls {
 Biquad hp,lp,low,mid,high,carver;
 std::array<juce::SmoothedValue<float>,9> eqSmooth;
 std::array<juce::SmoothedValue<float>,5> moduleWet;
 bool driveSuspended=false;
 int driveWarmup=0,driveDrySamples=0;
 juce::SmoothedValue<float> driveResumeWet{1.0f};
 GateStage gate;
 DynamicsStage dynamics;
 float energy=0,autoLevel=1,carverEnvelope=0;
 int carverSamplesUntilUpdate=0;
 juce::SmoothedValue<float> inputGain,polarity,drive,trim,match,mix,warm;
 struct NamResume {
  bool suspended=false;
  int warmup=0;
  juce::SmoothedValue<float> wet{1.0f};
 };
 std::array<NamResume,4> namResume;
};
struct InternalRouteState : InternalRouteControls {
 DriveStage driveStage;
 StereoDelay preDryDelay,consoleDryDelay,eqDryDelay,tapeDryDelay,sidechainDelay;
};
class PrimoPreNamAudioProcessor : public juce::AudioProcessor, private juce::Timer, private InternalRouteState {
public:
 PrimoPreNamAudioProcessor(); ~PrimoPreNamAudioProcessor() override;
 static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
 juce::AudioProcessorValueTreeState apvts{*this,nullptr,"Parameters",createParameterLayout()};
 void prepareToPlay(double,int) override; void releaseResources() override;
 void processBlock(juce::AudioBuffer<float>&,juce::MidiBuffer&) override;
 void processBlockBypassed(juce::AudioBuffer<float>&,juce::MidiBuffer&) override;
 bool isBusesLayoutSupported(const BusesLayout&) const override;
 const juce::String getName() const override { return "PrimoCSNam"; }
 // MIDI is passed through untouched (e.g. ReaInsert-style routing to
 // external hardware) while audio is processed normally. This is an audio
 // effect with MIDI passthrough, not a MIDI effect: isMidiEffect() stays
 // false so AU/hosts keep it classified as an audio effect.
 bool acceptsMidi() const override {return true;} bool producesMidi() const override {return true;}
 bool isMidiEffect() const override {return false;} double getTailLengthSeconds() const override;
 bool hasEditor() const override {return true;} juce::AudioProcessorEditor* createEditor() override;
 int getNumPrograms() override {return 1;} int getCurrentProgram() override {return 0;}
 void setCurrentProgram(int) override {} const juce::String getProgramName(int) override {return "Current";}
 void changeProgramName(int,const juce::String&) override {}
 void getStateInformation(juce::MemoryBlock&) override; void setStateInformation(const void*,int) override;
 static constexpr std::array<const char*,4> namMsModeIds{"nam0_ms","nam1_ms","nam2_ms","nam3_ms"};
 static constexpr std::array<const char*,4> namMsBalanceIds{"nam0_ms_balance","nam1_ms_balance","nam2_ms_balance","nam3_ms_balance"};
 static constexpr int golaySize=64;
 static void generateGolayPair(std::array<float,golaySize>&,std::array<float,golaySize>&);
 juce::String loadModel(int,const juce::File&); void clearModel(int);
 enum class ModelState { bypass, ready, missing, incompatible, error };
 struct ModelInfo { juce::String path, detail;ModelState state=ModelState::bypass;bool loading=false;juce::String gear; };

 ModelInfo getModelInfo(int) const;
 // Heuristic used only for a GUI warning (never for DSP decisions): the
 // Amp-slot capture name/metadata suggests it already includes a cabinet,
 // so adding an IR stage would stack a second cabinet.
 static bool modelNameSuggestsCabinet(juce::StringRef pathOrName,juce::StringRef metadata);
 bool isDoubleCabinetRisk() const;
 void loadModelAsync(int,const juce::File&);
 // A preview runs in the selected slot while the saved project keeps its original model.
 uint64_t previewModelAsync(int slot,const juce::File&);
 void finishModelPreview(uint64_t,bool keep);
 bool isModelPreviewActive(uint64_t) const;
 juce::String loadIR(const juce::File&);void loadIRAsync(const juce::File&);void clearIR();ModelInfo getIRInfo() const;
 void loadPresetAsync(const juce::File&);
 juce::String modelName(int) const; juce::String getStatus() const;
 bool savePreset(const juce::File&);bool saveUserPreset(const juce::File&,const juce::String& category); bool loadPreset(const juce::File&);
 void resetPreset();
 void applyFactoryPreset(int);
 static juce::Array<juce::var> getPresetCatalog();
 juce::File getNamLibraryRoot() const;void setNamLibraryRoot(const juce::File&);
 juce::Result applyCatalogPreset(int);void applyCatalogPresetAsync(int);
 juce::String getPresetDisplayName() const;juce::String getPresetNotes() const;
 ReaperRouting::Ports getHardwarePorts() const {return hostRouting.getPorts();}
 ReaperRouting::Selection getHardwareSelection() const;
 juce::Result applyHardwareSelection(const ReaperRouting::Selection&);
 juce::VST3ClientExtensions* getVST3ClientExtensions() override {return &hostRouting;}
 ReaperRouting& getRoutingBridgeForTests(){return hostRouting;}
 void triggerPingDetection();
 void syncLatency();
 LoudnessMeter::Reading getLoudness() const noexcept{return loudness.reading();}
 void resetLoudness() noexcept{loudness.requestReset();}
 // This view is valid only during the wrapper's locked process call.
 void setOutputGainEvents(OutputGainEvents events){outputGainEvents=events;}
 void setCarverAutomation(const CarverAutomation* events){carverAutomation=events;}
 void cancelPingDetection();
 void confirmHardwareCalibration();
 juce::Result setManualHardwareDelay(double delay,bool milliseconds);
 bool needsHardwareConfirmation() const {return hardwareNeedsConfirmation.load();}
 bool isHardwareBusesReady() const {return hardwareBusesReady();}
 bool isPingInProgress() const {return pingInProgress.load();}
 void configureHostBuses(const juce::String& name);
 bool canRemoveBus(bool input) const override {return getBusCount(input)>1;}
 int getInternalLatencySamples() const {return internalLatency.load();}
 void serviceControlUpdates() { timerCallback(); }

 TunerCapture& getTuner(){return tuner;}
 // Chunk-pipeline NAM renderer (see processSlice): 4 slot workers run the
 // NAM stage of each 64-sample chunk while earlier/later chunks are still
 // being processed by the audio thread. Output is bit-identical to the
 // sequential renderer; eligibility is re-checked per block and any
 // transition/preview/hardware-ping state falls back to sequential.
 void setNamPipelineEnabledForTests(bool enabled){namPipelineOption.store(enabled);}
 bool namPipelineWorkersAvailableForTests() const noexcept{return namPipelineWorkersStarted.load();}
 bool lastBlockUsedNamPipelineForTests() const noexcept{return lastBlockUsedNamPipeline.load();}
 int namPipelineCooldownBlocksForTests() const noexcept{return namPipelineCooldownBlocks;}
 using SectionOrder=std::array<int,6>; // 0 pre, 1 filter, 2 EQ, 3 gate/compressor, 4 drive/amp, 5 IR/tape
 static SectionOrder decodeOrder(int);
 static int encodeOrder(SectionOrder);
 SectionOrder getSectionOrder()const{return decodeOrder(juce::roundToInt(value("section_order")));}
 bool setSectionOrder(SectionOrder);
 float getGateReductionDb()const{return gateReduction.load();}
 float getLimiterReductionDb()const{return limiterReduction.load();}
 float getGainReductionDb() const{return dynReduction.load();}
 float getChannelRms(int channel) const{return channelRms[(size_t)channel].load();}
 float getSendLevel() const{return sendLevelRms.load();}
 float getReturnLevel() const{return returnLevelRms.load();}
 float getPeakLevel() const {return peak.load();}
 bool hasClipped() const {return clipped.load();} void clearClip(){clipped=false;peak=0;}
 float getRmsLevel() const {return rms.load();} int getTotalPdcLatency() const {return getLatencySamples();}
private:
 float value(const char* id) const {
  const auto it=paramCache.find(id);
  return it!=paramCache.end()?it->second->load():apvts.getRawParameterValue(id)->load();
 }
 using ModelBank=std::array<std::unique_ptr<NamWrapper>,4>;
 struct ModelPreview {
  std::unique_ptr<NamWrapper> model;
  juce::File file;
  int slot=-1;
  uint64_t token=0;
  bool crossfade=false;
 };
 NamWrapper* activeModel(size_t slot) const {
  return modelPreview.slot==(int)slot && modelPreview.model && (modelPreview.token!=0 || modelPreview.crossfade)
      ?modelPreview.model.get():models[slot].get();
 }
 // ---- Chunk-pipeline NAM rendering --------------------------------------
 // Per-chunk scratch retained between the main-thread substages that bracket
 // each NAM stage (dry captures, Drive amounts, smoothed EQ values...).
 using NamDryBlock=std::array<std::array<float,NamWrapper::quantum>,2>;
 struct NamPipelineChunk {
  std::array<NamDryBlock,4> dry{};
  std::array<float,64> driveAmounts{},driveWarms{},driveWetLevels{},driveMatches{};
  std::array<float,9> eq{};
  int upstreamLatency=0;
  bool namRender[4]={};
  bool msMode[4]={};
  float msBalance[4]={};
  bool driveSuspend=false;
  int driveParallelDelay=0;
 };
 static constexpr int namPipelineMaxStages=20;
 enum class NamStageKind { setup,hardwareBefore,hardwareAfter,hardwareFinal,preGain,nam,blend,filter,eqDsp,dynamics,drivePre,drivePost,irDsp };
 struct NamStageDef {
  NamStageKind kind=NamStageKind::setup;
  int slot=-1;
  int module=-1;
  int worker=-1;      // -1: audio (main) thread, 0..3: NAM slot worker
  int extraDep=-1;    // previous-chunk stage this stage also depends on
  int section=-1;
  int latencySamples=0;
 };
 struct NamPipelineContext {
  juce::AudioBuffer<float>* buffer=nullptr;
  const std::array<NamWrapper*,4>* routeModels=nullptr;
  int channels=0;
  int sliceSamples=0;
 };
 void startNamPipelineWorkers();
 void stopNamPipelineWorkers();
 void namPipelineWorkerLoop(int slot);
 bool namTaskReady(int chunk,int stage,const NamStageDef& def,uint64_t generation) const;
 void runNamPipelineStage(juce::AudioBuffer<float>&,int channels,int offset,int count,int slot,NamWrapper*,NamPipelineChunk&);
 std::vector<NamPipelineChunk> namPipelineChunks;
 std::vector<std::atomic<uint64_t>> namTaskStarted,namTaskDone;
 std::array<std::thread,4> namPipelineWorkers{};
 std::atomic<bool> namPipelineWorkersStarted{false};
 std::atomic<bool> namPipelineShutdown{false};
 std::atomic<bool> namPipelineOption{[]{const char* v=std::getenv("PRIMOCSNAM_DISABLE_NAM_PIPELINE");return !(v&&std::string(v)!="0");}()};
 std::atomic<bool> lastBlockUsedNamPipeline{false};
 std::atomic<uint64_t> namPipelineCompleted{0};
 std::mutex namPipelineMutex;
 std::condition_variable namPipelineCv;
 uint64_t namPipelineGeneration=0;
 // Adaptive pipeline fallback, touched only on the audio thread under the
 // callback lock (reset in prepareToPlay): when the audio thread spends
 // too many sweeps waiting for workers, the pipeline cools down to the
 // sequential renderer for a bounded number of slices.
 int namPipelineCooldownBlocks=0;
 uint64_t namPipelineStallSweeps=0;
 NamPipelineContext namPipelineContext{};
 std::array<NamStageDef,namPipelineMaxStages> namPipelineStages{};
 int namPipelineChunkCount=0,namPipelineStageCount=0;
 ModelPreview modelPreview;
 juce::SmoothedValue<float> previewMix;
 std::atomic<uint64_t> previewSequence{0},requestedPreview{0},activePreviewToken{0};
 juce::String loadModelImpl(int,const juce::File&);juce::String loadIRImpl(const juce::File&);
 bool installState(juce::ValueTree,bool strict=false);
 // Preset loads in this instance must not tear down a hardware insert that
 // is already configured and ping-measured here: stamp the current
 // hw_insert/hw_routing/hw_latency into the incoming tree and, after a
 // successful install, re-confirm them for the unchanged host buses.
 // DAW project restore (setStateInformation) deliberately does not use
 // these helpers and still requires explicit confirmation.
 void stampCurrentHardwareInsert(juce::ValueTree&) const;
 void reconfirmPreservedHardwareInsert();
 juce::ValueTree defaultState(int);
 juce::File relocatedFile(const juce::File&) const;
 TrialPeriod trial;
 ReaperRouting hostRouting;
 mutable juce::CriticalSection controlLock;
 juce::ThreadPool loader{1};
 std::atomic<uint64_t> modelEpoch{0},presetTicket{0};
 std::array<std::atomic<uint64_t>,4> slotEpoch{};
 std::array<std::atomic<bool>,4> loading{};
 std::array<ModelInfo,4> modelInfo;
 std::unique_ptr<IRStage> ir,shadowIR;ModelInfo irInfo;std::atomic<double> irTail{0};std::atomic<bool> irLoading{false};std::atomic<uint64_t> irTicket{0};

 void timerCallback() override;
 void processSlice(juce::AudioBuffer<float>&,int blockOffset,bool fadingOut,std::array<float,3>& reductions);
 void advanceOutputGainEvent();
 bool hardwareBusesReady() const;
 bool hardwareAllowed();
 int crossfadeSamples() const noexcept;
 void updateDriveQuality();void updateOutputMeters(const juce::AudioBuffer<float>&);
 void processGolayPing(juce::AudioBuffer<float>&,juce::AudioBuffer<float>&,const juce::AudioBuffer<float>&,int,int,int,bool);
 LoudnessMeter loudness;

 
 
 
 StereoDelay referenceDelay;
 juce::AudioBuffer<float> reference;
 juce::SmoothedValue<float> referenceMix,referenceGain;std::atomic<int> internalLatency{0};
 void processHardware(juce::AudioBuffer<float>&,juce::AudioBuffer<float>&,int offset,int count,bool insert,int mode);
 std::atomic<bool> pingRequested{false};
 std::atomic<int> pingResult{-1};
 std::atomic<bool> pingInProgress{false};
 int pingDeviceBuffer=0;
 double pingDeadline=0;
 int pingMuteEnd=0, pingMode=0, pingPositionSetting=0, pingReturnChannels=0;
 OutputGainEvents outputGainEvents;
 const CarverAutomation* carverAutomation=nullptr;
 int outputGainEventIndex=0, outputGainEventOffset=0;
 double outputGainEventValue=0;
 std::atomic<bool> hardwareNeedsConfirmation{false};
 int calibrationMode=0, calibrationReturnChannels=0;
 double calibrationRate=0;
 int effectiveHardwareLatency=0, effectiveHardwarePosition=0, effectiveHardwareMode=0;
 int pingReturnLength=1,pingReturnLevel=1;
 bool effectiveHardware=false;
 std::atomic<int> lastFactory{0};
 bool pingActive=false;int pingPosition=0,pingChannel=0,pingLeft=-1;
 static constexpr int pingProbeSize=127;
 std::array<float,pingProbeSize> pingCode{},pingHistory{};
 std::array<float,golaySize> pingGolayA{},pingGolayB{};
 double pingCodePower=0,pingGolayPowerA=0,pingGolayPowerB=0,pingBestScore=0;
 int pingBestLag=-1,pingSearchEnd=-1;
 int pingProbeKind=0,pingGolayIndex=0;
 std::array<int,4> pingGolayLags{-1,-1,-1,-1};
 std::array<float,4> pingGolayScores{};

 std::array<std::unique_ptr<NamWrapper>,4> models,shadowModels;
 std::array<juce::String,4> paths;
 juce::String namRoot;
 juce::String presetDisplay="Default",presetNotes="Preset neutro senza modelli NAM.";
 juce::String status="NAM: bypass until a model is loaded. Hardware I/O requires host auxiliary buses.";
 mutable juce::CriticalSection stateLock;
 double rate=44100; bool prepared=false;
 
 inline static constexpr const char* eqIds[]={"hpfFreq","lpfFreq","lowFreq","lowGain","midFreq","midGain","midQ","highFreq","highGain"};
 
 
 inline static constexpr const char* moduleBypass[]={"filter_bypass","eq_bypass","console_bypass","tape_bypass","pre_bypass"};

 juce::SmoothedValue<float> outputGain,sendGain,returnGain;
 std::atomic<float> peak{0};std::atomic<bool> clipped{false};
 TunerCapture tuner;
 PeakLimiter limiter;TruePeakLimiter truePeakLimiter;std::atomic<float> gateReduction{0},limiterReduction{0};
 InternalRouteState outgoingRoute;
 juce::AudioBuffer<float> outgoingAudio;
 std::array<float,256> detectorGains{};
 int gainWrite=0,gainCount=0;
 DynamicsStage::Settings previousDetectorSettings;
 float previousDetectorHpf=0;
 struct DetectorCheckpoint {DynamicsStage state;int age=-1;};
 std::array<DetectorCheckpoint,2> detectorCheckpoints;
 void alignCompressorAndDrive(int requested,int latency);
 int linearHistorySamples=0;
 float linearHistoryGain=1;
 int outgoingOrder=0,parallelSamplesLeft=0,parallelWarmupSamples=0,parallelResyncSamples=0,parallelResyncTarget=0;
 bool parallelReady=true;
 bool canRenderParallelRoute() const;
 int activeOrder=0,routeFadeLength=1,routeFadeLevel=1;juce::SmoothedValue<float> outputWidth;
 std::atomic<float> dynReduction{0};std::array<double,2> meterEnergy{};std::array<std::atomic<float>,2> channelRms{};std::atomic<float> sendLevelRms{0},returnLevelRms{0};std::unordered_map<std::string_view,std::atomic<float>*> paramCache;double sendMeterEnergy=0,returnMeterEnergy=0;int peakHoldSamples=0;
 std::atomic<float> rms{0}; 
 
 JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PrimoPreNamAudioProcessor)
};

