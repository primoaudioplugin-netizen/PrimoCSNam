#pragma once
#include <JuceHeader.h>
#include <atomic>
#include <vector>

#if JUCE_WINDOWS && JUCE_ASIO
namespace {
class HardwareLoopProbe final : public juce::AudioIODeviceCallback {
public:
 static constexpr int frames=48000*3, length=1023;
 static constexpr int offsets[]{8192,32768};
 HardwareLoopProbe(){
  for(auto& channel:recording)channel.resize(frames);
  uint32_t seed=0x40b8a237u;
  for(auto& x:sequence){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;x=(seed&1u)?0.01f:-0.01f;}
 }
 void audioDeviceAboutToStart(juce::AudioIODevice*) override {}
 void audioDeviceStopped() override {}
 void audioDeviceIOCallbackWithContext(const float* const* input,int in,float* const* output,int out,
                                       int count,const juce::AudioIODeviceCallbackContext&) override {
  for(int c=0;c<out;++c)if(output[c])juce::FloatVectorOperations::clear(output[c],count);
  int pos=position.load(std::memory_order_relaxed);
  if(in!=2 || out!=2 || !input[0] || !input[1] || !output[0] || !output[1]){validLayout=false;return;}
  for(int i=0;i<count && pos<frames;++i,++pos){
   for(int c=0;c<2;++c){
    recording[(size_t)c][(size_t)pos]=input[c][i];
    const int index=pos-offsets[c];
    if(index>=0 && index<length)output[c][i]=sequence[(size_t)index];
   }
  }
  position.store(pos,std::memory_order_release);
 }
 struct Match{int delay=0;double correlation=0,gain=0;};
 Match match(int sent,int received) const {
  Match best;
  constexpr double signalPower=length*0.0001;
  for(int delay=0;delay<16000;++delay){
   double cross=0,power=0;
   for(int i=0;i<length;++i){
    const auto sample=recording[(size_t)received][(size_t)(offsets[sent]+delay+i)];
    if(!std::isfinite(sample)){power=0;break;}
    cross+=sample*sequence[(size_t)i];power+=sample*sample;
   }
   const double correlation=power>1.0e-8?cross/std::sqrt(power*signalPower):0;
   if(std::abs(correlation)>std::abs(best.correlation))best={delay,correlation,cross/signalPower};
  }
  return best;
 }
 std::atomic<int> position{0};
 std::atomic<bool> validLayout{true};
private:
 std::array<float,length> sequence{};
 std::array<std::vector<float>,2> recording;
};

juce::String verifyAudientLoop(bool& ok){
 ok=false;
 std::unique_ptr<juce::AudioIODeviceType> type(juce::AudioIODeviceType::createAudioIODeviceType_ASIO());
 if(!type)return "FAIL ASIO non disponibile\n";
 type->scanForDevices();
 juce::String name;
 for(const auto& candidate:type->getDeviceNames())if(candidate.containsIgnoreCase("Audient")){name=candidate;break;}
 if(name.isEmpty())return "FAIL Audient non trovata: "+type->getDeviceNames().joinIntoString(", ")+"\n";
 std::unique_ptr<juce::AudioIODevice> device(type->createDevice(name,name));
 if(!device)return "FAIL apertura Audient\n";
 const auto inputs=device->getInputChannelNames();
 const auto outputs=device->getOutputChannelNames();
 if(inputs.size()<2 || outputs.size()<4)return "FAIL canali richiesti non esposti\n";
 juce::BigInteger in,out;in.setRange(0,2,true);out.setRange(2,2,true);
 const auto error=device->open(in,out,48000,device->getDefaultBufferSize());
 if(error.isNotEmpty())return "FAIL apertura Audient: "+error+"\n";
 HardwareLoopProbe probe;
 if(device->getActiveInputChannels()!=in || device->getActiveOutputChannels()!=out ||
    device->getCurrentSampleRate()!=48000){device->close();return "FAIL maschera canali o frequenza inattesa\n";}
 const int buffer=device->getCurrentBufferSizeSamples();
 device->start(&probe);
 const auto start=juce::Time::getMillisecondCounter();
 while(probe.position.load(std::memory_order_acquire)<HardwareLoopProbe::frames && probe.validLayout.load()
       && juce::Time::getMillisecondCounter()-start<5500)juce::Thread::sleep(20);
 device->stop();device->close();
 if(probe.position.load()!=HardwareLoopProbe::frames || !probe.validLayout.load())return "FAIL acquisizione incompleta\n";
 juce::String log="Dispositivo: "+name+"\n48 kHz, buffer "+juce::String(buffer)+" campioni. Segnale -40 dBFS.\n";
 ok=true;
 for(int sent=0;sent<2;++sent)for(int received=0;received<2;++received){
  const auto result=probe.match(sent,received);
  log+=outputs[sent+2]+" -> "+inputs[received]+": correlazione "+juce::String(result.correlation,3)
     +", ritardo "+juce::String(result.delay)+" campioni, guadagno "+juce::String(result.gain,4)+"\n";
  if(sent==received)ok=ok && std::abs(result.correlation)>0.55 && std::abs(result.gain)>0.01;
 }
 return log+(ok?"PASS loopback fisico 3/4 verso 1/2\n":"FAIL correlazione insufficiente sul percorso previsto\n");
}
}
#endif
