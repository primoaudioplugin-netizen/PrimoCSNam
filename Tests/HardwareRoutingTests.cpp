#include "PluginProcessor.h"
#include "GUI/PluginEditor.h"
#include "GUI/InsertPanel.h"
#include "GUI/StandaloneIOPanel.h"
#include "GUI/DriveFinish.h"
#include "GUI/EqIRPanel.h"
#include "GUI/LibraryPanel.h"
#include <pluginterfaces/base/funknown.h>
#include <iostream>
#include <map>
namespace {
void require(bool yes,const char* why){if(!yes)throw std::runtime_error(why);}
struct Send {std::map<std::string,double> values;std::string tag;};
struct Track {std::map<std::string,double> values;std::map<std::string,std::string> text;std::vector<Send> hardware,normal;std::array<unsigned char,16> guid{};};
struct Mock {
 std::vector<std::unique_ptr<Track>> tracks;std::vector<Track> backup;Track master;int playing=0,undoCount=0;bool open=true,fail=false;int inputCount=8,outputCount=8;
 Mock(){tracks.push_back(std::make_unique<Track>());tracks[0]->values["I_NCHAN"]=2;tracks[0]->hardware.push_back({{{"I_DSTCHAN",0}},"user-owned"});master.hardware.push_back({{{"I_DSTCHAN",0},{"I_SRCCHAN",0}},"master"});}
} mock;
bool info(const char* key,char* text,int n){if(!mock.open)return false;juce::String(std::strcmp(key,"MODE")==0?"MOCK ASIO":"TEST DEVICE (simulated)").copyToUTF8(text,n);return true;}
int inputs(){return mock.inputCount;}int outputs(){return mock.outputCount;}
const char* inName(int i){static std::string s;s="Interface input "+std::to_string(i+1);return s.c_str();}
const char* outName(int i){static std::string s;s="Interface output "+std::to_string(i+1);return s.c_str();}
void* current(int,char*,int){return &mock;}bool validate(void*,void* track,const char*){for(auto& t:mock.tracks)if(t.get()==track)return true;return false;}
int play(void*){return mock.playing;}int count(void*){return (int)mock.tracks.size();}void* getTrack(void*,int i){return i>=0&&i<count(nullptr)?mock.tracks[(size_t)i].get():nullptr;}
void insert(int i,bool){mock.tracks.insert(mock.tracks.begin()+i,std::make_unique<Track>());}
double get(void* t,const char* key){return static_cast<Track*>(t)->values[key];}bool set(void* t,const char* key,double x){static_cast<Track*>(t)->values[key]=x;return true;}
bool text(void* t,const char* key,char* value,bool writing){auto& s=static_cast<Track*>(t)->text[key];if(writing)s=value;else std::memcpy(value,s.c_str(),s.size()+1);return true;}
std::vector<Send>& list(void* t,int category){auto* track=static_cast<Track*>(t);return category==1?track->hardware:track->normal;}
int sends(void* t,int category){return (int)list(t,category).size();}int createSend(void* from,void* to){auto& v=list(from,to?0:1);v.push_back({});return (int)v.size()-1;}
void* getMaster(void*){return &mock.master;}double getSend(void* t,int category,int i,const char* key){return list(t,category)[(size_t)i].values[key];}
const void* getGuid(void* t){return static_cast<Track*>(t)->guid.data();}
bool setSend(void* t,int category,int i,const char* key,double value){if(mock.fail && std::strcmp(key,"D_VOL")==0)return false;list(t,category)[(size_t)i].values[key]=value;return true;}
bool sendText(void* t,int c,int i,const char*,char* value,bool writing){auto& s=list(t,c)[(size_t)i].tag;if(writing)s=value;else std::memcpy(value,s.c_str(),s.size()+1);return true;}
void begin(void*){mock.backup.clear();for(auto& t:mock.tracks)mock.backup.push_back(*t);}void end(void*,const char*,int){}
int undo(void*){++mock.undoCount;mock.tracks.resize(mock.backup.size());for(size_t i=0;i<mock.backup.size();++i)*mock.tracks[i]=mock.backup[i];return 1;}
void arrange(){}
void* resolve(const char* name){
#define API(key,fn) if(std::strcmp(name,key)==0)return reinterpret_cast<void*>(&fn)
 API("GetAudioDeviceInfo",info);API("GetNumAudioInputs",inputs);API("GetNumAudioOutputs",outputs);API("GetInputChannelName",inName);API("GetOutputChannelName",outName);
 API("GetPlayStateEx",play);API("EnumProjects",current);API("ValidatePtr2",validate);API("CountTracks",count);API("GetTrack",getTrack);API("InsertTrackAtIndex",insert);
 API("GetMediaTrackInfo_Value",get);API("SetMediaTrackInfo_Value",set);API("GetSetMediaTrackInfo_String",text);API("GetTrackNumSends",sends);API("CreateTrackSend",createSend);
 API("SetTrackSendInfo_Value",setSend);API("GetSetTrackSendInfo_String",sendText);API("Undo_BeginBlock2",begin);API("Undo_EndBlock2",end);API("Undo_DoUndo2",undo);API("UpdateArrange",arrange);
 API("GetMasterTrack",getMaster);API("GetTrackSendInfo_Value",getSend);
 API("GetTrackGUID",getGuid);
#undef API
 return nullptr;
}
class MockApplication final : public Steinberg::FUnknown {
public:
 int references=1;
 Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID id,void** object) override {constexpr Steinberg::TUID expected=INLINE_UID(0x79655E36,0x77EE4267,0xA573FEF7,0x4912C27C);if(std::memcmp(id,expected,16)==0){*object=this;++references;return Steinberg::kResultOk;}*object=nullptr;return Steinberg::kNoInterface;}
 Steinberg::uint32 PLUGIN_API addRef() override{return (Steinberg::uint32)++references;}Steinberg::uint32 PLUGIN_API release() override{return (Steinberg::uint32)--references;}
 virtual void* PLUGIN_API getReaperApi(Steinberg::CStringA key){return resolve(key);}
 virtual void* PLUGIN_API getReaperParent(Steinberg::uint32 key){return key==1?static_cast<void*>(mock.tracks[0].get()):key==3?static_cast<void*>(&mock):nullptr;}
 virtual void* PLUGIN_API reaperExtended(Steinberg::uint32,void*,void*,void*){return nullptr;}
};
}
int main(int argc,char** argv){juce::ScopedJuceInitialiser_GUI init;std::cerr<<"DBG entry\n"<<std::flush;try{
 const bool marketing=argc>1&&std::strcmp(argv[1],"--marketing")==0;
 const bool documentation=marketing||(argc>1&&std::strcmp(argv[1],"--documentation")==0);
 MockApplication app;
 require(ReaperRouting::Selection{}.sendLeft==-1 && ReaperRouting::Selection{}.returnLeft==-1,"new insert assumes physical device ports");
 {
  PrimoPreNamAudioProcessor guarded;
  guarded.getVST3ClientExtensions()->setIHostApplication(&app);
  auto layout=guarded.getBusesLayout();
  layout.inputBuses.set(1,juce::AudioChannelSet::stereo());
  layout.outputBuses.set(1,juce::AudioChannelSet::stereo());
  require(!guarded.isBusesLayoutSupported(layout),"REAPER collapsed guarded hardware return to stereo");
  layout.inputBuses.set(1,juce::AudioChannelSet::quadraphonic());
  require(guarded.isBusesLayoutSupported(layout),"REAPER guarded return layout refused");std::cerr<<"DBG guarded-block\n"<<std::flush;
 }
 {std::cerr<<"DBG after-guarded-scope\n"<<std::flush;ReaperRouting bridge;std::cerr<<"DBG bridge-ctor\n"<<std::flush;require(!bridge.getPorts().available,"unknown host shows physical ports");bridge.setIHostApplication(&app);std::cerr<<"DBG bridge-set-host\n"<<std::flush;require(app.references==2,"host interface not retained");auto ports=bridge.getPorts();std::cerr<<"DBG bridge-ports1\n"<<std::flush;require(ports.available&&ports.inputs.size()==8&&ports.outputs[2].contains("Interface output 3"),"real channel name enumeration failed");
  mock.inputCount=1;mock.outputCount=2;auto smallPorts=bridge.getPorts();require(smallPorts.available&&smallPorts.inputs.size()==1&&smallPorts.outputs.size()==2,"small interface channel enumeration failed");
  mock.inputCount=32;mock.outputCount=64;auto large=bridge.getPorts();require(large.inputs.size()==32&&large.outputs.size()==64,"large interface channel enumeration failed");mock.inputCount=8;mock.outputCount=8;
  ReaperRouting::Selection s;s.sendLeft=2;s.sendRight=6;s.returnLeft=4;s.returnRight=7;juce::String owner;
  mock.playing=1;require(bridge.apply(s,owner).failed()&&mock.tracks.size()==1,"live routing mutation allowed");mock.playing=0;
  auto bad=s;bad.sendRight=bad.sendLeft;require(bridge.apply(bad,owner).failed(),"duplicate stereo channel accepted");
  bad=s;bad.sendLeft=0;require(bridge.apply(bad,owner).failed(),"Master monitoring output accepted as insert send");
  require(bridge.apply(s,owner).wasOk(),"routing failed");require(mock.tracks.size()==3&&mock.tracks[0]->hardware.size()==3,"send/return topology incorrect");
  require(mock.tracks[0]->hardware[0].tag=="user-owned","unrelated hardware send changed");require(mock.tracks[0]->hardware[1].values["I_SRCCHAN"]==1026&&mock.tracks[0]->hardware[2].values["I_DSTCHAN"]==1030,"nonadjacent physical channel routing failed");
  require(mock.tracks[0]->values["I_NCHAN"]==6 && mock.tracks[1]->normal[0].values["I_DSTCHAN"]==1028 && mock.tracks[2]->normal[0].values["I_DSTCHAN"]==1029,"send/return host channels are not separated");
  require(mock.tracks[1]->values["I_RECINPUT"]==4&&mock.tracks[2]->values["I_RECINPUT"]==7&&mock.tracks[1]->values["B_MAINSEND"]==0&&mock.tracks[1]->values["I_RECMODE"]==2,"return monitoring setup incorrect");
  require(bridge.apply(s,owner).wasOk()&&mock.tracks.size()==3&&mock.tracks[0]->hardware.size()==3,"reapply duplicated routing");std::cerr<<"DBG bridge-apply-done\n"<<std::flush;s.mono=true;s.sendRight=-1;s.returnRight=-1;require(bridge.apply(s,owner).wasOk(),"mono rejected unavailable right channel");require(mock.tracks[0]->hardware[2].values["B_MUTE"]==1&&mock.tracks[2]->values["I_RECARM"]==0,"mono did not disable right path");
  mock.fail=true;require(bridge.apply(s,owner).failed()&&mock.undoCount==1,"partial failure did not undo project changes");mock.fail=false;mock.open=false;require(!bridge.getPorts().available,"closed interface still exposed");mock.open=true;
  mock.tracks[0]->guid[0]=1;require(bridge.apply(s,owner).failed(),"copied track adopted another track's return monitors");mock.tracks[0]->guid[0]=0;
 }
 require(app.references==1,"host interface leaked");std::cerr<<"DBG bridge-done\n"<<std::flush;
 PrimoPreNamAudioProcessor processor;processor.prepareToPlay(48000,64);processor.getRoutingBridgeForTests().setIHostApplication(&app);auto selection=processor.getHardwareSelection();selection.mono=false;selection.sendLeft=2;selection.sendRight=6;selection.returnLeft=4;selection.returnRight=7;
 // Separate parent ownership protects against silently reusing another insert's routes.
 mock.tracks[0]->text.erase("P_EXT:PrimoPreNamOwner");for(auto& t:mock.tracks){t->hardware.clear();t->normal.clear();t->text.erase("P_EXT:PrimoPreNam");}
 auto previousLayout=processor.getBusesLayout();previousLayout.inputBuses.set(1,juce::AudioChannelSet::disabled());previousLayout.outputBuses.set(1,juce::AudioChannelSet::disabled());require(processor.setBusesLayout(previousLayout),"disabled hardware layout refused");auto* enable=processor.apvts.getParameter("hw_insert");enable->setValueNotifyingHost(1);auto conflict=selection;conflict.sendLeft=0;require(processor.applyHardwareSelection(conflict).failed()&&processor.getBus(true,1)->getNumberOfChannels()==0,"failed apply changed previous bus layout");require(enable->getValue()==1,"failed routing did not restore previous insert enable");
 require(processor.applyHardwareSelection(selection).wasOk(),"processor did not apply channels");std::cerr<<"DBG selection-done\n"<<std::flush;require(processor.apvts.getRawParameterValue("hw_insert")->load()==0&&processor.apvts.getRawParameterValue("hw_latency")->load()==0,"route change did not disable insert/invalidate ping");
 juce::MemoryBlock state;processor.getStateInformation(state);PrimoPreNamAudioProcessor restored;restored.setStateInformation(state.getData(),(int)state.getSize());require(restored.getHardwareSelection().sendRight==6&&restored.getHardwareSelection().returnLeft==4,"channel choices not persisted");
 juce::AudioBuffer<float> signal(6,64);signal.clear();for(int i=0;i<64;++i){signal.setSample(4,i,0.1f);signal.setSample(5,i,0.2f);}juce::MidiBuffer midi;
 auto* active=processor.apvts.getParameter("hw_insert");active->setValueNotifyingHost(1);processor.processBlock(signal,midi);require(std::abs(signal.getSample(0,63)-0.1f)<1e-6f && std::abs(signal.getSample(1,63)-0.2f)<1e-6f,"guarded return did not read host channels 5/6");
 signal.setSample(2,0,0.4f);signal.setSample(3,0,0.4f);processor.processBlockBypassed(signal,midi);require(signal.getMagnitude(2,0,64)==0&&signal.getMagnitude(3,0,64)==0,"bypass did not silence hardware sends");
 std::cerr<<"DBG before editor\n"<<std::flush;std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());std::cerr<<"DBG after editor\n"<<std::flush;auto* view=dynamic_cast<PrimoPreNamAudioProcessorEditor*>(editor.get());require(view&&view->has3DAssets(),"3D assets missing from binary");
 for(auto size:{juce::Point<int>(1064,532),juce::Point<int>(1440,719),juce::Point<int>(1774,886)}){view->setSize(size.x,size.y);auto f=view->outputFaderBounds();require(std::abs(f.getCentreX()-juce::roundToInt(1548.0*size.x/1774.0))<=1,"Output fader misaligned");require(f.getHeight()>=0.60f*size.y,"Output fader travel too short");bool modeFound=false;for(auto* child:view->getChildren())if(child->getComponentID()=="output_mono"){modeFound=true;require(!f.intersects(child->getBounds()),"Output mode overlaps fader travel");require(view->getLocalBounds().contains(child->getBounds()),"Output mode outside editor");}require(modeFound,"Output mode control missing");}

 // A delayed, inverted stereo loop must calibrate without manual values.
 for(const auto [delay, blockSize] : {std::pair{173,64}, std::pair{2382,1024}, std::pair{239000,1024}}) {
  PrimoPreNamAudioProcessor automatic;
  automatic.prepareToPlay(48000,blockSize);
  auto layout=automatic.getBusesLayout();
  layout.inputBuses.set(1,juce::AudioChannelSet::quadraphonic());
  layout.outputBuses.set(1,juce::AudioChannelSet::stereo());
  require(automatic.setBusesLayout(layout),"automatic ping buses refused");
  auto* routing=automatic.apvts.getParameter("hw_routing");
  routing->setValueNotifyingHost(routing->convertTo0to1(2));
  auto* compensation=automatic.apvts.getParameter("hw_latency");
  compensation->setValueNotifyingHost(compensation->convertTo0to1(999));
  const auto run=[&](bool connected) {
   std::array<std::vector<float>,2> delayed{std::vector<float>(delay), std::vector<float>(delay)};
   int cursor=0;
   automatic.triggerPingDetection();
   for(int block=0;block*blockSize<250000 && automatic.isPingInProgress();++block) {
    juce::AudioBuffer<float> buffer(6,blockSize);buffer.clear();
    for(int i=0;i<blockSize;++i) {
     for(int c=0;c<2;++c)buffer.setSample(4+c,i,connected?delayed[c][(cursor+i)%delay]:0);
    }
    automatic.processBlock(buffer,midi);
    for(int i=0;i<blockSize;++i)
     for(int c=0;c<2;++c)delayed[c][(cursor+i)%delay]=-0.5f*buffer.getSample(2+c,i);
    cursor=(cursor+blockSize)%delay;
    automatic.serviceControlUpdates();
   }
  };
  run(true);
  if(delay>96000){
   require(automatic.getStatus().contains("beyond"),"return near five seconds was missed");
   require(automatic.apvts.getRawParameterValue("hw_latency")->load()==999,"out-of-range return changed compensation");
   continue;
  }
  require(automatic.apvts.getRawParameterValue("hw_latency")->load()==delay,"stereo ping did not apply measured delay");
  require(automatic.apvts.getRawParameterValue("hw_insert")->load()==1,"successful ping did not enable insert");
  run(true);
  require(automatic.apvts.getRawParameterValue("hw_latency")->load()==delay,"repeated ping accumulated compensation");
  run(false);
  require(automatic.apvts.getRawParameterValue("hw_latency")->load()==delay,"missing return destroyed calibration");
  require(automatic.getStatus().contains("no return"),"missing return was not reported");
  require(automatic.setManualHardwareDelay(2.5,true).wasOk(),"manual ms rejected");
  require(automatic.apvts.getRawParameterValue("hw_latency")->load()==120 && automatic.getLatencySamples()==120,"milliseconds did not update PDC");
  require(automatic.setManualHardwareDelay(333,false).wasOk(),"manual samples rejected");
  require(automatic.getLatencySamples()==333,"manual samples did not update PDC");
  require(automatic.setManualHardwareDelay(-1,true).failed() && automatic.setManualHardwareDelay(96001,false).failed(),"invalid override accepted");
  require(automatic.getLatencySamples()==333,"rejected override changed PDC");
  automatic.prepareToPlay(96000,blockSize);
  require(automatic.setManualHardwareDelay(2.5,true).wasOk(),"manual ms at 96 kHz rejected");
  require(automatic.getLatencySamples()==240,"milliseconds did not follow host rate");
  automatic.triggerPingDetection();
  require(automatic.setManualHardwareDelay(250,false).failed(),"manual override interrupted ping");
 }

 // Hardware before PRE is processed by its gain, after PRE is not.
 {
  const auto outputFor=[&](int position,bool activeInsert) {
   PrimoPreNamAudioProcessor routed;
   auto layout=routed.getBusesLayout();
   layout.inputBuses.set(1,juce::AudioChannelSet::quadraphonic());
   layout.outputBuses.set(1,juce::AudioChannelSet::stereo());
   require(routed.setBusesLayout(layout),"position test buses refused");
   const auto parameter=[&](const char* id,float value) {
    auto* p=routed.apvts.getParameter(id);p->setValueNotifyingHost(p->convertTo0to1(value));
   };
   parameter("hw_position",(float)position);
   parameter("hw_insert",activeInsert?1.f:0.f);
   parameter("hw_routing",2);
   parameter("input_gain",6.0206f);
   for(const auto* id:{"filter_bypass","eq_bypass","console_bypass","tape_bypass"})parameter(id,1);
   routed.prepareToPlay(48000,64);
   juce::AudioBuffer<float> buffer(6,64);
   for(int block=0;block<40;++block) {
    buffer.clear();
    for(int i=0;i<64;++i) {
     buffer.setSample(0,i,0.05f);buffer.setSample(1,i,0.05f);
     buffer.setSample(4,i,0.1f);buffer.setSample(5,i,0.1f);
    }
    routed.processBlock(buffer,midi);
   }
   return buffer.getSample(0,63);
  };
  require(std::abs(outputFor(1,true)-0.2f)<0.001f,"return before PRE missed downstream processing");
  require(std::abs(outputFor(7,true)-0.1f)<0.001f,"return after PRE traversed PRE again");
  require(std::abs(outputFor(13,true)-0.1f)<0.001f,"replace PRE did not skip PRE");
  require(std::abs(outputFor(13,false)-0.1f)<0.001f,"disabled hardware still replaced PRE");
  for(int position=0;position<19;++position)
   require(std::isfinite(outputFor(position,true)),"invalid hardware insertion output");
 }

 {
  const juce::int64 start=1000000;
  require(TrialPeriod::validTimes(start,start,start+TrialPeriod::duration-1),"trial expired early");
  require(!TrialPeriod::validTimes(start,start,start+TrialPeriod::duration),"trial exceeded fourteen days");
  require(!TrialPeriod::validTimes(start,start+900000,start),"trial accepted clock rollback");
  require(!TrialPeriod::validTimes(0,0,1),"trial accepted corrupt dates");
  auto entries=PrimoPreNamAudioProcessor::getPresetCatalog();
  int factory=0,personal=0;
  for(const auto& entry:entries){
   require(entry["origin"].toString()!="Pedali","pedal-only entry leaked into channel-strip catalog");
   if(entry["origin"].toString()=="Personali")++personal;else ++factory;
  }
  require(entries.size()==415 && factory==408 && personal==7,"channel-strip preset catalog count incorrect");
  for(int i=0;i<6;++i){processor.applyFactoryPreset(i);for(int slot=0;slot<4;++slot)
    require(processor.getModelInfo(slot).state==PrimoPreNamAudioProcessor::ModelState::bypass,"clean factory preset unexpectedly requires a NAM model");}
 }
 {
  PrimoPreNamAudioProcessor nested;
  nested.configureHostBuses("SSL 360 Link");
  require(nested.getBusCount(true)==1 && nested.getBusCount(false)==1,"SSL Link exposes auxiliary buses");
  nested.prepareToPlay(48000,64);
  juce::AudioBuffer<float> audio(2,64);
  for(int block=0;block<10;++block){audio.clear();audio.setSample(0,0,0.1f);nested.processBlock(audio,midi);}
  require(std::isfinite(audio.getSample(0,0)),"SSL stereo processing failed");
 }
 // Feed the real tuner capture a harmonic-rich signal on the right input.
 for(double sampleRate:{44100.0,48000.0,96000.0}){
  TunerCapture capture;capture.prepare(sampleRate);capture.enabled=true;
  juce::AudioBuffer<float> input(2,127);
  for(double hz:{30.87,41.2034,82.4069,110.0,329.6276,440.0}){
   capture.prepare(sampleRate);
   int sample=0;
   TunerCapture::Frame frame;
   while(!capture.pop(frame)){
    require(sample<sampleRate,"no tuner frame");
    for(int i=0;i<127;++i,++sample){
     const double a=juce::MathConstants<double>::twoPi*hz*sample/sampleRate;
     input.setSample(0,i,0);
     input.setSample(1,i,(float)(0.11*std::sin(a)+0.16*std::sin(2*a)+0.05*std::sin(3*a)));
    }
    capture.push(input,2);
   }
   const float measured=TunerCapture::estimate(frame);
   require(measured>0&&std::abs(1200*std::log2(measured/hz))<5,"tuner pitch error exceeds five cents");
  }
 }
 {
  TunerCapture tuner;tuner.prepare(48000);tuner.startSession();
  juce::AudioBuffer<float> block(1,13000);
  auto feed=[&](float fundamental,float alias){
   for(int i=0;i<block.getNumSamples();++i){
    auto t=juce::MathConstants<double>::twoPi*i/48000;
    block.setSample(0,i,(float)(fundamental*std::sin(440*t)+alias*std::sin(5560*t)));
   }
   tuner.push(block,1);
  };
  TunerCapture::Frame frame;
  feed(0,1);require(tuner.pop(frame)&&TunerCapture::estimate(frame)==0,"false A from 5560 Hz");
  tuner.startSession();feed(0.1f,1);require(tuner.pop(frame)&&std::abs(TunerCapture::estimate(frame)-440)<2,"alias contaminated A");
  feed(1,0);tuner.startSession();require(!tuner.pop(frame),"old frame survived reopen");
  feed(1,0);tuner.prepare(96000);require(!tuner.pop(frame),"old frame survived rate change");
 }
 require(TunerCapture::estimate({{},6000})==0,"tuner returned a note for silence");
 std::cout<<"PASS: tuner on harmonic-rich notes from B0 to A4 at 44.1, 48 and 96 kHz; silence rejected\n";
 if(argc>3&&!documentation){
  view->setSize(1440,719);
  juce::Button* tuner=nullptr;
  for(auto* child:view->getChildren())if(auto* button=dynamic_cast<juce::Button*>(child);button&&button->getButtonText()=="TUNER")tuner=button;
  require(tuner!=nullptr,"tuner button missing");
  tuner->onClick();
  auto& capture=processor.getTuner();
  require(capture.enabled,"opening tuner did not enable capture");
  capture.prepare(48000);
  juce::AudioBuffer<float> input(1,12500);
  for(int i=0;i<input.getNumSamples();++i)input.setSample(0,i,0.1f*std::sin(juce::MathConstants<float>::twoPi*110*i/48000));
  capture.push(input,1);
  juce::Timer::callPendingTimersSynchronously();
  juce::Thread::sleep(65);
  juce::Timer::callPendingTimersSynchronously();
  juce::FileOutputStream stream{juce::File(juce::String(argv[3]))};stream.setPosition(0);stream.truncate();
  juce::PNGImageFormat png;
  require(png.writeImageToStream(view->createComponentSnapshot(view->getLocalBounds()),stream),"tuner screenshot failed");
  tuner->onClick();
  require(!capture.enabled,"closing tuner did not stop capture");
 }
 if(argc>1&&!documentation){view->setSize(1774,886);auto image=view->createComponentSnapshot(view->getLocalBounds());juce::FileOutputStream stream{juce::File(juce::String(argv[1]))};stream.setPosition(0);stream.truncate();juce::PNGImageFormat png;require(png.writeImageToStream(image,stream),"GUI render failed");}
 require(namDriveFinish("BOSS DS-1")!=namDriveFinish("BOSS SD-1"),"DS-1 and SD-1 finishes collide");
 require(namDriveFinish("BOSS BD-2")!=namDriveFinish("Unknown capture"),"BD-2 did not get a palette");
 require(namDriveFinish("BOSS DS-10")==namDriveFinish("Unknown capture"),"inexact model match");
 juce::AudioDeviceManager devices;
 juce::Value mute(true);
 StandaloneIOPanel standaloneIO(devices,mute);
 juce::Button* monitor=nullptr;
 for(auto* child:standaloneIO.getChildren())if(auto* button=dynamic_cast<juce::Button*>(child);button&&button->getButtonText().startsWith("MONITOR SOFTWARE"))monitor=button;
 require(monitor&&!monitor->getToggleState(),"monitor did not start muted");
 monitor->onClick();require(!static_cast<bool>(mute.getValue())&&monitor->getToggleState(),"monitor did not enable input");
 monitor->onClick();require(static_cast<bool>(mute.getValue())&&!monitor->getToggleState(),"monitor did not mute input");
 if(argc>4&&!documentation){
  juce::FileOutputStream stream{juce::File(juce::String(argv[4]))};stream.setPosition(0);stream.truncate();
  juce::PNGImageFormat png;require(png.writeImageToStream(standaloneIO.createComponentSnapshot(standaloneIO.getLocalBounds()),stream),"Standalone I/O screenshot failed");
 }
 if(argc>5&&!documentation){
  const auto bossFolder=processor.getNamLibraryRoot().getChildFile("Boss DS-1 - Distortion Pedal");
  auto captures=bossFolder.findChildFiles(juce::File::findFiles,false,"*.nam");
  require(!captures.isEmpty()&&processor.loadModel(2,captures[0]).isEmpty(),"BOSS capture failed to load");
  require(namDriveFinish(processor.getModelInfo(2).gear+" "+processor.getModelInfo(2).path)==namDriveFinish("BOSS DS-1"),"loaded BOSS capture did not resolve to DS-1");
  view->setSize(1440,719);
  juce::Thread::sleep(45);juce::Timer::callPendingTimersSynchronously();
  juce::FileOutputStream stream{juce::File(juce::String(argv[5]))};stream.setPosition(0);stream.truncate();
  juce::PNGImageFormat png;require(png.writeImageToStream(view->createComponentSnapshot(view->getLocalBounds()),stream),"Drive screenshot failed");
  processor.clearModel(2);
 }
 std::cout<<"PASS: standalone monitor value binding and NAM pedal palettes\n";
 if(argc>2&&!documentation){InsertPanel panel(processor);panel.setLookAndFeel(&view->getLookAndFeel());panel.setSize(720,603);auto image=panel.createComponentSnapshot(panel.getLocalBounds());juce::FileOutputStream stream{juce::File(juce::String(argv[2]))};stream.setPosition(0);stream.truncate();juce::PNGImageFormat png;require(png.writeImageToStream(image,stream),"Insert settings render failed");panel.setLookAndFeel(nullptr);}
 if(documentation&&argc>2){
  juce::File folder{juce::String(argv[2])};require(folder.createDirectory().wasOk(),"Cannot create documentation assets");
  PrimoPreNamAudioProcessor clean;clean.prepareToPlay(48000,256);clean.setNamLibraryRoot(juce::File("C:\\Audio\\NAM Library"));
  std::unique_ptr<juce::AudioProcessorEditor> cleanEditor(clean.createEditor());auto* cleanView=dynamic_cast<PrimoPreNamAudioProcessorEditor*>(cleanEditor.get());require(cleanView!=nullptr,"Documentation editor missing");cleanView->setSize(1774,886);
  const auto save=[&](juce::Component& component,const char* name,float scale=2.f){juce::FileOutputStream output(folder.getChildFile(name));output.setPosition(0);output.truncate();juce::PNGImageFormat png;require(png.writeImageToStream(component.createComponentSnapshot(component.getLocalBounds(),true,scale),output),"Documentation screenshot failed");};
  save(*cleanView,"interface-hd.png");
  if(marketing){
   for(int i=0;i<15;++i){int w=1064+710*i/14;cleanView->setSize(w,juce::roundToInt(w*886.0/1774.0));save(*cleanView,juce::String::formatted("resize-%02d.png",i).toRawUTF8(),1.f);}
   cleanView->setSize(1774,886);
   const auto start=cleanView->sectionHeaderBounds(1).getCentre().toFloat(),finish=cleanView->sectionHeaderBounds(4).getCentre().toFloat();
   const auto event=[&](juce::Point<float> p,bool dragged){return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),p,juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),1.f,0,0,0,0,cleanView,cleanView,juce::Time::getCurrentTime(),start,juce::Time::getCurrentTime(),1,dragged);};
   cleanView->mouseDown(event(start,false));
   for(int i=0;i<15;++i){cleanView->mouseDrag(event(start+(finish-start)*(i/14.f),true));save(*cleanView,juce::String::formatted("drag-%02d.png",i).toRawUTF8(),1.f);}
   cleanView->mouseUp(event(finish,true));require(clean.getSectionOrder()!=PrimoPreNamAudioProcessor::SectionOrder{0,1,2,3,4,5},"Marketing drag did not reorder sections");save(*cleanView,"reordered.png",1.f);
   clean.setSectionOrder({0,1,2,3,4,5});
   const int rate=48000,count=rate*12;juce::AudioBuffer<float> dry(2,count);dry.clear();juce::Random noise(64321);
   const double beat=60.0/100.0;
   const int notes[]={40,40,43,40,45,43,38,38};
   for(int n=0;n<count;++n){double t=n/(double)rate,step=std::fmod(t,beat/2),b=std::fmod(t,beat),sn=std::fmod(t,beat*2);int note=notes[(int)(t/(beat/2))%8];double hz=440*std::pow(2.0,(note-69)/12.0);double bass=0.20*std::exp(-step*7)*(std::sin(juce::MathConstants<double>::twoPi*hz*step)+0.22*std::sin(juce::MathConstants<double>::twoPi*2*hz*step));double kick=0.24*std::exp(-b*28)*std::sin(juce::MathConstants<double>::twoPi*(45*b+1.3*(1-std::exp(-b*55))));double hiss=noise.nextFloat()*2-1,hat=0.045*hiss*std::exp(-step*70),snare=sn>beat?0.11*hiss*std::exp(-(sn-beat)*24):0;float fade=(float)juce::jmin(1.0,t/0.02,(12-t)/0.08);dry.setSample(0,n,(float)(bass+kick+hat+snare)*fade);dry.setSample(1,n,(float)(bass+kick+hat*.7+snare*.9)*fade);}
   PrimoPreNamAudioProcessor demo;demo.resetPreset();
   const auto set=[&](const char* id,float value){auto* p=demo.apvts.getParameter(id);require(p!=nullptr,"Marketing parameter missing");p->setValueNotifyingHost(p->convertTo0to1(value));};
   set("drive_amount",24);set("drive_type",1);set("warm",25);set("dyn_enabled",1);set("dyn_threshold",-24);set("dyn_ratio",3);set("dyn_attack",20);set("dyn_release",120);set("dyn_mix",70);set("lowGain",1.5f);set("midGain",-1.0f);set("hpfFreq",30);
   demo.prepareToPlay(rate,256);juce::AudioBuffer<float> wet(2,count),block(juce::jmax(2,demo.getTotalNumInputChannels(),demo.getTotalNumOutputChannels()),256);juce::MidiBuffer midi;
   for(int pos=0;pos<count;pos+=256){const int size=juce::jmin(256,count-pos);block.setSize(block.getNumChannels(),size,false,false,true);block.clear();for(int c=0;c<2;++c)block.copyFrom(c,0,dry,c,pos,size);demo.processBlock(block,midi);for(int c=0;c<2;++c)wet.copyFrom(c,pos,block,c,0,size);}
   require(demo.getLatencySamples()==0,"Marketing native path unexpectedly delayed");
   const float dryRms=std::sqrt((dry.getRMSLevel(0,0,count)*dry.getRMSLevel(0,0,count)+dry.getRMSLevel(1,0,count)*dry.getRMSLevel(1,0,count))/2),wetRms=std::sqrt((wet.getRMSLevel(0,0,count)*wet.getRMSLevel(0,0,count)+wet.getRMSLevel(1,0,count)*wet.getRMSLevel(1,0,count))/2);require(wetRms>0.001f,"Marketing wet signal silent");float match=dryRms/wetRms;wet.applyGain(match);
   const auto wav=[&](const char* name,const juce::AudioBuffer<float>& audio){auto stream=folder.getChildFile(name).createOutputStream();juce::WavAudioFormat format;std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.release(),rate,2,24,{},0));require(writer&&writer->writeFromAudioSampleBuffer(audio,0,count),"Marketing WAV export failed");};wav("audio-dry.wav",dry);wav("audio-wet.wav",wet);
   folder.getChildFile("audio-info.json").replaceWithText("{\"source\":\"Original procedural bass and drums, 100 BPM\",\"processor\":\"PrimoCSNam native DSP\",\"NAM\":false,\"IR\":false,\"hardware\":false,\"rate\":48000,\"seconds\":12,\"rmsMatchDb\":"+juce::String(juce::Decibels::gainToDecibels(match),4)+",\"parameters\":{\"drive_amount\":24,\"drive_type\":1,\"warm\":25,\"dyn_enabled\":1,\"dyn_threshold\":-24,\"dyn_ratio\":3,\"dyn_attack\":20,\"dyn_release\":120,\"dyn_mix\":70,\"lowGain\":1.5,\"midGain\":-1,\"hpfFreq\":30}}");
  }
  EqIRPanel eq(clean);save(eq,"eq-ir.png");LibraryPanel library(clean);save(library,"library.png");
  InsertPanel insert(clean);insert.setLookAndFeel(&cleanView->getLookAndFeel());insert.setSize(720,603);save(insert,"insert-generic.png");insert.setLookAndFeel(nullptr);
  for(auto* child:cleanView->getChildren())if(auto* button=dynamic_cast<juce::Button*>(child);button&&button->getButtonText()=="TUNER"){button->onClick();break;}
  save(*cleanView,"tuner.png");
 }
 std::cout<<"PASS: REAPER interface handshake/refcount, physical channel names, nonadjacent L/R, stop guard, stereo/mono topology, unrelated route preservation, reapply, rollback request, closed device, saved choices, native 3D faceplate, long Output fader at three sizes (mock host API; no hardware tested)\n";
 }catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}return 0;}
