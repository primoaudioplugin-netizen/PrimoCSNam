#if defined(__APPLE__)
// Apple SDK headers must be included before JUCE headers: MacTypes.h declares
// a global `Point` typedef that clashes with juce::Point when JUCE symbols
// are visible while the SDK header is parsed.
#include <Security/Security.h>
#endif
#include "TrialPeriod.h"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#if defined(JUCE_LINUX)
#include <libsecret/secret.h>
#endif

namespace {
enum class ReadResult { found, missing, failed };
static bool trialTraceEnabled(){ return std::getenv("PRIMO_TRIAL_TRACE")!=nullptr; }
static void trialTrace(const char* fmt,...){
 if(!trialTraceEnabled())return;
 char buffer[1024];
 std::va_list ap;va_start(ap,fmt);
 std::vsnprintf(buffer,sizeof(buffer),fmt,ap);
 va_end(ap);
 std::fprintf(stderr,"%s\n",buffer);std::fflush(stderr);
 if(auto* traceFile=std::getenv("PRIMO_TRIAL_TRACE_FILE")){
  if(auto* f=std::fopen(traceFile,"a")){std::fprintf(f,"%s\n",buffer);std::fclose(f);}
 }
}
#if JUCE_MAC
struct Query {
 CFMutableDictionaryRef value=CFDictionaryCreateMutable(nullptr,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
 Query(){
  CFDictionarySetValue(value,kSecClass,kSecClassGenericPassword);
  CFDictionarySetValue(value,kSecAttrService,CFSTR("PrimoAudio.PrimoCSNam.Trial"));
  CFDictionarySetValue(value,kSecAttrAccount,CFSTR("trial-v1"));
  CFDictionarySetValue(value,kSecUseAuthenticationUI,kSecUseAuthenticationUIFail);
 }
 ~Query(){CFRelease(value);}
};
#else
const SecretSchema trialSchema={"org.primoaudio.PrimoCSNam.Trial",SECRET_SCHEMA_NONE,
 {{"account",SECRET_SCHEMA_ATTRIBUTE_STRING},{nullptr,SECRET_SCHEMA_ATTRIBUTE_STRING}}};
#endif
}

struct PortableTrial::Store {
#if JUCE_MAC
 void cancel(){}
 ReadResult read(juce::String& plain){
  Query query;
  CFDictionarySetValue(query.value,kSecReturnData,kCFBooleanTrue);
  CFTypeRef result=nullptr;
  const auto status=SecItemCopyMatching(query.value,&result);
  trialTrace("read status=%d found=%d",(int)status,result!=nullptr);
  if(status==errSecItemNotFound)return ReadResult::missing;
  if(status!=errSecSuccess || !result)return ReadResult::failed;
  const auto data=static_cast<CFDataRef>(result);
  plain=juce::String::fromUTF8(reinterpret_cast<const char*>(CFDataGetBytePtr(data)),(int)CFDataGetLength(data));
  CFRelease(result);
  return ReadResult::found;
 }
 bool write(const juce::String& plain,bool create){
  Query query;
  auto bytes=CFDataCreate(nullptr,reinterpret_cast<const UInt8*>(plain.toRawUTF8()),(CFIndex)plain.getNumBytesAsUTF8());
  if(!bytes)return false;
  OSStatus status;
  if(create){
   CFDictionarySetValue(query.value,kSecValueData,bytes);
   status=SecItemAdd(query.value,nullptr);
  }else{
   const void* keys[]={kSecValueData};const void* values[]={bytes};
   auto update=CFDictionaryCreate(nullptr,keys,values,1,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
   status=SecItemUpdate(query.value,update);CFRelease(update);
  }
  trialTrace("write create=%d status=%d",(int)create,(int)status);
  CFRelease(bytes);return status==errSecSuccess;
 }
#else
 GCancellable* cancellation=g_cancellable_new();
 ~Store(){g_object_unref(cancellation);}
 void cancel(){g_cancellable_cancel(cancellation);}
 ReadResult read(juce::String& plain){
  GError* error=nullptr;
  auto* value=secret_password_lookup_sync(&trialSchema,cancellation,&error,"account","trial-v1",nullptr);
  if(error){g_error_free(error);return ReadResult::failed;}
  if(!value)return ReadResult::missing;
  plain=juce::String::fromUTF8(value);secret_password_free(value);
  return ReadResult::found;
 }
 bool write(const juce::String& plain,bool){
  GError* error=nullptr;
  auto ok=secret_password_store_sync(&trialSchema,SECRET_COLLECTION_DEFAULT,"PrimoCSNam Demo",plain.toRawUTF8(),
                                     cancellation,&error,"account","trial-v1",nullptr);
  if(error)g_error_free(error);
  return ok;
 }
#endif
};

PortableTrial::PortableTrial():juce::Thread("PrimoCSNam trial storage"),store(std::make_unique<Store>()){}
PortableTrial::~PortableTrial(){signalThreadShouldExit();store->cancel();waitForThreadToExit(-1);}
void PortableTrial::runSynchronously(){if(!isThreadRunning())run();}
bool PortableTrial::active() const{return state.load()==State::active;}
juce::String PortableTrial::description() const {
 switch(state.load()){
  case State::active:return "DEMO - "+juce::String(days.load())+" giorni rimanenti";
  case State::expired:return "DEMO - periodo di prova scaduto";
  case State::clockError:return "DEMO - verifica data non riuscita";
  case State::storageError:return "DEMO - archivio credenziali non disponibile o non valido";
  default:return "DEMO - verifica in corso";
 }
}
void PortableTrial::refresh(){
 if(!isThreadRunning() && juce::Time::getMillisecondCounterHiRes()>=nextCheck.load())
  startThread();
}
void PortableTrial::run(){
 trialTrace("run begin sync=%d",(int)!isThreadRunning());
 const auto folder=juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("PrimoAudio/PrimoCSNam/Trial");
 const auto marker=folder.getChildFile("started.dat");
 juce::InterProcessLock lock("PrimoAudio.PrimoCSNam.Trial."+juce::String::toHexString(folder.getFullPathName().hashCode64()));
 auto result=State::storageError;
 const auto locked=lock.enter(2000);
 trialTrace("lock=%d",(int)locked);
 if(locked && !threadShouldExit() && folder.createDirectory().wasOk()){
  juce::String plain;
  const auto read=store->read(plain);
  trialTrace("read result=%d plain=%s",(int)read,plain.toRawUTF8());
  const auto now=juce::Time::currentTimeMillis();
  juce::int64 first=now,last=now;
  bool valid=read==ReadResult::missing && !marker.exists();
  if(read==ReadResult::found){
   auto fields=juce::StringArray::fromTokens(plain,"|","");
   valid=fields.size()==3 && fields[0]=="1" && fields[1].containsOnly("0123456789") && fields[2].containsOnly("0123456789");
   if(valid){first=fields[1].getLargeIntValue();last=fields[2].getLargeIntValue();valid=first>0 && last>=first;}
  }
  trialTrace("valid=%d first=%lld last=%lld now=%lld",(int)valid,(long long)first,(long long)last,(long long)now);
  if(valid && !threadShouldExit()){
   if(now<first || now<last-300000)result=State::clockError;
   else if(now-first>=TrialPeriod::duration)result=State::expired;
   else if(store->write("1|"+juce::String(first)+"|"+juce::String(juce::jmax(now,last)),read==ReadResult::missing)
           && (marker.existsAsFile() || marker.replaceWithText("1"))){
    days=(int)((TrialPeriod::duration-(now-first)+86399999)/86400000);
    result=State::active;
   }
  }
 }
 trialTrace("final state=%d",(int)result);
 state=result;
 nextCheck=juce::Time::getMillisecondCounterHiRes()+(result==State::storageError?5000:60000);
}
