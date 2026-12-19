#pragma once
#include <JuceHeader.h>
// Fixed storage, independent channel histories, no heap work in process().
class Biquad {
public:
 void reset() { for(auto& s:z) s={0,0}; }
 void set(double sr, float frequency, float q, float db, int type) {
  double w=juce::MathConstants<double>::twoPi*juce::jlimit(5.0, sr*0.45, (double)frequency)/sr;
  double c=std::cos(w), s=std::sin(w), a=s/(2*juce::jmax(0.1f,q));
  double A=std::pow(10.0,db/40.0), b0,b1,b2,a0,a1,a2;
  if(type==0) { b0=(1+c)/2;b1=-(1+c);b2=b0;a0=1+a;a1=-2*c;a2=1-a; }
  else if(type==1) { b0=(1-c)/2;b1=1-c;b2=b0;a0=1+a;a1=-2*c;a2=1-a; }
  else if(type==2) { b0=1+a*A;b1=-2*c;b2=1-a*A;a0=1+a/A;a1=-2*c;a2=1-a/A; }
  else {
   double t=2*std::sqrt(A)*a;
   if(type==3) { b0=A*((A+1)-(A-1)*c+t);b1=2*A*((A-1)-(A+1)*c);b2=A*((A+1)-(A-1)*c-t);a0=(A+1)+(A-1)*c+t;a1=-2*((A-1)+(A+1)*c);a2=(A+1)+(A-1)*c-t; }
   else { b0=A*((A+1)+(A-1)*c+t);b1=-2*A*((A-1)+(A+1)*c);b2=A*((A+1)+(A-1)*c-t);a0=(A+1)-(A-1)*c+t;a1=2*((A-1)-(A+1)*c);a2=(A+1)-(A-1)*c-t; }
  }
  b={b0/a0,b1/a0,b2/a0,a1/a0,a2/a0};
 }
 float tick(int ch,float x) {
  auto& s=z[(size_t)ch];
  const double y=b[0]*x+s[0];
  const double next0=b[1]*x-b[3]*y+s[1],next1=b[2]*x-b[4]*y;
  if(!std::isfinite(y)||std::abs(y)>std::numeric_limits<float>::max()
     ||!std::isfinite(next0)||!std::isfinite(next1)){s={};return 0;}
  s={next0,next1};
  return (float)y;
 }
private:
 std::array<double,5> b{1,0,0,0,0}; std::array<std::array<double,2>,2> z{};
};
