#pragma once
#include <JuceHeader.h>
#include <atomic>

class LoudnessMeter {
public:
 struct Reading { float momentary,shortTerm,integrated,range; bool rangeStable; };
 void prepare(double rate) noexcept {
  hop=juce::jmax(1,juce::roundToInt(rate*0.01));
  const auto k=std::tan(juce::MathConstants<double>::pi*1681.974450955533/rate);
  const auto q=0.7071752369554196, vh=std::pow(10.0,3.999843853973347/20.0);
  const auto vb=std::pow(vh,0.4996667741545416), d=1+k/q+k*k;
  shelfCoefficients={(vh+vb*k/q+k*k)/d,2*(k*k-vh)/d,(vh-vb*k/q+k*k)/d,2*(k*k-1)/d,(1-k/q+k*k)/d};
  const auto h=std::tan(juce::MathConstants<double>::pi*38.13547087602444/rate);
  const auto r=0.5003270373238773, e=1+h/r+h*h;
  highPassCoefficients={1,-2,1,2*(h*h-1)/e,(1-h/r+h*h)/e};
  reset();
 }
 void requestReset() noexcept {resetPending.store(true,std::memory_order_relaxed);}
 Reading reading() const noexcept {
  return {momentary.load(),shortTerm.load(),integrated.load(),range.load(),rangeStable.load()};
 }
 void process(const juce::AudioBuffer<float>& buffer,int channels) noexcept {
  if(resetPending.exchange(false,std::memory_order_relaxed))reset();
  for(int n=0;n<buffer.getNumSamples();++n){
   for(int c=0;c<channels;++c){
    const auto sample=buffer.getSample(c,n);
    const auto weighted=highPass[(size_t)c].tick(highPassCoefficients,
                       shelf[(size_t)c].tick(shelfCoefficients,std::isfinite(sample)?sample:0));
    energy+=weighted*weighted;
   }
   if(++samples==hop)recordHop();
  }
 }
private:
 static constexpr float unavailable=-1000.0f;
 static constexpr int gatingHops=10, secondHops=100;
 static constexpr int momentaryHops=40, shortTermHops=300;
 static constexpr int bins=1101; // -70 to +40 LUFS in 0.1 LU bins
 using Coefficients=std::array<double,5>;
 struct Section {
  double z1=0,z2=0;
  double tick(const Coefficients& a,double x) noexcept {
   const double y=a[0]*x+z1;z1=a[1]*x-a[3]*y+z2;z2=a[2]*x-a[4]*y;return y;
  }
 };
 struct Bin{double energy=0;uint64_t count=0;};
 using Histogram=std::array<Bin,bins>;
 static float toLoudness(double power) noexcept {
  return power>0?static_cast<float>(-0.691+10*std::log10(power)):unavailable;
 }
 static int index(float loudness) noexcept {
  return juce::jlimit(0,bins-1,juce::roundToInt((loudness+70)*10));
 }
 static void push(Histogram& h,double power) noexcept {
  const auto value=toLoudness(power);
  if(value>=-70){
   auto& b=h[(size_t)index(value)];b.energy+=power;++b.count;
  }
 }
 static Bin sum(const Histogram& source,int start) noexcept {
  Bin result;
  for(int i=start;i<bins;++i){const auto& b=source[(size_t)i];result.energy+=b.energy;result.count+=b.count;}
  return result;
 }
 double average(int count) const noexcept {
  double total=0;
  for(int i=1;i<=count;++i)total+=history[(size_t)((cursor+shortTermHops-i)%shortTermHops)];
  return total/count;
 }
 void recordHop() noexcept {
  history[(size_t)cursor]=energy/hop;cursor=(cursor+1)%shortTermHops;
  energy=0;samples=0;++hops;
  if(hops>=momentaryHops){
   const auto value=average(momentaryHops);
   momentary=toLoudness(value);
   if(hops%gatingHops==0)push(blocks,value);
  }
  if(hops>=shortTermHops){
   const auto value=average(shortTermHops);
   shortTerm=toLoudness(value);
   if(hops%secondHops==0)push(shortBlocks,value);
  }
  if(hops==momentaryHops || hops%secondHops==0){
   const auto absolute=sum(blocks,0);
   if(absolute.count){
    const auto gated=sum(blocks,index(toLoudness(absolute.energy/absolute.count)-10));
    if(gated.count)integrated=toLoudness(gated.energy/gated.count);
   }
   const auto absoluteShort=sum(shortBlocks,0);
   if(absoluteShort.count){
    const auto start=index(toLoudness(absoluteShort.energy/absoluteShort.count)-20);
    const auto kept=sum(shortBlocks,start).count;
    if(kept){
     auto percentile=[&](double fraction){
      const auto target=static_cast<uint64_t>(std::ceil(kept*fraction));
      uint64_t count=0;
      for(int i=start;i<bins;++i)if((count+=shortBlocks[(size_t)i].count)>=target)return i;
      return bins-1;
     };
     range=(percentile(0.95)-percentile(0.10))*0.1f;
     rangeStable=hops>=60*secondHops;
    }
   }
  }
 }
 void reset() noexcept {
  shelf={};highPass={};history={};blocks={};shortBlocks={};
  cursor=samples=0;hops=0;energy=0;
  momentary=shortTerm=integrated=range=unavailable;rangeStable=false;
 }
 Coefficients shelfCoefficients{},highPassCoefficients{};
 std::array<Section,2> shelf{},highPass{};
 std::array<double,shortTermHops> history{};
 Histogram blocks{},shortBlocks{};
 int hop=480,cursor=0,samples=0;
 uint64_t hops=0;
 double energy=0;
 std::atomic<float> momentary{unavailable},shortTerm{unavailable},integrated{unavailable},range{unavailable};
 std::atomic<bool> resetPending{false},rangeStable{false};
};
