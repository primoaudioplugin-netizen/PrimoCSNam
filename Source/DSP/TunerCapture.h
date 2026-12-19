#pragma once
#include <JuceHeader.h>

class TunerCapture {
public:
 static constexpr int size=1536;
 struct Frame {std::array<float,size> samples{}; double rate=0;unsigned generation=0;};
 std::atomic<bool> enabled{false};

 void startSession(){++generation;enabled=true;}
 void prepare(double sampleRate){
  ++generation;
  stride=juce::jmax(1,juce::roundToInt(sampleRate/6000));
  rate=sampleRate/stride;
  const int taps=24*stride+1;
  coefficients.resize((size_t)taps);
  for(auto& channel:history)channel.resize((size_t)taps);
  double norm=0;
  const double cutoff=0.32/stride,pi=juce::MathConstants<double>::pi;
  for(int i=0;i<taps;++i){
   const int x=i-taps/2;
   const double angle=2*pi*i/(taps-1);
   const double window=0.42-0.5*std::cos(angle)+0.08*std::cos(2*angle);
   const double h=window*(x==0?2*cutoff:std::sin(2*pi*cutoff*x)/(pi*x));
   coefficients[(size_t)i]=(float)h;norm+=h;
  }
  for(auto& h:coefficients)h=(float)(h/norm);
  reset();
 }
 void push(const juce::AudioBuffer<float>& input,int channels){
  if(!enabled.load(std::memory_order_relaxed)){reset();return;}
  const auto session=generation.load();
  if(session!=audioGeneration){reset();audioGeneration=session;}
  for(int i=0;i<input.getNumSamples();++i){
   for(int c=0;c<channels;++c)history[(size_t)c][head]=input.getSample(c,i);
   if(++head==coefficients.size())head=0;
   if(filled<coefficients.size()){++filled;continue;}
   if(++phase<stride)continue;
   for(int c=0;c<channels;++c){
    float x=0;size_t k=0;
    for(size_t j=head;j<coefficients.size();++j)x+=history[(size_t)c][j]*coefficients[k++];
    for(size_t j=0;j<head;++j)x+=history[(size_t)c][j]*coefficients[k++];
    samples[(size_t)c][(size_t)position]=x;
    energy[(size_t)c]+=x*x;
   }
   phase=0;
   if(++position==size){
    const int channel=channels==2&&energy[1]>energy[0]?1:0;
    auto write=fifo.write(1);
    if(write.blockSize1)frames[(size_t)write.startIndex1]={samples[(size_t)channel],rate,session};
    position=0;energy={};
   }
  }
 }
 bool pop(Frame& frame){
  bool found=false;
  const int available=fifo.getNumReady();
  for(int i=0;i<available;++i){
   auto read=fifo.read(1);
   if(!read.blockSize1)break;
   const auto& next=frames[(size_t)read.startIndex1];
   if(next.generation==generation.load()){frame=next;found=true;}
  }
  return found && frame.generation==generation.load();
 }

 static float estimate(const Frame& frame){
  if(frame.rate<3000)return 0;
  double sum=0,power=0;
  for(float x:frame.samples){sum+=x;power+=x*x;}
  if(power/size-(sum/size)*(sum/size)<1e-7)return 0;
  const int low=juce::jmax(2,(int)(frame.rate/1250));
  const int high=juce::jmin(size/3,(int)(frame.rate/28));
  std::array<double,size/3+1> score{};
  double total=0;
  const int count=size-high;
  for(int lag=1;lag<=high;++lag){
   double difference=0;
   for(int i=0;i<count;++i){
    const double delta=frame.samples[(size_t)i]-frame.samples[(size_t)(i+lag)];
    difference+=delta*delta;
   }
   total+=difference;
   score[(size_t)lag]=total>0?difference*lag/total:1;
  }
  for(int lag=low;lag<high;++lag){
   if(score[(size_t)lag]>=0.15)continue;
   while(lag+1<high&&score[(size_t)(lag+1)]<score[(size_t)lag])++lag;
   const double a=score[(size_t)(lag-1)],b=score[(size_t)lag],c=score[(size_t)(lag+1)];
   const double curvature=a+c-2*b;
   const double offset=curvature>0?0.5*(a-c)/curvature:0;
   return (float)(frame.rate/(lag+offset));
  }
  return 0;
 }
private:
 void reset(){phase=position=0;head=filled=0;energy={};}
 juce::AbstractFifo fifo{3};
 std::array<Frame,3> frames{};
 std::array<std::array<float,size>,2> samples{};
 std::array<float,2> energy{};
 std::array<std::vector<float>,2> history;
 std::vector<float> coefficients;
 size_t head=0,filled=0;
 std::atomic<unsigned> generation{0};
 unsigned audioGeneration=0;
 double rate=0;
 int stride=1,phase=0,position=0;
};
