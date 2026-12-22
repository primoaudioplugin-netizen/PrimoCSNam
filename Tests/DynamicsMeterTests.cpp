#include "PluginProcessor.h"
#include "GUI/DynamicsPanel.h"
#include <iostream>
static void require(bool x,const char* message){if(!x)throw std::runtime_error(message);}
static void fill(juce::AudioBuffer<float>& b,float left,float right){for(int i=0;i<b.getNumSamples();++i){b.setSample(0,i,left);b.setSample(1,i,right);}}
static void parameter(PrimoPreNamAudioProcessor& p,const char* id,float x){auto* a=p.apvts.getParameter(id);a->setValueNotifyingHost(a->convertTo0to1(x));}
static float toneMeter(PrimoPreNamAudioProcessor& p,float amplitude,bool right,int frames=48000){p.prepareToPlay(48000,64);juce::AudioBuffer<float> b(2,64);juce::MidiBuffer midi;for(int pos=0;pos<frames;pos+=64){int count=juce::jmin(64,frames-pos);b.setSize(2,count,false,false,true);for(int i=0;i<count;++i){float x=amplitude*std::sin((float)(pos+i)*juce::MathConstants<float>::twoPi*1000/48000);b.setSample(0,i,x);b.setSample(1,i,right?x:0);}p.processBlock(b,midi);}return juce::Decibels::gainToDecibels(p.getRmsLevel(),-100.0f);}
int main(int argc,char** argv){juce::ScopedJuceInitialiser_GUI init;try{
 // EBU Tech 3341 Table 1, cases 1-5. Generate stereo signals locally.
 using Segment=std::pair<double,float>;
 auto ebu=[](int test,float expected,std::initializer_list<Segment> segments,bool allWindows){
  LoudnessMeter meter;
  meter.prepare(48000);
  juce::AudioBuffer<float> signal(2,240);
  for(auto [seconds,db]:segments){
   const int frames=juce::roundToInt(seconds*48000);
   const float gain=juce::Decibels::decibelsToGain(db);
   for(int pos=0;pos<frames;pos+=240){
    const int count=std::min(240,frames-pos);
    signal.setSize(2,count,false,false,true);
    for(int i=0;i<count;++i){
     const auto value=gain*static_cast<float>(std::sin(juce::MathConstants<double>::twoPi*((pos+i)%48)/48.0));
     signal.setSample(0,i,value);
     signal.setSample(1,i,value);
    }
    meter.process(signal,2);
   }
  }
  const auto r=meter.reading();
  const bool pass=std::abs(r.integrated-expected)<=0.1f &&
      (!allWindows || (std::abs(r.momentary-expected)<=0.1f && std::abs(r.shortTerm-expected)<=0.1f));
  std::cout<<(pass?"PASS":"FAIL")<<" EBU "<<test<<" M="<<r.momentary<<" S="<<r.shortTerm
           <<" I="<<r.integrated<<" expected="<<expected<<std::endl;
  return pass;
 };
 bool ebuPassed=ebu(1,-23,{{20,-23}},true);
 ebuPassed=ebu(2,-33,{{20,-33}},true)&&ebuPassed;
 ebuPassed=ebu(3,-23,{{10,-36},{60,-23},{10,-36}},false)&&ebuPassed;
 ebuPassed=ebu(4,-23,{{10,-72},{10,-36},{60,-23},{10,-36},{10,-72}},false)&&ebuPassed;
 ebuPassed=ebu(5,-23,{{20,-26},{20.1,-20},{20,-26}},false)&&ebuPassed;
 {
  // EBU Tech 3341 Table 1, cases 9, 11, 12 and 14.
  constexpr int rate=48000, step=240;
  auto push=[](LoudnessMeter& meter,int first,int count,float db,juce::AudioBuffer<float>& signal){
   signal.setSize(2,count,false,false,true);
   const float gain=db<-100.0f?0.0f:juce::Decibels::decibelsToGain(db);
   for(int i=0;i<count;++i){
    const auto value=gain*static_cast<float>(std::sin(juce::MathConstants<double>::twoPi*((first+i)%48)/48.0));
    signal.setSample(0,i,value);
    signal.setSample(1,i,value);
   }
   meter.process(signal,2);
  };
  juce::AudioBuffer<float> signal(2,step);
  // Cases 10 and 13 are independent files with 20 different start offsets.
  for(int test:{10,13}){
   const bool shortTerm=test==10;
   const int window=shortTerm?144000:19200;
   const int shift=shortTerm?7200:960;
   float error=0;
   for(int n=0;n<20;++n){
    LoudnessMeter meter;
    meter.prepare(rate);
    float maximum=-1000.0f;
    const int start=n*shift;
    for(int pos=0;pos<start+window+rate;pos+=step){
     push(meter,pos,step,pos>=start && pos<start+window?-23.0f:-120.0f,signal);
     const auto reading=meter.reading();
     maximum=std::max(maximum,shortTerm?reading.shortTerm:reading.momentary);
    }
    error=std::max(error,std::abs(maximum+23.0f));
   }
   ebuPassed=error<=0.1f && ebuPassed;
   std::cout<<(error<=0.1f?"PASS":"FAIL")<<" EBU "<<test<<" max error LU="<<error<<std::endl;
  }
  {
   LoudnessMeter fixed,variable;
   fixed.prepare(rate);
   variable.prepare(rate);
   juce::AudioBuffer<float> blocks(2,1024);
   constexpr std::array<int,7> chunks{1,37,240,511,1024,65,257};
   constexpr int frames=rate*10;
   for(int pos=0;pos<frames;pos+=step)push(fixed,pos,step,-23,blocks);
   for(int pos=0,i=0;pos<frames;++i){
    const int count=std::min(chunks[(size_t)i%chunks.size()],frames-pos);
    push(variable,pos,count,-23,blocks);
    pos+=count;
   }
   const auto a=fixed.reading(), b=variable.reading();
   require(a.momentary==b.momentary && a.shortTerm==b.shortTerm &&
           a.integrated==b.integrated && a.range==b.range,"LUFS depends on host block sizes");
   std::cout<<"PASS LUFS identical final readings with fixed and variable block sizes"<<std::endl;
  }
  for(int test:{9,11,12,14}){
   LoudnessMeter meter;
   meter.prepare(rate);
   const bool shortTerm=test==9||test==11;
   const bool alternating=test==9||test==12;
   float error=0;
   if(alternating){
    const int period=rate*(shortTerm?3:0.4);
    const int rise=rate*(shortTerm?1.34:0.18);
    const int duration=rate*(shortTerm?15:10);
    for(int pos=0;pos<duration;pos+=step){
     push(meter,pos,step,pos%period<rise?-20:-30,signal);
     if(pos+step>=rate*(shortTerm?3:1)){
      const auto r=meter.reading();
      error=std::max(error,std::abs((shortTerm?r.shortTerm:r.momentary)+23));
     }
    }
   }else{
    const int window=rate*(shortTerm?3:0.4);
    const int shift=rate*(shortTerm?0.15:0.02);
    for(int n=0;n<20;++n){
     float maximum=-1000.0f;
     for(int pos=0;pos<window*2;pos+=step){
      push(meter,pos,step,pos>=n*shift&&pos<n*shift+window?float(-38+n):-120.0f,signal);
      const auto r=meter.reading();
      maximum=std::max(maximum,shortTerm?r.shortTerm:r.momentary);
     }
     error=std::max(error,std::abs(maximum-float(-38+n)));
    }
   }
   ebuPassed=error<=0.1f && ebuPassed;
   std::cout<<(error<=0.1f?"PASS":"FAIL")<<" EBU "<<test<<" max error LU="<<error<<std::endl;
  }
 }
 require(ebuPassed,"EBU Tech 3341 stereo synthetic cases");
 {
  // EBU Tech 3341 cases 15-23 as inputs to the limiter.
  struct PeakCase{int id,period;double amplitude,phase;};
  constexpr PeakCase cases[]={{15,4,0.5,0},{16,4,0.5,45},{17,6,0.5,60},
                              {18,8,0.5,67.5},{19,4,1.41,45},
                              {20,0,0,0},{21,0,0,0},{22,0,0,0},{23,0,0,0}};
  constexpr double pi=juce::MathConstants<double>::pi;
  constexpr float ceiling=-8.0f;
  auto reconstructedPeak=[](const std::array<float,512>& samples){
   double maximum=0;
   for(int phase=0;phase<32;++phase){
    std::array<double,96> coefficients{};
    double sum=0;
    for(int k=-47;k<=48;++k){
     const double t=k-phase/32.0;
     const double sinc=t==0.0?1.0:std::sin(pi*t)/(pi*t);
     const double window=0.42+0.5*std::cos(pi*t/48.0)+0.08*std::cos(2*pi*t/48.0);
     coefficients[(size_t)(k+47)]=sinc*window;
     sum+=sinc*window;
    }
    for(int i=128;i<384;++i){
     double value=0;
     for(int k=-47;k<=48;++k)value+=samples[(size_t)(i+k)]*coefficients[(size_t)(k+47)];
     maximum=std::max(maximum,std::abs(value/sum));
    }
   }
   return juce::Decibels::gainToDecibels(maximum);
  };
  constexpr int centre=7936, radius=144;
  std::array<double,2*radius+1> lowPass{};
  double norm=0;
  for(int k=-radius;k<=radius;++k){
   const double t=double(k)/radius;
   const double window=0.42+0.5*std::cos(pi*t)+0.08*std::cos(2*pi*t);
   const double coefficient=window*(k==0?0.25:std::sin(pi*k/4.0)/(pi*k));
   lowPass[(size_t)(k+radius)]=coefficient;
   norm+=coefficient;
  }
  for(auto& coefficient:lowPass)coefficient/=norm;
  const auto transient=[&](int frame,int phase){
   double value=0;
   for(int k=-radius;k<=radius;++k){
    const int t=4*(frame-centre)+phase+k;
    const double sample=t<0?0.5*std::sin(2*pi*t/24.0):
                        t<16?std::sin(2*pi*t/16.0):0.5*std::sin(2*pi*(t-16)/24.0);
    value+=sample*lowPass[(size_t)(k+radius)];
   }
   return static_cast<float>(value);
  };
  bool peaksPassed=true;
  for(const auto& item:cases)for(int quality:{1,2})for(int lookahead=1;lookahead<=10;++lookahead){
   TruePeakLimiter limiter;
   limiter.prepare(48000,2,quality,(float)lookahead,64,true);
   juce::AudioBuffer<float> signal(2,64);
   std::array<float,512> input{},left{},right{};
   float reduction=0;
   const int latency=limiter.getLatency();
   for(int frame=0;frame<8960;frame+=64){
    for(int i=0;i<64;++i){
     const int n=frame+i;
     const float value=item.period==0?transient(n,item.id-20):
         static_cast<float>(item.amplitude*std::sin(2*pi*(n%item.period)/item.period+item.phase*pi/180.0));
     const float taper=std::min(1.0f,n/480.0f);
     signal.setSample(0,i,0.7f*taper*value);
     signal.setSample(1,i,taper*value);
     if(n>=7680 && n<8192)input[(size_t)(n-7680)]=value;
    }
    const float blockReduction=limiter.process(signal,true,ceiling,80.0f);
    if(frame+64>7680+latency && frame<8192+latency)
     reduction=std::max(reduction,blockReduction);
    for(int i=0;i<64;++i){
     const int position=frame+i-latency-7680;
     if(position>=0 && position<512){
      left[(size_t)position]=signal.getSample(0,i);
      right[(size_t)position]=signal.getSample(1,i);
     }
    }
   }
   const double raw=reconstructedPeak(input);
   const double out=std::max(reconstructedPeak(left),reconstructedPeak(right));
   const double expected=item.id>=20?0.0:item.id==19?3.0:-6.0;
   const bool pass=raw>=expected-0.4 && raw<=expected+0.2
                    && out<=ceiling && (item.id>=20 || out>=ceiling-1.0) && reduction>0.0f;
   peaksPassed=peaksPassed&&pass;
   std::cout<<(pass?"PASS":"FAIL")<<" EBU true peak "<<item.id<<" "<<(quality==1?4:8)
            <<"x lookahead_ms="<<lookahead<<" input="<<raw<<" dBTP output="<<out<<" dBTP GR="<<reduction<<std::endl;
  }
  require(peaksPassed,"EBU synthetic limiter peak tests");
 }
 auto loudnessTone=[](LoudnessMeter& meter,double sr,int seconds,float amplitude,bool stereo){
  juce::AudioBuffer<float> signal(2,257);
  const int frames=juce::roundToInt(sr*seconds);
  for(int pos=0;pos<frames;){
   const int count=std::min(257,frames-pos);
   signal.setSize(2,count,false,false,true);
   for(int i=0;i<count;++i){
    const float x=amplitude*static_cast<float>(std::sin(juce::MathConstants<double>::twoPi*997*(pos+i)/sr));
    signal.setSample(0,i,x);signal.setSample(1,i,stereo?x:0);
   }
   meter.process(signal,stereo?2:1);pos+=count;
  }
 };
 for(double sr:{44100.0,48000.0,96000.0}){
  LoudnessMeter meter;meter.prepare(sr);
  require(meter.reading().integrated<-999,"uninitialized loudness");
  loudnessTone(meter,sr,5,0.1f,true);
  const auto r=meter.reading();
  require(std::abs(r.momentary+20)<0.15f&&std::abs(r.shortTerm+20)<0.15f&&std::abs(r.integrated+20)<0.15f,"stereo loudness calibration");
  loudnessTone(meter,sr,5,0,true);
  require(std::abs(meter.reading().integrated+20)<0.15f,"loudness silence gate");
  meter.requestReset();loudnessTone(meter,sr,5,0.1f,false);
  require(std::abs(meter.reading().integrated+23.0103f)<0.15f,"loudness reset/mono calibration");
  std::cout<<"PASS: LUFS "<<sr<<" stereo M="<<r.momentary<<" S="<<r.shortTerm<<" I="<<r.integrated<<"\n";
 }
 {
  LoudnessMeter meter;meter.prepare(48000);
  loudnessTone(meter,48000,32,0.1f,true);
  require(!meter.reading().rangeStable,"LRA marked stable too soon");
  loudnessTone(meter,48000,32,0.0316227766f,true);
  const auto r=meter.reading();
  require(r.rangeStable&&std::abs(r.range-10)<0.6f,"LRA two-level calibration");
  std::cout<<"PASS: LRA "<<r.range<<" LU, stable after 64 seconds\n";
 }
 DynamicsStage comp;DynamicsStage::Settings s;s.enabled=true;s.threshold=-18;s.ratio=4;s.attackMs=1;s.kneeDb=0;comp.prepare(48000);juce::AudioBuffer<float> b(2,64);
 for(int block=0;block<750;++block){fill(b,0.5f,0.05f);comp.process(b,0,64,s);}float expectedDb=-(juce::Decibels::gainToDecibels(0.5f)+18)*0.75f,expected=0.5f*juce::Decibels::decibelsToGain(expectedDb);
 require(std::abs(b.getSample(0,63)-expected)<0.0001f,"compressor threshold/ratio curve incorrect");require(std::abs(b.getSample(1,63)/b.getSample(0,63)-0.1f)<1e-5f,"stereo link changed channel balance");require(std::abs(comp.getReductionDb()+expectedDb)<0.02f,"GR meter does not match attenuation");
 for(int pos=0;pos<4800;pos+=64){fill(b,0,0);comp.process(b,0,juce::jmin(64,4800-pos),s);}require(std::abs(comp.getReductionDb()-(-expectedDb/std::exp(1.0f)))<0.2f,"release time constant incorrect");
 comp.prepare(48000);s.ratio=1;for(int block=0;block<300;++block){fill(b,0.5f,0.05f);comp.process(b,0,64,s);}require(std::abs(b.getSample(0,63)-0.5f)<1e-6f,"ratio 1 is not unity");
 comp.prepare(48000);s.ratio=4;s.kneeDb=6;for(int block=0;block<750;++block){fill(b,juce::Decibels::decibelsToGain(-18.0f),0);comp.process(b,0,64,s);}require(std::abs(comp.getReductionDb()-0.5625f)<0.02f,"soft knee curve incorrect");
 comp.prepare(48000);s.enabled=false;fill(b,0.25f,-0.1f);comp.process(b,0,64,s);require(b.getSample(0,63)==0.25f&&b.getSample(1,63)==-0.1f,"disabled dynamics changed audio");
 PrimoPreNamAudioProcessor p;const float zeroVuPeak=juce::Decibels::decibelsToGain(-18.0f)*std::sqrt(2.0f);float stereo=toneMeter(p,zeroVuPeak,true),left=toneMeter(p,zeroVuPeak,false);require(std::abs(stereo+18)<0.1f&&std::abs(left+18)<0.1f,"0 VU does not equal -18 dBFS RMS of loudest channel");
 float settled=toneMeter(p,zeroVuPeak,true,14400);require(std::abs(settled+18)<0.15f,"VU settling is not near 300ms");float peakMinus18=toneMeter(p,juce::Decibels::decibelsToGain(-18.0f),true);require(std::abs(peakMinus18+21.0103f)<0.1f,"VU confuses sine peak with RMS");
 juce::MidiBuffer midi;fill(b,0.5f,0);p.processBlockBypassed(b,midi);for(int block=0;block<50;++block){b.clear();p.processBlockBypassed(b,midi);}require(std::abs(p.getPeakLevel()-0.5f)<1e-6f,"peak hold lost a transient before 750ms");for(int block=0;block<1600;++block){b.clear();p.processBlockBypassed(b,midi);}require(p.getPeakLevel()<0.01f,"peak hold failed to decay");
 fill(b,1.1f,0);p.processBlockBypassed(b,midi);for(int i=0;i<50;++i){b.clear();p.processBlockBypassed(b,midi);}require(p.hasClipped(),"bypass output clip not metered");p.clearClip();b.clear();p.processBlockBypassed(b,midi);require(!p.hasClipped()&&p.getPeakLevel()==0,"clip/peak reset failed");
 p.resetPreset();p.prepareToPlay(48000,64);const int latencyBeforeDynamics=p.getTotalPdcLatency();parameter(p,"dyn_enabled",1);parameter(p,"dyn_threshold",-24);toneMeter(p,0.5f,true);require(p.getTotalPdcLatency()==latencyBeforeDynamics&&p.getGainReductionDb()>0,"dynamics added latency or failed to reduce gain");
 // Exercise both external layouts through the full processor, including the right key channel.
 PrimoPreNamAudioProcessor keyed;
 for(auto sc:{juce::AudioChannelSet::mono(),juce::AudioChannelSet::stereo()}){
  auto layout=keyed.getBusesLayout();layout.inputBuses.set(2,sc);
  require(keyed.setBusesLayout(layout),"sidechain layout rejected");
  parameter(keyed,"dyn_enabled",1);parameter(keyed,"dyn_sc_ext",1);
  parameter(keyed,"dyn_threshold",-24);parameter(keyed,"dyn_sc_hpf",0);
  parameter(keyed,"filter_bypass",1);keyed.prepareToPlay(48000,64);
  juce::AudioBuffer<float> full(2+sc.size(),64);
  auto keyRun=[&](float key){
   for(int block=0;block<750;++block){
    full.clear();fill(full,0.04f,0.02f);
    for(int i=0;i<64;++i)full.setSample(1+sc.size(),i,key);
    keyed.processBlock(full,midi);
   }
  };
  keyRun(0.65f);require(keyed.getGainReductionDb()>8,"external key failed to trigger compressor");
  require(std::abs(full.getSample(1,63)/full.getSample(0,63)-0.5f)<1e-4f,"external sidechain broke stereo link");
  require(full.getSample(0,63)<0.02f,"sidechain leaked into output or did not attenuate");
  parameter(keyed,"dyn_sc_hpf",180);keyRun(0.65f);
  require(keyed.getGainReductionDb()<0.05f,"sidechain HPF failed to reject DC");
  require(std::abs(full.getSample(0,63)-0.04f)<1e-3f,"sidechain HPF changed program signal");
  parameter(keyed,"dyn_sc_hpf",0);parameter(keyed,"dyn_sc_ext",0);keyRun(0.65f);
  require(keyed.getGainReductionDb()<0.05f,"internal mode read the external key");
 }
 // With every module bypassed, the declared oversampling delay must still be present.
 PrimoPreNamAudioProcessor bypassed;
 for(auto id:{"filter_bypass","eq_bypass","console_bypass","tape_bypass"})parameter(bypassed,id,1);
 parameter(bypassed,"drive_quality",2);bypassed.prepareToPlay(48000,64);
 const int latency=bypassed.getTotalPdcLatency();require(latency>0,"bypass removed oversampling PDC");
 int firstSample=-1;
 for(int block=0;block<16;++block){
  b.clear();if(block==0)b.setSample(0,0,0.25f);bypassed.processBlock(b,midi);
  for(int i=0;i<64;++i)if(std::abs(b.getSample(0,i))>1e-6f){
   require(firstSample==-1&&std::abs(b.getSample(0,i)-0.25f)<1e-6f,"bypassed modules changed dry impulse");
   firstSample=block*64+i;
  }
 }
 require(firstSample==latency,"bypassed dry signal misaligned with reported latency");
 DynamicsPanel panel(p);require(panel.getNumChildComponents()>=15,"dynamics controls absent");if(argc>1){juce::FileOutputStream stream{juce::File(juce::String(argv[1]))};stream.setPosition(0);stream.truncate();juce::PNGImageFormat png;require(png.writeImageToStream(panel.createComponentSnapshot(panel.getLocalBounds()),stream),"dynamics snapshot failed");}
 std::cout<<"PASS: linked stereo compression, threshold/ratio, soft knee, release, unity ratio, disabled transparency, dynamics add no latency, RMS/VU calibration, hard-panned source, 300ms settling, peak/RMS distinction, peak hold/decay, bypass metering, clip reset, mono/stereo external sidechain, detector HPF, aligned module bypass\n";
 }catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<std::endl;return 1;}return 0;}
