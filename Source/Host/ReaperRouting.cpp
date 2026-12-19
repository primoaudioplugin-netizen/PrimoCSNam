#include "ReaperRouting.h"
#include <pluginterfaces/base/funknown.h>
#include <pluginterfaces/vst/ivsthostapplication.h>
namespace {
// ABI declared by Cockos: https://github.com/justinfrankel/reaper-sdk/blob/main/sdk/reaper_vst3_interfaces.h
class ReaperApplication : public Steinberg::FUnknown {
public:
 virtual void* PLUGIN_API getReaperApi(Steinberg::CStringA)=0;
 virtual void* PLUGIN_API getReaperParent(Steinberg::uint32)=0;
 virtual void* PLUGIN_API reaperExtended(Steinberg::uint32,void*,void*,void*)=0;
};
constexpr Steinberg::TUID reaperIID=INLINE_UID(0x79655E36,0x77EE4267,0xA573FEF7,0x4912C27C);
}
struct ReaperRouting::Impl {
 mutable juce::CriticalSection lock;ReaperApplication* host=nullptr;Resolver resolve;void* testProject=nullptr;void* testParent=nullptr;
 ~Impl(){if(host)host->release();}
 template<class T>T api(const char* name) const {return reinterpret_cast<T>(resolve?resolve(name):nullptr);}
 void* project() const{return host?host->getReaperParent(3):testProject;}
 void* parent() const{return host?host->getReaperParent(1):testParent;}
 Ports ports() const {
  Ports p;auto info=api<bool(*)(const char*,char*,int)>("GetAudioDeviceInfo");char b[1024]{};
  auto in=api<int(*)()>("GetNumAudioInputs"),out=api<int(*)()>("GetNumAudioOutputs");
  auto inName=api<const char*(*)(int)>("GetInputChannelName"),outName=api<const char*(*)(int)>("GetOutputChannelName");
  if(!info||!in||!out||!inName||!outName){p.detail="Automatic port access is unavailable. Connect Hardware Send/Return buses in your DAW.";return p;}
  if(!info("MODE",b,1024)){p.detail="The host audio device is closed. Open it in your DAW audio settings.";return p;}
  p.device=b;if(info("IDENT_OUT",b,1024))p.device+=" | "+juce::String(b);
  for(int i=0;i<juce::jlimit(0,512,in());++i)p.inputs.add(juce::String(i+1)+"  "+juce::String(inName(i)));
  for(int i=0;i<juce::jlimit(0,512,out());++i)p.outputs.add(juce::String(i+1)+"  "+juce::String(outName(i)));
  p.available=parent()!=nullptr && !p.inputs.isEmpty() && !p.outputs.isEmpty();p.detail=p.available?"Track insert. Apply at transport stopped. Send 3/4, guarded return 5/6.":"No track context or no active device channels.";return p;
 }
};
ReaperRouting::ReaperRouting():impl(std::make_unique<Impl>()){}
ReaperRouting::~ReaperRouting()=default;
void ReaperRouting::setIHostApplication(Steinberg::FUnknown* ptr){
 if(ptr && hostNameChanged){
  Steinberg::Vst::IHostApplication* application=nullptr;
  constexpr Steinberg::TUID hostIID=INLINE_UID(0x58E595CC,0xDB2D4969,0x8B6AAF8C,0x36A664E5);
  if(ptr->queryInterface(hostIID,(void**)&application)==Steinberg::kResultOk){
   Steinberg::Vst::String128 name{};
   if(application->getName(name)==Steinberg::kResultOk)
    hostNameChanged(juce::String(juce::CharPointer_UTF16((const juce::CharPointer_UTF16::CharType*)name)));
   application->release();
  }
 }
 const juce::ScopedLock guard(impl->lock);if(impl->host)impl->host->release();impl->host=nullptr;impl->resolve={};
 void* object=nullptr;if(ptr && ptr->queryInterface(reaperIID,&object)==Steinberg::kResultOk){impl->host=static_cast<ReaperApplication*>(object);auto* h=impl->host;impl->resolve=[h](const char* key){return h->getReaperApi(key);};}
}
void ReaperRouting::setTestHost(Resolver r,void* project,void* track){const juce::ScopedLock guard(impl->lock);impl->resolve=std::move(r);impl->testProject=project;impl->testParent=track;}
ReaperRouting::Ports ReaperRouting::getPorts() const {const juce::ScopedLock guard(impl->lock);return impl->ports();}
bool ReaperRouting::isReaperHost() const {const juce::ScopedLock guard(impl->lock);return impl->host!=nullptr;}
bool ReaperRouting::transportStopped() const {const juce::ScopedLock guard(impl->lock);auto play=impl->api<int(*)(void*)>("GetPlayStateEx");return play&&impl->project()&&play(impl->project())==0;}
int ReaperRouting::deviceBufferSamples() const
{
 const juce::ScopedLock guard(impl->lock);
 const auto info=impl->api<bool(*)(const char*,char*,int)>("GetAudioDeviceInfo");
 char value[64]{};
 return info && info("BSIZE",value,sizeof(value)) ? juce::String(value).getIntValue() : 0;
}
juce::Result ReaperRouting::apply(const Selection& s,juce::String& owner){
 const juce::ScopedLock guard(impl->lock);auto ports=impl->ports();if(!ports.available)return juce::Result::fail(ports.detail);
 auto valid=[](int i,int n){return i>=0&&i<n;};
 if(!valid(s.sendLeft,ports.outputs.size())||!valid(s.returnLeft,ports.inputs.size())||(!s.mono&&(!valid(s.sendRight,ports.outputs.size())||!valid(s.returnRight,ports.inputs.size()))))return juce::Result::fail("Selected channel is no longer available. Refresh device channels.");
 if(!s.mono&&(s.sendLeft==s.sendRight||s.returnLeft==s.returnRight))return juce::Result::fail("Stereo requires different L and R channels.");
 auto project=impl->project(),parent=impl->parent();
 auto play=impl->api<int(*)(void*)>("GetPlayStateEx");auto current=impl->api<void*(*)(int,char*,int)>("EnumProjects");auto validate=impl->api<bool(*)(void*,void*,const char*)>("ValidatePtr2");
 auto count=impl->api<int(*)(void*)>("CountTracks");auto track=impl->api<void*(*)(void*,int)>("GetTrack");auto insert=impl->api<void(*)(int,bool)>("InsertTrackAtIndex");
 auto get=impl->api<double(*)(void*,const char*)>("GetMediaTrackInfo_Value");auto set=impl->api<bool(*)(void*,const char*,double)>("SetMediaTrackInfo_Value");
 auto text=impl->api<bool(*)(void*,const char*,char*,bool)>("GetSetMediaTrackInfo_String");auto sends=impl->api<int(*)(void*,int)>("GetTrackNumSends");
 auto makeSend=impl->api<int(*)(void*,void*)>("CreateTrackSend");auto sendSet=impl->api<bool(*)(void*,int,int,const char*,double)>("SetTrackSendInfo_Value");
 auto sendText=impl->api<bool(*)(void*,int,int,const char*,char*,bool)>("GetSetTrackSendInfo_String");
 auto begin=impl->api<void(*)(void*)>("Undo_BeginBlock2");auto end=impl->api<void(*)(void*,const char*,int)>("Undo_EndBlock2");auto undo=impl->api<int(*)(void*)>("Undo_DoUndo2");
 auto arrange=impl->api<void(*)()>("UpdateArrange");
 auto master=impl->api<void*(*)(void*)>("GetMasterTrack");auto sendGet=impl->api<double(*)(void*,int,int,const char*)>("GetTrackSendInfo_Value");
 auto trackGuid=impl->api<const void*(*)(void*)>("GetTrackGUID");
 if(!play||!current||!validate||!count||!track||!insert||!get||!set||!text||!sends||!makeSend||!sendSet||!sendText||!begin||!end||!undo)return juce::Result::fail("Automatic routing is unavailable in this host. Connect the hardware buses in your DAW.");
 if(!project||project!=current(-1,nullptr,0)||!validate(project,parent,"MediaTrack*"))return juce::Result::fail("Activate the project tab containing this track.");
 if(play(project)!=0)return juce::Result::fail("Stop playback/recording before applying hardware routing.");
 if(!master||!sendGet)return juce::Result::fail("Cannot verify the host master outputs. Check physical routing in your DAW.");
 if(auto* m=master(project))for(int i=0;i<sends(m,1);++i){int destination=(int)sendGet(m,1,i,"I_DSTCHAN"),source=(int)sendGet(m,1,i,"I_SRCCHAN");int first=destination&1023,encoding=source>>10;int width=(destination&1024)?1:(encoding==0?2:encoding==1?1:encoding*2);
  auto conflicts=[&](int channel){return channel>=first&&channel<first+width;};
  if(conflicts(s.sendLeft)||(!s.mono&&conflicts(s.sendRight)))return juce::Result::fail("Selected Send output is also used by Master monitoring. Choose dedicated hardware outputs.");
 }
 if(!trackGuid||!trackGuid(parent))return juce::Result::fail("Cannot identify the parent track.");
 auto identity=juce::String::toHexString(trackGuid(parent),16,0);
 juce::String token=owner.isEmpty()?juce::Uuid().toString():owner;
 char prior[4096]{};text(parent,"P_EXT:PrimoPreNamOwner",prior,false);
 char boundTrack[4096]{};text(parent,"P_EXT:PrimoPreNamOwnerTrack",boundTrack,false);
 if(!*prior)token=juce::Uuid().toString(); // A copied preset must not adopt another track's monitor returns.
 else if(identity!=juce::String(boundTrack))return juce::Result::fail("Copied insert routing detected. Configure this insert on a new dedicated track without copied hardware sends.");
 if(*prior && token!=juce::String(prior))return juce::Result::fail("This track already has a Primo hardware insert. Use one hardware insert per dedicated track.");
 begin(project);juce::String failure;
 try {
  auto must=[](bool ok){if(!ok)throw std::runtime_error("A host routing operation failed");};
  auto setText=[&](void* t,const char* key,const juce::String& value){juce::HeapBlock<char> b((size_t)value.getNumBytesAsUTF8()+1);std::memcpy(b.getData(),value.toRawUTF8(),(size_t)value.getNumBytesAsUTF8()+1);must(text(t,key,b.getData(),true));};
  must(set(parent,"I_NCHAN",juce::jmax(6.0,get(parent,"I_NCHAN"))));setText(parent,"P_EXT:PrimoPreNamOwner",token);setText(parent,"P_EXT:PrimoPreNamOwnerTrack",identity);
  for(int side=0;side<2;++side){bool active=side==0||!s.mono;juce::String sideToken=token+(side==0?"/L":"/R");
   int output=-1;for(int i=0;i<sends(parent,1);++i){char tag[4096]{};sendText(parent,1,i,"P_EXT:PrimoPreNam",tag,false);if(sideToken==juce::String(tag)){output=i;break;}}
   if(output<0&&active){output=makeSend(parent,nullptr);if(output<0)throw std::runtime_error("Cannot create hardware send");char tag[4096]{};sideToken.copyToUTF8(tag,4096);must(sendText(parent,1,output,"P_EXT:PrimoPreNam",tag,true));}
   if(output>=0){must(sendSet(parent,1,output,"B_MUTE",active?0:1));must(sendSet(parent,1,output,"I_SRCCHAN",1024+2+side));if(active)must(sendSet(parent,1,output,"I_DSTCHAN",1024+(side==0?s.sendLeft:s.sendRight)));must(sendSet(parent,1,output,"I_SENDMODE",3));must(sendSet(parent,1,output,"D_VOL",1));must(sendSet(parent,1,output,"D_PAN",0));}
   void* returned=nullptr;for(int i=0;i<count(project);++i){auto* t=track(project,i);char tag[4096]{};text(t,"P_EXT:PrimoPreNam",tag,false);if(sideToken==juce::String(tag)){returned=t;break;}}
   if(!returned&&active){int n=count(project);insert(n,false);returned=track(project,n);if(!returned)throw std::runtime_error("Cannot create return monitor track");setText(returned,"P_EXT:PrimoPreNam",sideToken);setText(returned,"P_NAME","Primo Return "+juce::String(side==0?"L":"R")+" ["+token.substring(0,8)+"]");}
   if(returned){must(set(returned,"B_MAINSEND",0));if(active)must(set(returned,"I_RECINPUT",side==0?s.returnLeft:s.returnRight));must(set(returned,"I_RECMODE",2));must(set(returned,"I_RECMON",active?1:0));must(set(returned,"I_RECARM",active?1:0));
    int receive=-1;for(int i=0;i<sends(returned,0);++i){char tag[4096]{};sendText(returned,0,i,"P_EXT:PrimoPreNam",tag,false);if(sideToken==juce::String(tag)){receive=i;break;}}
    if(receive<0&&active){receive=makeSend(returned,parent);if(receive<0)throw std::runtime_error("Cannot route return to insert");char tag[4096]{};sideToken.copyToUTF8(tag,4096);must(sendText(returned,0,receive,"P_EXT:PrimoPreNam",tag,true));}
    if(receive>=0){must(sendSet(returned,0,receive,"B_MUTE",active?0:1));must(sendSet(returned,0,receive,"I_SRCCHAN",1024));must(sendSet(returned,0,receive,"I_DSTCHAN",1024+4+side));must(sendSet(returned,0,receive,"I_SENDMODE",1));must(sendSet(returned,0,receive,"I_MIDIFLAGS",31));must(sendSet(returned,0,receive,"D_VOL",1));}
   }
  }
 }catch(const std::exception& e){failure=e.what();}
 end(project,"PrimoPreNam: configure hardware send/return",-1);
 if(failure.isNotEmpty()){undo(project);return juce::Result::fail(failure+". Host changes undone.");}
 owner=token;if(arrange)arrange();return juce::Result::ok();
}
