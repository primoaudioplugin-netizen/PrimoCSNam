#include <JuceHeader.h>
#include "NAM/NamWrapper.h"
#include <iostream>
int main(int argc,char** argv){if(argc!=3)return 2;auto manifest=juce::JSON::parse(juce::File(juce::String(argv[1])));auto* files=manifest.getArray();if(!files)return 3;juce::AudioFormatManager formats;formats.registerBasicFormats();juce::FileOutputStream out{juce::File(juce::String(argv[2]))};if(!out.openedOk())return 4;out.setPosition(0);out.truncate();int n=0;
 for(auto& entry:*files){auto* result=new juce::DynamicObject();juce::var record(result);result->setProperty("relative",entry["relative"]);result->setProperty("kind",entry["kind"]);result->setProperty("status","ready");
  try{juce::File file(entry["path"].toString());
   if(entry["kind"].toString()=="NAM"){
    auto model=nam::get_dsp(std::filesystem::path(file.getFullPathName().toWideCharPointer()));if(!model)throw std::runtime_error("No NAM instance");
    if(model->NumInputChannels()!=1||model->NumOutputChannels()!=1){result->setProperty("status","unsupported_channels");}
    else{double rate=model->GetExpectedSampleRate();if(rate<=0)rate=48000;model->Reset(rate,64);std::array<float,64> input{},output{};double peak=0;bool finite=true;
     juce::Array<juce::var> gain,upper,distortion;
     auto start=juce::Time::getHighResolutionTicks();
     // Coherent tone periods permit fundamental/upper-band measurements without window leakage.
     constexpr int frames=4096, fundamental=16, treble=256;
     for(float amplitude:{0.015f,0.06f,0.24f}){
      double power=0,dc=0,loSin=0,loCos=0,hiSin=0,hiCos=0;
      for(int pos=-1024;pos<frames;pos+=64){
       for(int i=0;i<64;++i){
        double t=juce::MathConstants<double>::twoPi*(pos+i)/frames;
        input[(size_t)i]=(float)(amplitude*(0.8*std::sin(fundamental*t)+0.2*std::sin(treble*t)));
       }
       auto* in=input.data();auto* dst=output.data();model->process(&in,&dst,64);
       for(int i=0;i<64;++i){
        const double x=output[(size_t)i];
        if(!std::isfinite(x)){finite=false;continue;}
        peak=std::max(peak,std::abs(x));if(pos<0)continue;
        double t=juce::MathConstants<double>::twoPi*(pos+i)/frames;
        power+=x*x;dc+=x;loSin+=x*std::sin(fundamental*t);loCos+=x*std::cos(fundamental*t);
        hiSin+=x*std::sin(treble*t);hiCos+=x*std::cos(treble*t);
       }
      }
      auto db=[](double x){return 10*std::log10(std::max(1e-20,x));};
      const double ac=std::max(0.0,power/frames-std::pow(dc/frames,2));
      const double lo=2*(loSin*loSin+loCos*loCos)/(frames*frames);
      const double hi=2*(hiSin*hiSin+hiCos*hiCos)/(frames*frames);
      gain.add(db(ac/(amplitude*amplitude*0.34)));
      upper.add(db(hi)-db(lo)+12.0411998);
      distortion.add(db(std::max(0.0,ac-lo-hi)/std::max(1e-20,ac)));
     }
     result->setProperty("sampleRate",rate);result->setProperty("testPeak",peak);
     result->setProperty("gainDb",gain);result->setProperty("upperRelativeDb",upper);
     result->setProperty("residualDb",distortion);
     result->setProperty("monoProbeRealtimePercent",100*juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks()-start)/(15360/rate));
     if(!finite)result->setProperty("status","nonfinite_model_output");
     else if(peak<1e-8)result->setProperty("status","silent_model_output");
    }
   }else{
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file.createInputStream()));if(!reader)throw std::runtime_error("Cannot decode audio container");
    result->setProperty("sampleRate",reader->sampleRate);result->setProperty("channels",(int)reader->numChannels);result->setProperty("frames",reader->lengthInSamples);result->setProperty("container",reader->getFormatName());
    if(reader->numChannels<1||reader->numChannels>2){result->setProperty("status","unsupported_channels");}
    else if(reader->lengthInSamples<=0){result->setProperty("status","empty_audio");}
    else{juce::AudioBuffer<float> buffer((int)reader->numChannels,4096);double peak=0,power=0,dc=0;bool finite=true,decoded=true;
     for(juce::int64 pos=0;pos<reader->lengthInSamples;pos+=4096){int count=(int)juce::jmin((juce::int64)4096,reader->lengthInSamples-pos);if(!reader->read(&buffer,0,count,pos,true,true)){decoded=false;break;}for(int c=0;c<buffer.getNumChannels();++c)for(int i=0;i<count;++i){double x=buffer.getSample(c,i);finite=finite&&std::isfinite(x);if(std::isfinite(x)){peak=std::max(peak,std::abs(x));power+=x*x;dc+=x;}}}
     const auto samples=reader->lengthInSamples*(juce::int64)reader->numChannels;result->setProperty("peak",peak);result->setProperty("rms",std::sqrt(power/(double)samples));result->setProperty("mean",dc/(double)samples);
     if(!decoded)result->setProperty("status","decode_error");else if(!finite)result->setProperty("status","nonfinite_audio");else if(peak==0)result->setProperty("status","silent_audio");
     else if(reader->lengthInSamples>reader->sampleRate*30)result->setProperty("status","over_30s_review");
    }
   }
  }catch(const std::exception& e){result->setProperty("status","load_error");result->setProperty("detail",juce::String(e.what()));}
  out.writeText(juce::JSON::toString(record,true)+"\n",false,false,nullptr);if(++n%100==0){out.flush();std::cout<<n<<" / "<<files->size()<<std::endl;}
 }out.flush();std::cout<<"PASS: inspected "<<n<<" unique files; see per-file status (not a listening or realtime performance certification)\n";return 0;
}
