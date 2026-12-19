#pragma once
#include <JuceHeader.h>
// All allocation and coefficient design take place in prepare(), never process().
class SampleHistory {
public:
 void prepare(int minimum){size=1;while(size<minimum)size*=2;for(auto& c:data)c.assign((size_t)size,0);}
 void push(int ch,int64_t n,float x) noexcept {
  data[(size_t)ch][(size_t)((-n)&(size-1))]=x;
 }
 double convolve(int ch,int64_t n,const float* weights,int taps) const noexcept {
  if(n<0)return 0;
  jassert(taps<=size);
  const int count=(int)std::min<int64_t>(taps,n+1);
  // Newest-first indexing leaves at most two contiguous spans.
  const int start=(int)((-n)&(size-1));
  const int first=std::min(count,size-start);
  const auto* samples=data[(size_t)ch].data();
  double result=0;
  for(int i=0;i<first;++i)result+=weights[i]*samples[start+i];
  for(int i=first;i<count;++i)result+=weights[i]*samples[i-first];
  return result;
 }
private:int size=1;std::array<std::vector<float>,2> data;
};
class SincKernel {
public:
 void prepare(double inputRate,double outputRate){
  half=(int)std::ceil(32*juce::jmax(1.0,inputRate/outputRate));taps=2*half+1;coefficients.resize((size_t)(phases*taps));
  const double cutoff=0.45*juce::jmin(1.0,outputRate/inputRate);
  for(int p=0;p<phases;++p){double sum=0,frac=(double)p/phases;
   for(int k=0;k<taps;++k){double d=half-frac-k;
    double window=std::abs(d)<=half?0.42+0.5*std::cos(juce::MathConstants<double>::pi*d/half)+0.08*std::cos(juce::MathConstants<double>::twoPi*d/half):0;
    double z=juce::MathConstants<double>::twoPi*cutoff*d;
    double weight=2*cutoff*(std::abs(z)<1e-12?1:std::sin(z)/z)*window;
    coefficients[(size_t)(p*taps+k)]=(float)weight;sum+=weight;
   }
   for(int k=0;k<taps;++k)coefficients[(size_t)(p*taps+k)]/=(float)sum;
  }
 }
 float sample(const SampleHistory& h,int ch,double time) const noexcept {
  auto n=(int64_t)std::floor(time);double frac=time-(double)n;int p=juce::jlimit(0,phases-1,(int)(frac*phases));auto* w=coefficients.data()+p*taps;
  return (float)h.convolve(ch,n,w,taps);
 }
 int getDelay() const noexcept{return half;}int getTaps() const noexcept{return taps;}
private:static constexpr int phases=1024;int half=32,taps=65;std::vector<float> coefficients;
};
class StereoDelay {
public:
 void prepare(int samples=8192){capacity=samples;for(auto& c:data)c.assign((size_t)capacity,0);position=0;}
 void reset(){for(auto& c:data)std::fill(c.begin(),c.end(),0.0f);position=0;}
 std::array<float,2> recent(int age) const noexcept {
  jassert(age>0 && age<capacity);
  const auto i=(size_t)((position-age+capacity)%capacity);
  return {data[0][i],data[1][i]};
 }
 void scaleRecent(int samples,const std::array<float,256>& gains) noexcept {
  if(capacity<=0)return; samples=juce::jmin(juce::jmin(samples,(int)gains.size()),capacity);
  for(int i=1;i<=samples;++i)
   for(auto& channel:data)channel[(size_t)((position-i+capacity)%capacity)]*=gains[gains.size()-i];
 }
 void scaleRecent(int samples,float gain) noexcept {
  if(capacity<=0)return; samples=juce::jmin(samples,capacity);
  for(int i=1;i<=samples;++i)
   for(auto& channel:data)channel[(size_t)((position-i+capacity)%capacity)]*=gain;
 }
 void copyRecent(const StereoDelay& source,int samples) noexcept {
  if(capacity<=0)return; samples=juce::jmin(samples,capacity);
  position=0;
  for(int i=1;i<=samples;++i)
   for(size_t ch=0;ch<2;++ch)
    data[ch][(size_t)(capacity-i)]=source.data[ch][(size_t)((source.position-i+source.capacity)%source.capacity)];
 }
 std::array<float,2> tick(std::array<float,2> x,int delay) noexcept {
  jassert(delay>=0 && delay<capacity);delay=juce::jlimit(0,capacity-1,delay);std::array<float,2> result{};int read=(position-delay+capacity)%capacity;
  for(size_t c=0;c<2;++c){data[c][(size_t)position]=x[c];result[c]=data[c][(size_t)read];}position=(position+1)%capacity;return result;
 }
private:int capacity=0,position=0;std::array<std::vector<float>,2> data;
};
