#pragma once
#include "../PluginProcessor.h"

namespace studio {
inline bool on(PrimoPreNamAudioProcessor& p,const char* id){return p.apvts.getRawParameterValue(id)->load()>0.5f;}
inline bool sectionOn(PrimoPreNamAudioProcessor& p,int index){
 if(index==0)return !on(p,"pre_bypass");
 if(index==6)return true;
 if(on(p,"reference_ab"))return false;
 switch(index){case 1:return !on(p,"filter_bypass");case 2:return !on(p,"eq_bypass");case 3:return on(p,"dyn_enabled")||on(p,"gate_enabled");case 4:return !on(p,"console_bypass");case 5:return !on(p,"tape_bypass");default:return true;}
}
inline void lamp(juce::Graphics& g,juce::Point<float> c,bool powered,float radius=3.5f){
 const auto amber=juce::Colour(0xffffbf63);
 if(powered){g.setGradientFill({amber.withAlpha(0.26f),c.x,c.y,amber.withAlpha(0.0f),c.x+radius*4,c.y,true});g.fillEllipse(c.x-radius*4,c.y-radius*4,radius*8,radius*8);}
 g.setColour(juce::Colour(0xff090b0a));g.fillEllipse(c.x-radius-1,c.y-radius-1,radius*2+2,radius*2+2);
 g.setGradientFill({powered?juce::Colour(0xffffe9b4):juce::Colour(0xff524a38),c.x-radius,c.y-radius,powered?juce::Colour(0xffbb671d):juce::Colour(0xff24251f),c.x+radius,c.y+radius,false});g.fillEllipse(c.x-radius,c.y-radius,radius*2,radius*2);
}
// A fixed, native-resolution grain tile: correlated short brushed fibres plus
// independent micrograin. Never stretch a low-resolution texture over a panel.
inline const juce::Image& satinTexture(){
 static const juce::Image texture=[](){
  juce::Image result(juce::Image::ARGB,512,512,true);
  juce::Image::BitmapData pixels(result,juce::Image::BitmapData::writeOnly);
  juce::Random random(0x504d5341);
  for(int y=0;y<512;++y){
   float fibre=0;
   for(int x=0;x<512;++x){
    fibre=fibre*0.88f+(random.nextFloat()-0.5f)*0.12f;
    const float v=fibre*0.31f+(random.nextFloat()-0.5f)*0.055f;
    pixels.setPixelColour(x,y,(v>0?juce::Colours::white:juce::Colours::black).withAlpha(std::abs(v)));
   }
  }
  return result;
 }();return texture;
}
inline void satin(juce::Graphics& g,juce::Rectangle<float> r,float strength=1.0f){
 juce::Graphics::ScopedSaveState saved(g);
 juce::Path mask;mask.addRoundedRectangle(r,3);g.reduceClipRegion(mask);
 g.setTiledImageFill(satinTexture(),(int)r.getX(),(int)r.getY(),strength);g.fillRect(r);
}
inline void relief(juce::Graphics& g,juce::Rectangle<float> r,bool powered){
 // Overhead lamp, raised upper lip, dark lower edge and contact shadows.
 g.setGradientFill({juce::Colour(0xffffdfaa).withAlpha(powered?0.09f:0.025f),r.getX()+r.getWidth()*0.2f,r.getY(),juce::Colours::transparentBlack,r.getRight(),r.getBottom()*0.8f,false});g.fillRoundedRectangle(r.reduced(4),4);
 for(int i=0;i<7;++i){g.setColour(juce::Colours::black.withAlpha((7-i)*0.022f));g.drawRoundedRectangle(r.reduced((float)i+1),5,1);}
 g.setColour(juce::Colour(0xffffe8bc).withAlpha(powered?0.40f:0.10f));g.drawLine(r.getX()+9,r.getY()+4,r.getRight()-9,r.getY()+4,1);
 g.setColour(juce::Colours::black.withAlpha(0.8f));g.drawLine(r.getX()+7,r.getBottom()-3,r.getRight()-7,r.getBottom()-3,2);
}

class IRDisplay final:public juce::Component,public juce::SettableTooltipClient,private juce::Timer {
public:
 explicit IRDisplay(PrimoPreNamAudioProcessor& p):processor(p){setComponentID("ir-display");setInterceptsMouseClicks(true,false);refresh();startTimerHz(10);}
 ~IRDisplay() override{stopTimer();}
 bool isIlluminated() const{return lit;}
 juce::String displayedName() const{return name;}
 void refresh(){
  auto ir=processor.getIRInfo();const bool ready=ir.state==PrimoPreNamAudioProcessor::ModelState::ready;
  const bool powered=sectionOn(processor,5)&&on(processor,"ir_enabled")&&processor.apvts.getRawParameterValue("ir_mix")->load()>0;
  bool nextLit=ready&&powered;
  auto nextName=ir.path.isEmpty()?juce::String("NO IMPULSE LOADED"):juce::File(ir.path).getFileNameWithoutExtension();
  auto suffix=nextName.fromLastOccurrenceOf("__",false,false);if(nextName.contains("__")&&suffix.length()>=12&&suffix.containsOnly("0123456789abcdefABCDEF"))nextName=nextName.upToLastOccurrenceOf("__",false,false);
  auto nextStatus=ir.loading?juce::String("LOADING"):ready?(powered?juce::String("IR ACTIVE"):juce::String("STANDBY")):ir.state==PrimoPreNamAudioProcessor::ModelState::bypass?juce::String("EMPTY"):juce::String("CHECK IR");
  if(nextLit!=lit||nextName!=name||nextStatus!=state||ir.detail!=detail||ir.path!=filePath){filePath=ir.path;lit=nextLit;name=nextName;state=nextStatus;detail=ir.detail;setTooltipText();repaint();}
 }
 void paint(juce::Graphics& g) override{
  auto r=getLocalBounds().toFloat().reduced(1);
  for(int i=5;i>0;--i){g.setColour(juce::Colours::black.withAlpha(0.07f));g.fillRoundedRectangle(r.translated(1,(float)i).reduced(1),5);}
  g.setGradientFill({juce::Colour(0xff0b0d0d),r.getX(),r.getY(),juce::Colour(0xff8a8578),r.getRight(),r.getBottom(),false});g.fillRoundedRectangle(r,5);
  auto glass=r.reduced(4);g.setGradientFill({juce::Colour(lit?0xff242e25:0xff141a19),glass.getX(),glass.getY(),juce::Colour(0xff080d0c),glass.getRight(),glass.getBottom(),false});g.fillRoundedRectangle(glass,3);
  const auto light=juce::Colour(lit?0xffffda89:0xff87938b);const bool compact=getWidth()<240;
  auto label=[&](juce::String s,juce::Rectangle<int> area,float size,juce::Colour c){g.setColour(c);g.setFont(juce::Font(juce::FontOptions("Bahnschrift",size,juce::Font::plain)));g.drawFittedText(s,area,juce::Justification::centredLeft,1);};
  lamp(g,{(float)getWidth()-16,17},lit,2.5f);
  label(state,{13,8,getWidth()-40,18},compact?10.f:12.f,light);
  g.setColour(light.brighter(lit?0.12f:0));g.setFont(juce::Font(juce::FontOptions("Bahnschrift",compact?12.f:16.f,juce::Font::plain)));
  g.drawFittedText(name,{13,compact?29:29,getWidth()-26,compact?37:25},juce::Justification::centredLeft,compact?2:1,1.0f);
  auto parts=juce::StringArray::fromTokens(detail,"|","");parts.trim();
  auto metadata=parts.size()>=2?parts[0]+"  /  "+parts[1]:detail;
  if(!compact&&parts.size()>=3)metadata+="  /  "+parts[2];
  label(metadata,{13,compact?73:59,getWidth()-26,20},compact?10.5f:12.f,light.withAlpha(0.8f));
  g.setColour(juce::Colours::white.withAlpha(lit?0.07f:0.025f));juce::Path reflection;reflection.addQuadrilateral(glass.getX()+2,glass.getY()+2,glass.getRight()-2,glass.getY()+2,glass.getRight()*0.75f,glass.getY()+glass.getHeight()*0.4f,glass.getX()+2,glass.getY()+glass.getHeight()*0.24f);g.fillPath(reflection);
  g.setColour(juce::Colours::black.withAlpha(0.7f));g.drawRoundedRectangle(glass,3,1.5f);
 }
private:
 void setTooltipText(){setTooltip(filePath+"\n"+detail+"\n"+state);}
 void timerCallback() override{refresh();}
 PrimoPreNamAudioProcessor& processor;bool lit=false;juce::String name,state,detail,filePath;
};
}

