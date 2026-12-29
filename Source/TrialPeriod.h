#pragma once
#include <JuceHeader.h>
#include "BuildEdition.h"
#if PRIMO_DEMO_BUILD && JUCE_WINDOWS
#include <windows.h>
#include <wincrypt.h>
#pragma comment(lib, "Crypt32.lib")
#endif

#if PRIMO_DEMO_BUILD && (JUCE_MAC || JUCE_LINUX)
#include "PortableTrial.h"
#endif
class TrialPeriod {
 enum class Status { checking, active, expired, clockError, storageError };
public:
 static constexpr juce::int64 duration = 14LL*24*60*60*1000;
 static bool validTimes(juce::int64 first,juce::int64 last,juce::int64 now) {
  return first>0 && last>=first && now>=last-300000 && now>=first && now-first<duration;
 }
 bool active() const {
#if PRIMO_DEMO_BUILD && (JUCE_MAC || JUCE_LINUX)
  return portable.active();
#else
  return allowed.load();
#endif
 }
 juce::String description() const {
#if PRIMO_DEMO_BUILD && (JUCE_MAC || JUCE_LINUX)
  return portable.description();
#elif PRIMO_DEMO_BUILD
  switch(status.load()){
   case Status::active:return "DEMO - "+juce::String(days.load())+" giorni rimanenti";
   case Status::expired:return "DEMO - periodo di prova scaduto";
   case Status::clockError:return "DEMO - verifica data non riuscita";
   case Status::storageError:return "DEMO - verifica archivio locale non riuscita";
   default:return "DEMO - verifica in corso";
  }
#else
  return {};
#endif
 }
 void refresh() {
#if PRIMO_DEMO_BUILD && (JUCE_MAC || JUCE_LINUX)
  portable.refresh();
#elif PRIMO_DEMO_BUILD && JUCE_WINDOWS
  const juce::ScopedLock guard(lock);
  const auto now=juce::Time::currentTimeMillis();
  const auto tick=juce::Time::getMillisecondCounterHiRes();
  if(tick<nextCheck)return;
  nextCheck=tick+60000;
  const auto folder=juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
      .getChildFile("PrimoAudio/PrimoCSNam/Trial");
  juce::InterProcessLock processLock("PrimoAudio.PrimoCSNam.Trial."+juce::String::toHexString(folder.getFullPathName().hashCode64()));
  if(!processLock.enter(100)){
   status=Status::storageError;allowed=false;nextCheck=tick+5000;return;
  }
  const auto stateFile=folder.getChildFile("state.dat");
  const auto markerFile=folder.getChildFile("started.dat");
  const auto encrypted=stateFile.loadFileAsString();
  juce::int64 first=now,last=now;
  bool ok=true;
  if(encrypted.isNotEmpty()) {
   juce::MemoryBlock bytes;
   ok=bytes.fromBase64Encoding(encrypted);
   DATA_BLOB input{(DWORD)bytes.getSize(),(BYTE*)bytes.getData()},output{};
   ok=ok && CryptUnprotectData(&input,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&output);
   if(ok) {
    const auto fields=juce::StringArray::fromTokens(juce::String::fromUTF8((const char*)output.pbData,(int)output.cbData),"|","");
    ok=fields.size()==3 && fields[0]=="1";
    if(ok){first=fields[1].getLargeIntValue();last=fields[2].getLargeIntValue();}
    LocalFree(output.pbData);
   }
  } else if(stateFile.exists() || markerFile.exists())ok=false;
  auto outcome=ok?Status::active:Status::storageError;
  if(ok && !validTimes(first,last,now)){
   outcome=first>0 && last>=first && now>=first && now>=last-300000
       ?Status::expired:Status::clockError;
   ok=false;
  }
  if(ok) {
   const auto plain="1|"+juce::String(first)+"|"+juce::String(juce::jmax(now,last));
   DATA_BLOB input{(DWORD)plain.getNumBytesAsUTF8(),(BYTE*)plain.toRawUTF8()},output{};
   ok=CryptProtectData(&input,L"PrimoCSNam demo",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&output)!=0;
   if(ok) {
    juce::MemoryBlock bytes(output.pbData,output.cbData);LocalFree(output.pbData);
    ok=folder.createDirectory().wasOk() && stateFile.replaceWithText(bytes.toBase64Encoding())
        && markerFile.replaceWithText("1");
   }
  }
  if(!ok && outcome==Status::active)outcome=Status::storageError;
  if(outcome==Status::storageError)nextCheck=tick+5000;
  status=outcome;
  days=(int)juce::jmax<juce::int64>(0,(duration-(now-first)+86400000-1)/86400000);
  allowed=ok;
#endif
 }
#if PRIMO_DEMO_BUILD && (JUCE_MAC || JUCE_LINUX)
 TrialPeriod(){
  // Resolve the trial state synchronously once at construction so the very
  // first audio blocks (and the test suite) see the settled state; later
  // re-checks keep running asynchronously via refresh(). Keychain/secret
  // service round-trips are short and this matches the Windows behaviour.
  portable.runSynchronously();
 }
#endif
private:
#if PRIMO_DEMO_BUILD && (JUCE_MAC || JUCE_LINUX)
 PortableTrial portable;
#endif
 double nextCheck=0;
 juce::CriticalSection lock;
 std::atomic<Status> status{Status::checking};
 std::atomic<bool> allowed{PRIMO_DEMO_BUILD==0};
 std::atomic<int> days{14};
};
