#include "OfficialPlaque.h"

#include "PluginEditor.h"

#include "DriveFinish.h"

#include "InsertPanel.h"

#include "LibraryPanel.h"

#include "EqIRPanel.h"

namespace {

constexpr int designWidth=1774, designHeight=886;

const juce::Colour cream(0xffeee6d7), ink(0xff171615), silver(0xffc1bcb0), blackCap(0xff464743);

constexpr int moduleX[]={40,242,438,635,1044,1248,1454};

constexpr int moduleWidth[]={198,193,193,406,200,202,281};

constexpr int loaderX[]={55,454,1060,1265,1265};

constexpr int loaderY[]={710,710,710,710,162};

constexpr float pi=juce::MathConstants<float>::pi;

juce::Font panelFont(float size,bool bold=false){

 return juce::Font(juce::FontOptions("Bahnschrift",size,bold?juce::Font::bold:juce::Font::plain));

}

void label(juce::Graphics& g,const juce::String& text,juce::Rectangle<int> area,float size,juce::Colour colour=cream,

           juce::Justification align=juce::Justification::centred,bool bold=false){

 g.setColour(colour);g.setFont(panelFont(size,bold));g.drawFittedText(text,area,align,1);

}

void bevel(juce::Graphics& g,juce::Rectangle<float> r,juce::Colour top,juce::Colour bottom,float radius){

 g.setGradientFill({top,r.getX(),r.getY(),bottom,r.getX(),r.getBottom(),false});g.fillRoundedRectangle(r,radius);

}

void screw(juce::Graphics& g,float x,float y,float angle){

 juce::Rectangle<float> r(x-9,y-9,18,18);

 g.setColour(juce::Colours::black.withAlpha(0.75f));g.fillEllipse(r.translated(0,1).expanded(1));

 bevel(g,r,juce::Colour(0xffd2c7b0),juce::Colour(0xff252321),9);

 juce::Path slot;slot.addRoundedRectangle(-6,-1.1f,12,2.2f,1);slot.addRoundedRectangle(-1.1f,-5.5f,2.2f,11,1);

 g.setColour(juce::Colour(0xff20201e));g.fillPath(slot,juce::AffineTransform::rotation(angle).translated(x,y));

}

float vuAngle(float vu){

 constexpr float marks[]={-20,-10,-7,-5,-3,-1,0,1,3};

 const float limited=juce::jlimit(-20.0f,3.0f,vu);

 for(int i=1;i<9;++i){

  if(limited<=marks[i])return juce::jmap(limited,marks[i-1],marks[i],-0.99f+(i-1)*0.2475f,-0.99f+i*0.2475f);

 }

 return 0.99f;

}

void drawMeter(juce::Graphics& g,juce::Rectangle<int> box,bool reduction,float reading,bool powered=true,int style=0){

 const auto r=box.toFloat();

 for(int i=9;i>0;--i){g.setColour(juce::Colours::black.withAlpha(0.055f));g.fillRoundedRectangle(r.translated(2,i*0.6f).expanded(i*0.45f),7);}

 const juce::Colour frameHi(style==0?0xff474944:style==1?0xffa18b62:0xffc2c6c0);

 const juce::Colour frameLo(style==0?0xff101411:style==1?0xff29271e:0xff4b5555);

 bevel(g,r,frameHi,frameLo,style==0?9.f:6.f);

 bevel(g,r.reduced(3),juce::Colour(0xff3a3930),juce::Colour(0xff080b0a),5);

 const auto glass=r.reduced(11);

 auto paper=powered?juce::Colour(style==0?0xffe9e2cb:style==1?0xfff0d69d:0xfff0f0e5):juce::Colour(0xff818779);

 auto edge=powered?juce::Colour(style==0?0xffb3aa91:style==1?0xffbb843d:0xffb8c1b9):juce::Colour(0xff354039);

 juce::ColourGradient backlight(paper,glass.getCentreX(),glass.getCentreY(),edge,glass.getX(),glass.getBottom(),true);

 backlight.addColour(0.80,powered?paper.darker(0.06f):juce::Colour(0xff667265));g.setGradientFill(backlight);g.fillRoundedRectangle(glass,3);

 const auto pivot=juce::Point<float>(glass.getCentreX(),glass.getBottom()+(style==1?10.f:style==2?-11.f:-3.f));

 const float arcHeight=style==1?0.87f:style==2?0.66f:0.78f;

 auto point=[&](float angle,float scale){return pivot+juce::Point<float>(std::sin(angle)*glass.getWidth()*0.47f*scale,-std::cos(angle)*glass.getHeight()*arcHeight*scale);};

 const auto angle=[&](float value){return reduction?0.99f-1.98f*juce::jlimit(0.0f,24.0f,value)/24:vuAngle(value);};

 const auto red=juce::Colour(powered?0xffa52e20:0xff44483d);

 {

  juce::Graphics::ScopedSaveState clip(g);g.reduceClipRegion(glass.toNearestInt());

  for(int i=0;i<100;++i){float a=-0.99f+1.98f*i/100.f,b=-0.99f+1.98f*(i+1)/100.f;g.setColour(!reduction&&a>=vuAngle(0)?red:ink);g.drawLine({point(a,0.94f),point(b,0.94f)},!reduction&&a>=vuAngle(0)?2.7f:0.8f);}

  for(int i=0;i<=48;++i){float a=-0.99f+1.98f*i/48.f;g.setColour(!reduction&&a>=vuAngle(0)?red:ink.withAlpha(0.85f));g.drawLine({point(a,0.86f),point(a,0.94f)},0.75f);}

  const auto mark=[&](int value){float a=angle((float)value);auto pos=point(a,1.16f);auto colour=!reduction&&value>0?red:ink;

   g.setColour(colour);g.drawLine({point(a,0.80f),point(a,0.95f)},1.2f);

   g.setFont(juce::Font(juce::FontOptions(style==2?"Bahnschrift":"Arial",12.f,style==1?juce::Font::bold:juce::Font::plain)));

   g.drawText((value>0&&!reduction?"+":"")+juce::String(value),juce::Rectangle<int>{(int)pos.x-13,(int)pos.y-8,26,16},juce::Justification::centred,false);

  };

  if(reduction)for(int v:{24,20,16,12,8,4,0})mark(v);else for(int v:{-20,-10,-7,-5,-3,-1,0,1,3})mark(v);

  label(g,reduction?"GR":"VU",{(int)glass.getCentreX()-30,(int)glass.getBottom()-37,60,23},21.f,ink,juce::Justification::centred,true);

  label(g,reduction?"GAIN REDUCTION":"OUTPUT LEVEL",{(int)glass.getCentreX()-65,(int)glass.getBottom()-17,130,11},8,ink.withAlpha(0.75f));

  auto tip=point(angle(reading),0.97f);g.setColour(juce::Colours::black.withAlpha(0.24f));g.drawLine({pivot.translated(2,2),tip.translated(2,2)},2.4f);

  const auto direction=(tip-pivot)/juce::jmax(1.f,tip.getDistanceFrom(pivot));const auto normal=juce::Point<float>(-direction.y,direction.x);

  juce::Path needle;needle.addTriangle(pivot+normal*1.2f,pivot-normal*1.2f,tip);g.setColour(style==2?juce::Colour(0xff243c47):juce::Colour(0xff22251f));g.fillPath(needle);

  g.setColour(juce::Colour(0xff292b24));g.fillEllipse(pivot.x-3.5f,pivot.y-3.5f,7,7);

  juce::Path reflection;reflection.addQuadrilateral(glass.getX()+2,glass.getY()+2,glass.getRight()-2,glass.getY()+2,glass.getRight()-20,glass.getY()+glass.getHeight()*0.30f,glass.getX()+2,glass.getY()+glass.getHeight()*0.14f);

  g.setColour(juce::Colours::white.withAlpha(powered?0.10f:0.035f));g.fillPath(reflection);

  for(int i=0;i<4;++i){g.setColour(juce::Colours::black.withAlpha(0.10f));g.drawRoundedRectangle(glass.reduced((float)i),3,1);}

 }

 g.setColour(juce::Colours::white.withAlpha(0.25f));g.drawHorizontalLine((int)glass.getY()+1,glass.getX()+4,glass.getRight()-4);

 if(style==2)for(float x:{r.getX()+5,r.getRight()-5})for(float y:{r.getY()+5,r.getBottom()-5}){g.setColour(juce::Colour(0xff38423e));g.fillEllipse(x-2,y-2,4,4);g.setColour(juce::Colour(0xffb8bcb1));g.drawLine(x-1,y,x+1,y,0.7f);}

 if(style==1){g.setColour(juce::Colour(0xffd8b976).withAlpha(0.5f));g.drawRoundedRectangle(r.reduced(1.5f),5,0.8f);}

}

void drawLadder(juce::Graphics& g,int x,float level){

 const auto r=juce::Rectangle<float>((float)x,302,30,354);

 bevel(g,r,juce::Colour(0xff101112),juce::Colour(0xff4d4b44),5);

 g.setColour(juce::Colour(0xff070808));g.fillRoundedRectangle(r.reduced(2),3);

 for(int i=0;i<42;++i){

  const float db=-60.0f+60.0f*i/41;const bool lit=level>=db;

  const auto c=i>=40?juce::Colour(0xffff6b3b):i>=34?juce::Colour(0xffffc528):juce::Colour(0xff8bff35);

  auto segment=juce::Rectangle<float>(r.getX()+6,r.getBottom()-14-i*(r.getHeight()-28)/41.0f,18,7.5f);

  bevel(g,segment,lit?c:juce::Colour(0xff363936),lit?c.darker(0.6f):juce::Colour(0xff1b1c1b),1);

 }

}

class LoudnessPanel final : public juce::Component,private juce::Timer {

public:

 explicit LoudnessPanel(PrimoPreNamAudioProcessor& p):processor(p){

  addAndMakeVisible(values);addAndMakeVisible(reset);

  values.setJustificationType(juce::Justification::centredLeft);

  reset.onClick=[this]{processor.resetLoudness();};

  setSize(290,159);timerCallback();startTimerHz(10);

 }

 void resized() override{

  auto bounds=getLocalBounds().reduced(12);

  reset.setBounds(bounds.removeFromBottom(28));values.setBounds(bounds);

 }

private:

 void timerCallback() override{

  const auto r=processor.getLoudness();

  const auto number=[](float v){return v<-999?juce::String("--"):juce::String(v,1);};

  values.setText("Momentary    "+number(r.momentary)+" LUFS\n"

                +"Short-term    "+number(r.shortTerm)+" LUFS\n"

                +"Integrated    "+number(r.integrated)+" LUFS\n"

                +"Loudness range    "+number(r.range)+" LU"+(r.rangeStable?"":" (provisional)"),

                juce::dontSendNotification);

 }

 PrimoPreNamAudioProcessor& processor;

 juce::Label values;

 juce::TextButton reset{"Reset loudness"};

};

class TunerPanel final : public juce::Component,private juce::Timer {

public:

 std::function<void()> onClose;
 explicit TunerPanel(PrimoPreNamAudioProcessor& processor)

     : capture(processor.getTuner()), referenceAttachment(processor.apvts, "tuner_a4", reference) {

  reference.setSliderStyle(juce::Slider::LinearHorizontal);

  reference.setTextBoxStyle(juce::Slider::TextBoxRight, false, 75, 24);

  reference.setTextValueSuffix(" Hz");

  reference.setName("A4 reference frequency");

  reference.setDoubleClickReturnValue(true, 440.0);

  addAndMakeVisible(reference);

  reference.setBounds(66, 284, 286, 26);

  TunerCapture::Frame frame;

  while(capture.pop(frame)){}

  capture.startSession();

  setSize(520,330);

  startTimerHz(20);

 }

 ~TunerPanel() override{stopTimer();capture.enabled.store(false);}

 void paint(juce::Graphics& g) override{

  g.fillAll(juce::Colour(0xff141518));

  bevel(g,{1,1,518,328},juce::Colour(0xff3a3f45),juce::Colour(0xff0c0e10),10);

  screw(g,20,20,0.5f);screw(g,500,20,0.8f);screw(g,20,310,0.3f);screw(g,500,310,0.7f);

  label(g,"CHROMATIC TUNER",{120,4,280,24},16,cream,juce::Justification::centred,true);

  {

   auto xb=juce::Rectangle<float>(486,8,26,26);

   g.setColour(juce::Colour(0xff101214));g.fillRoundedRectangle(xb,4);

   g.setColour(juce::Colour(0xff8b9096));g.drawRoundedRectangle(xb,4,1);

   g.setColour(cream);g.drawLine(xb.getX()+7,xb.getY()+7,xb.getRight()-7,xb.getBottom()-7,2.5f);g.drawLine(xb.getRight()-7,xb.getY()+7,xb.getX()+7,xb.getBottom()-7,2.5f);

  }

  const bool noSignal=frequency<=0;

  const bool inTune=!noSignal&&std::abs(cents)<=3&&!mutedCheck;

  const auto light=inTune?juce::Colour(0xffc6e7a7):juce::Colour(0xffffd28b);

  studio::lamp(g,{260,40},noSignal||mutedCheck,6.0f);

  label(g,"CHECK",{274,28,90,24},13,cream,juce::Justification::centredLeft,true);

  {

   juce::Path triL;triL.startNewSubPath({150,30});triL.lineTo({150,52});triL.lineTo({174,41});triL.closeSubPath();

   juce::Path triR;triR.startNewSubPath({370,30});triR.lineTo({370,52});triR.lineTo({346,41});triR.closeSubPath();

   const bool flatLit=!noSignal&&!mutedCheck&&cents<-3,sharpLit=!noSignal&&!mutedCheck&&cents>3;

   g.setColour(flatLit?juce::Colour(0xffffb84d):juce::Colour(0xff6b4a20).withAlpha(0.5f));g.fillPath(triL);

   g.setColour(sharpLit?juce::Colour(0xffffb84d):juce::Colour(0xff6b4a20).withAlpha(0.5f));g.fillPath(triR);

  }

  const juce::Point<float> pivot(260,246);

  const float cRange=juce::jlimit(-50.0f,50.0f,cents);

  const int litIdx=juce::roundToInt((cRange+50.0f)/100.0f*30.0f);

  for(int i=0;i<31;++i){

   const float c0=-50.0f+static_cast<float>(i)*(100.0f/30.0f);

   const float a0=c0*0.0185f-0.016f,a1=c0*0.0185f+0.016f;

   auto P=[&](float a,float r){return pivot+juce::Point<float>(std::sin(a)*r,-std::cos(a)*r);};

   juce::Path seg;seg.startNewSubPath(P(a0,190));seg.lineTo(P(a1,190));seg.lineTo(P(a1,168));seg.lineTo(P(a0,168));seg.closeSubPath();

   juce::Colour col(0xff24271f);

   if(!noSignal&&!mutedCheck){

    const int dist=std::abs(i-litIdx);

    const bool on=streamMode?((litIdx<=15&&i>=litIdx&&i<=15)||(litIdx>15&&i<=litIdx&&i>=15)):(dist<=4);

    if(on){

     if(dist==0)col=juce::Colour(0xff8dff9e);

     else if(dist==1)col=juce::Colour(0xff5ee88a);

     else if(dist==2)col=juce::Colour(0xffcfe84a);

     else if(dist==3)col=juce::Colour(0xfff2a93b);

     else col=juce::Colour(0xffe06a2e);

    }

   }

   g.setColour(col);g.fillPath(seg);

  }

  label(g,"-50",{58,150,40,18},12,cream);label(g,"+50",{422,150,40,18},12,cream);

  {

   auto win=juce::Rectangle<float>(208,150,104,80);

   g.setColour(juce::Colour(0xff0a0508));g.fillRoundedRectangle(win,6);

   g.setColour(juce::Colour(0xff8b9096));g.drawRoundedRectangle(win,6,1);

   g.setColour(juce::Colours::white.withAlpha(0.10f));g.drawRoundedRectangle(win.reduced(4),5,1);

   if(!noSignal&&!mutedCheck&&!note.isEmpty()){

    drawSevenSegment(g,note[0],win.reduced(18,10));

    if(note.contains("#"))label(g,"-#",{(int)(win.getRight()+4),(int)(win.getBottom()-22),26,18},12,juce::Colour(0xffff505a));

   }

  }

  auto drawBtn=[&](juce::Rectangle<float> r,const juce::String& txt,bool active){

   juce::Path btn;btn.startNewSubPath({r.getX()+6,r.getY()});btn.lineTo({r.getRight()-6,r.getY()});btn.lineTo({r.getRight()-16,r.getBottom()});btn.lineTo({r.getX()+16,r.getBottom()});btn.closeSubPath();

   g.setColour(juce::Colours::black.withAlpha(0.55f));{juce::Path q=btn;q.applyTransform(juce::AffineTransform::translation(0,2));g.fillPath(q);}

   g.setColour(active?juce::Colour(0xff2e2a22):juce::Colour(0xff17191c));g.fillPath(btn);

   g.setColour(juce::Colours::white.withAlpha(0.18f));g.drawLine(r.getX()+10,r.getY()+3,r.getRight()-10,r.getY()+3,1.5f);

   label(g,txt,r.toNearestInt(),11,active?juce::Colour(0xffffc16b):cream,juce::Justification::centred,true);

  };

  drawBtn({30,238,150,38},streamMode?"STREAM":"CENT",streamMode);

  drawBtn({340,238,150,38},"CHECK",mutedCheck);

  label(g,"PITCH",{232,246,56,20},11,cream,juce::Justification::centred,true);

  {

   juce::Path tDown;tDown.startNewSubPath({204,250});tDown.lineTo({204,266});tDown.lineTo({218,258});tDown.closeSubPath();

   juce::Path tUp;tUp.startNewSubPath({316,250});tUp.lineTo({316,266});tUp.lineTo({302,258});tUp.closeSubPath();

   g.setColour(cream);g.fillPath(tDown);g.fillPath(tUp);

   g.setColour(juce::Colour(0xff17191c));g.drawRoundedRectangle({192,238,36,38},4,1);g.drawRoundedRectangle({292,238,36,38},4,1);

  }

  label(g,"A4",{14,288,28,24},12,cream,juce::Justification::centred,true);

  label(g,"PRE INPUT",{392,288,116,24},12,cream,juce::Justification::centredLeft,true);

  studio::lamp(g,{382,300},frequency>0,4.0f);

 }

 void mouseDown(const juce::MouseEvent& e) override{

  const auto pt=e.getPosition();

  auto inside=[&](juce::Rectangle<int> r){return r.contains(pt);};

  if(inside({486,8,26,26})){if(onClose)onClose();return;}

  if(inside({30,238,150,38})){streamMode=!streamMode;repaint();return;}

  if(inside({340,238,150,38})){mutedCheck=!mutedCheck;repaint();return;}

  const auto range=reference.getRange();

  if(inside({192,238,36,38}))reference.setValue(juce::jlimit(range.getStart(),range.getEnd(),reference.getValue()-1.0),juce::sendNotification);

  else if(inside({292,238,36,38}))reference.setValue(juce::jlimit(range.getStart(),range.getEnd(),reference.getValue()+1.0),juce::sendNotification);

 }

 void drawSevenSegment(juce::Graphics& g,char letter,juce::Rectangle<float> area){

  const char* segs=nullptr;

  switch(letter){

   case 'A':segs="abcefg";break;case 'B':segs="cdefg";break;case 'C':segs="adef";break;

   case 'D':segs="bcdeg";break;case 'E':segs="adefg";break;case 'F':segs="aefg";break;case 'G':segs="acdef";break;

   default:return;

  }

  auto P=[&](float x,float y){return juce::Point<float>(area.getX()+x*area.getWidth(),area.getY()+y*area.getHeight());};

  const float w=std::max(3.0f,area.getWidth()*0.16f);

  const juce::Colour col(255,45,55);

  for(const char* s=segs;*s;++s){

   juce::Point<float> a,b;

   switch(*s){

    case 'a':a=P(0.12f,0.08f);b=P(0.88f,0.08f);break;

    case 'b':a=P(0.92f,0.12f);b=P(0.92f,0.44f);break;

    case 'c':a=P(0.92f,0.56f);b=P(0.92f,0.88f);break;

    case 'd':a=P(0.12f,0.92f);b=P(0.88f,0.92f);break;

    case 'e':a=P(0.08f,0.56f);b=P(0.08f,0.88f);break;

    case 'f':a=P(0.08f,0.12f);b=P(0.08f,0.44f);break;

    default:a=P(0.14f,0.50f);b=P(0.86f,0.50f);break;

   }

   g.setColour(col.withAlpha(0.35f));g.drawLine(juce::Line<float>(a,b),w*1.9f);

   g.setColour(col);g.drawLine(juce::Line<float>(a,b),w);

  }

 }

private:

 void timerCallback() override{

  TunerCapture::Frame frame;

  if(capture.pop(frame)){

   frequency=TunerCapture::estimate(frame);

   lastFrame=juce::Time::getMillisecondCounter();

  }

  if(juce::Time::getMillisecondCounter()-lastFrame>550)frequency=0;

  targetCents=0;

  if(frequency>0){

    const float midi=69+12*std::log2(frequency/static_cast<float>(reference.getValue()));

    const int nearest=juce::roundToInt(midi);

    targetCents=100*(midi-nearest);

    note=juce::MidiMessage::getMidiNoteName(nearest,true,true,4);

  }

 }

 void animate(double time){

  const auto elapsed=lastPresentation>0?juce::jlimit(0.0,0.1,time-lastPresentation):1.0/60;

  lastPresentation=time;

  cents+=static_cast<float>(1-std::exp(-elapsed/0.055))*(targetCents-cents);

  repaint();

 }

 TunerCapture& capture;

 juce::Slider reference;

 juce::AudioProcessorValueTreeState::SliderAttachment referenceAttachment;

 juce::String note;

 float frequency=0,cents=0,targetCents=0;bool streamMode=false,mutedCheck=false;

 juce::uint32 lastFrame=0;

 double lastPresentation=0;

 juce::VBlankAttachment presentation{this,[this](double time){animate(time);}};

};

}

MetalLook::MetalLook(){

 setColour(juce::TextButton::textColourOffId,cream);

 setColour(juce::Slider::textBoxTextColourId,cream);

 setColour(juce::Slider::textBoxOutlineColourId,juce::Colours::transparentBlack);

 knobSilverImg=juce::ImageCache::getFromMemory(PrimoSkin::knob_silver_png,PrimoSkin::knob_silver_pngSize);

 knobBlackImg=juce::ImageCache::getFromMemory(PrimoSkin::knob_black_png,PrimoSkin::knob_black_pngSize);

 knobBlueImg=juce::ImageCache::getFromMemory(PrimoSkin::knob_blue_png,PrimoSkin::knob_blue_pngSize);

 knobGoldImg=juce::ImageCache::getFromMemory(PrimoSkin::knob_gold_png,PrimoSkin::knob_gold_pngSize);

 knobRedImg=juce::ImageCache::getFromMemory(PrimoSkin::knob_red_png,PrimoSkin::knob_red_pngSize);

 setColour(juce::Slider::textBoxBackgroundColourId,juce::Colour(0xbb121214));

 setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff191b1c));

 setColour(juce::ComboBox::outlineColourId,juce::Colour(0xff837767));

}

juce::Font MetalLook::getTextButtonFont(juce::TextButton&,int height){

 return panelFont(juce::jlimit(12.0f,20.0f,height*0.54f));

}

void MetalLook::drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour&,bool hover,bool down){

 auto r=b.getLocalBounds().toFloat().reduced(1);r=r.withSizeKeepingCentre(r.getWidth(),juce::jmin(30.f,r.getHeight()));

 g.setColour(juce::Colours::black.withAlpha(0.45f));g.fillRoundedRectangle(r.translated(1,2),4);

 bevel(g,r,juce::Colour(0xff756d60),juce::Colour(0xff292624),4);

 bevel(g,r.reduced(2),juce::Colour(hover?0xff403b34u:0xff272521u),juce::Colour(down?0xff3d2f20u:0xff0d0e0fu),3);

 g.setColour(juce::Colour(0xffffdca1).withAlpha(hover?0.35f:0.18f));g.drawHorizontalLine((int)r.getY()+3,r.getX()+5,r.getRight()-5);

 if((bool)b.getProperties()["menu"]){

  const float x=r.getRight()-r.getHeight()*0.32f,y=r.getCentreY(),w=r.getHeight()*0.16f;

  juce::Path arrow;arrow.addTriangle(x-w,y-w/2,x+w,y-w/2,x,y+w/2);

  g.setColour(b.findColour(juce::TextButton::textColourOffId));g.fillPath(arrow);

 }

}

void MetalLook::drawToggleButton(juce::Graphics& g,juce::ToggleButton& b,bool hover,bool down){

 const auto id=b.getComponentID();

  if(id=="phase_flip"||id=="auto_gain"){

   const float sx=b.getWidth()/82.f,sy=b.getHeight()/112.f;juce::Graphics::ScopedSaveState state(g);g.addTransform(juce::AffineTransform::scale(sx,sy));

   const bool on=b.getToggleState();const bool standby=(bool)b.getProperties()["standby"];

   const auto text=(bool)b.getProperties()["lightPanel"]?ink:cream;label(g,b.getButtonText(),{0,0,82,22},14,text,juce::Justification::centred,true);

   bevel(g,{8,26,66,64},juce::Colour(0xff0c0e0f),juce::Colour(0xff3a3f3d),6);

   g.setColour(juce::Colour(0xff101314));g.fillRoundedRectangle({11,29,60,58},5);

   const auto cap=juce::Rectangle<float>(15,on?36:33,52,40);

   g.setColour(juce::Colours::black.withAlpha(0.55f));g.fillRoundedRectangle(cap.translated(1.5f,3.5f),5);

   bevel(g,cap,juce::Colour(0xffd8d2c2),juce::Colour(0xff4a453a),5);

   studio::satin(g,cap.reduced(2),0.85f);

   if(on&&!standby){g.setColour(juce::Colour(0xffffc16b).withAlpha(0.20f));g.fillRoundedRectangle(cap.reduced(2),4);}

   if(standby){g.setColour(juce::Colours::black.withAlpha(0.35f));g.fillRoundedRectangle(cap,5);}

   studio::lamp(g,{41,82},on&&!standby,3.5f);

   label(g,on?"ON":"OFF",{0,94,82,14},10,(on&&!standby)?text:text.withAlpha(0.45f),juce::Justification::centred,true);

   return;

  }

 if(id=="output_mono"){

  auto r=b.getLocalBounds().toFloat().reduced(1);const bool mono=b.getToggleState()||(bool)b.getProperties()["forcedMono"];

  bevel(g,r,juce::Colour(hover?0xff697873u:0xff4c5c58u),juce::Colour(0xff0b1111),3);

  const float radius=juce::jlimit(2.f,4.f,r.getHeight()*0.16f);

  studio::lamp(g,{r.getX()+radius*3,r.getCentreY()},true,radius);

  studio::lamp(g,{r.getX()+radius*6,r.getCentreY()},!mono,radius);

  label(g,mono?"MONO OUTPUT":"STEREO OUTPUT",r.withTrimmedLeft(radius*8).toNearestInt(),juce::jlimit(8.f,12.f,r.getHeight()*0.44f),cream);

  return;

 }

 const bool active=(b.getToggleState()!=(bool)b.getProperties()["invertLamp"])&&!(bool)b.getProperties()["standby"];

 const bool bypass=b.getButtonText().contains("BYPASS");

 auto r=b.getLocalBounds().toFloat().reduced(1);

 auto button=(bypass?r.removeFromTop(r.getHeight()*0.66f):r).withSizeKeepingCentre(bypass?juce::jmin(52.f,r.getWidth()*0.52f):r.getWidth(),bypass?25.f:r.getHeight());

 bevel(g,button.translated(0,2),juce::Colour(0xff171310),juce::Colour(0xff070706),4);

 bevel(g,button,juce::Colour(0xff737872),juce::Colour(0xff101615),3);

 bevel(g,button.reduced(3),active?juce::Colour(0xffffc16b):juce::Colour(hover?0xff747c77u:0xff515b56u),

       active?juce::Colour(0xff8e4a17):juce::Colour(0xff252525),3);

 studio::satin(g,button.reduced(3),0.65f);

 g.setColour(juce::Colours::white.withAlpha(0.24f));g.drawLine(button.getX()+5,button.getY()+3,button.getRight()-5,button.getY()+3,0.7f);

 if(active){g.setColour(juce::Colour(0xffffe0a0).withAlpha(0.15f));g.fillRoundedRectangle(button.reduced(3),2);}

 if(bypass)studio::lamp(g,{button.getCentreX(),button.getCentreY()},active,2.5f);

 if(down){g.setColour(juce::Colours::black.withAlpha(0.22f));g.fillRoundedRectangle(button.reduced(3),3);}

 label(g,b.getButtonText(),(bypass?r:button).toNearestInt(),juce::jmin(15.0f,b.getHeight()*(bypass?0.26f:0.45f)),

       (bypass&&(bool)b.getProperties()["lightPanel"])||(active&&!bypass)?ink:cream);

}

void MetalLook::drawComboBox(juce::Graphics& g,int w,int h,bool down,int,int,int,int,juce::ComboBox& box){

 auto r=juce::Rectangle<float>(1,1,(float)w-2,(float)h-2);

 bevel(g,r,juce::Colour(0xff8c7d61),juce::Colour(0xff272824),4);

 bevel(g,r.reduced(2),juce::Colour(down?0xff332b20:0xff18201f),juce::Colour(0xff090d0c),3);

 g.setColour(juce::Colour(0xffffdfa7).withAlpha(0.17f));g.drawHorizontalLine(3,5,(float)w-5);

 const float x=w-h*0.40f,y=h*0.52f;juce::Path arrow;arrow.addTriangle(x-4,y-2,x+4,y-2,x,y+3);

 g.setColour(box.isEnabled()?juce::Colour(0xffe8d2a7):juce::Colour(0xff747c72));g.fillPath(arrow);

}

void MetalLook::drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float position,float start,float end,juce::Slider& slider){

 const auto bounds=juce::Rectangle<float>((float)x,(float)y,(float)w,(float)h);

 const auto centre=bounds.getCentre();

 const float radius=juce::jmin(w,h)*0.40f;

 const auto r=bounds.withSizeKeepingCentre(radius*2,radius*2);

 const bool lit=!(bool)slider.getProperties()["standby"];

 const auto finish=slider.findColour(juce::Slider::rotarySliderFillColourId).withMultipliedSaturation(lit?1.0f:0.35f);

 const auto marks=(bool)slider.getProperties()["lightPanel"]?ink:cream;

 for(int i=7;i>0;--i){g.setColour(juce::Colours::black.withAlpha(0.035f));g.fillEllipse(r.translated(3+i*0.25f,4+i*0.5f).expanded(i*0.55f));}

 g.setColour(juce::Colour(0xff131818));g.fillEllipse(r.expanded(2));

 if(lit){g.setColour(juce::Colour(0xffffc879).withAlpha(0.10f));g.drawEllipse(r.expanded(3),3);}

 for(int i=0;i<=16;++i){

  const float a=start+(end-start)*i/16.0f;const auto unit=juce::Point<float>(std::sin(a),-std::cos(a));

  g.setColour(marks.withAlpha(i%4==0?1.0f:0.8f));

  g.drawLine({centre+unit*(radius+3),centre+unit*(radius+(i%4==0?11:8))},i%4==0?2.0f:1.3f);

 }

 // Moulded grip with machined inset. Coloured caps remain matte; aluminium

 // faces have a broad anisotropic reflection rather than visible radial wedges.

 const int gripStyle=(int)slider.getProperties()["profileGrip"];

 const bool coloured=finish.getSaturation()>0.30f||gripStyle==2||gripStyle==3;

 const bool dark=finish.getBrightness()<0.48f;

 const float angle=start+position*(end-start);

 // Photographic sprite body (Skin3D controls render): fixed baked lighting,

 // only the pointer rotates. Falls through to the procedural grip below

 // if the sprite assets are unavailable.

 {

  const juce::Image* body=nullptr;const float hue=finish.getHue();

  if(coloured){

   if(hue>0.50f&&hue<0.75f)body=&knobBlueImg;

   else if(hue>0.07f&&hue<0.20f)body=&knobGoldImg;

   else body=&knobRedImg;

  }else body=dark?&knobBlackImg:&knobSilverImg;

  if(body!=nullptr&&body->isValid()){

   const float bodySize=radius*2.0f*1.04f;

   juce::Graphics::ScopedSaveState clip(g);g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);

   g.drawImage(*body,centre.x-bodySize*0.5f,centre.y-bodySize*0.5f,bodySize,bodySize,0,0,body->getWidth(),body->getHeight());

   if(!lit){g.setColour(juce::Colours::black.withAlpha(0.35f));g.fillEllipse(r);}

   const float faceRadius=radius*0.92f;

   juce::Path pointer;pointer.addRoundedRectangle(-2.1f,-faceRadius+2,4.2f,faceRadius*0.53f,0.7f);

   const auto transform=juce::AffineTransform::rotation(angle).translated(centre.x,centre.y);

   g.setColour(juce::Colours::white.withAlpha(0.28f));g.strokePath(pointer,juce::PathStrokeType(1.1f),transform);

   const juce::Colour pointerCol=(coloured||dark)?cream:juce::Colour(0xff222826);

   g.setColour(pointerCol.withAlpha(lit?1.0f:0.55f));g.fillPath(pointer,transform);

   return;

  }

 }

 juce::Path grip;

 const int lobes=gripStyle==3?10:coloured?12:16;

 for(int i=0;i<lobes*12;++i){

  const float a=i*2*pi/(lobes*12),rr=radius*(0.97f+(gripStyle==1?0.0f:gripStyle==3?0.045f:0.025f)*std::cos(a*lobes));

  const auto pt=centre+juce::Point<float>(std::sin(a),-std::cos(a))*rr;

  if(i==0)grip.startNewSubPath(pt);else grip.lineTo(pt);

 }grip.closeSubPath();

 g.setGradientFill({juce::Colour(0xff656762),r.getX(),r.getY(),juce::Colour(0xff090d0e),r.getRight(),r.getBottom(),false});g.fillPath(grip);

 g.setColour(juce::Colour(0xff111515));g.strokePath(grip,juce::PathStrokeType(1.1f));

 auto disc=r.reduced(radius*(dark?0.22f:coloured?0.17f:0.13f));

 g.setColour(juce::Colours::black.withAlpha(0.8f));g.fillEllipse(disc.expanded(1.4f).translated(0,1));

 const auto metal=coloured?finish:juce::Colour(dark?0xffa7aaa5:0xffc6cbc7);

 {

  juce::Graphics::ScopedSaveState clip(g);juce::Path circle;circle.addEllipse(disc);g.reduceClipRegion(circle);

  g.setColour(metal);g.fillEllipse(disc);

  if(!coloured){

   for(int i=0;i<360;++i){

    const float a=i*2*pi/360,b=(i+1.6f)*2*pi/360;

    const float reflect=0.25f*std::cos(2*a+0.9f)+0.08f*std::sin(a-0.5f);

    g.setColour(reflect>0?metal.brighter(reflect):metal.darker(-reflect));

    juce::Path ray;ray.addTriangle(centre,centre+juce::Point<float>(std::cos(a),std::sin(a))*radius,centre+juce::Point<float>(std::cos(b),std::sin(b))*radius);g.fillPath(ray);

   }

  }

  g.setGradientFill({juce::Colours::white.withAlpha(coloured?0.19f:0.12f),disc.getX(),disc.getY(),juce::Colours::black.withAlpha(coloured?0.26f:0.10f),disc.getRight(),disc.getBottom(),false});g.fillEllipse(disc);

  studio::satin(g,disc,coloured?0.65f:0.85f);

  for(float rr=disc.getWidth()*0.31f;rr<disc.getWidth()*0.49f;rr+=1.4f){g.setColour(juce::Colours::black.withAlpha(coloured?0.015f:0.035f));g.drawEllipse(disc.withSizeKeepingCentre(rr*2,rr*2),0.45f);}

 }

 g.setColour(juce::Colours::white.withAlpha(0.36f));juce::Path lip;lip.addCentredArc(centre.x,centre.y,disc.getWidth()/2,disc.getHeight()/2,0,4.0f,6.3f,true);g.strokePath(lip,juce::PathStrokeType(0.85f));

 const float faceRadius=disc.getWidth()*0.5f;

 juce::Path pointer;pointer.addRoundedRectangle(-2.1f,-faceRadius+2,4.2f,faceRadius*0.53f,0.7f);

 const auto transform=juce::AffineTransform::rotation(angle).translated(centre.x,centre.y);

 g.setColour(juce::Colours::white.withAlpha(0.28f));g.strokePath(pointer,juce::PathStrokeType(1.1f),transform);

 g.setColour(coloured?cream:juce::Colour(0xff222826));g.fillPath(pointer,transform);

 if(!lit){g.setColour(juce::Colours::black.withAlpha(0.12f));g.fillPath(grip);}

}

int MetalLook::getSliderThumbRadius(juce::Slider& s){

 return s.getSliderStyle()==juce::Slider::LinearVertical?juce::roundToInt(s.getWidth()*0.19f):juce::LookAndFeel_V4::getSliderThumbRadius(s);

}

void MetalLook::drawLinearSlider(juce::Graphics& g,int x,int y,int w,int h,float position,float minimum,float maximum,juce::Slider::SliderStyle style,juce::Slider& slider){

 if(style==juce::Slider::LinearHorizontal){
  const float cy=y+h*0.5f;
  auto track=juce::Rectangle<float>(x+6,cy-3,w-12,6);
  bevel(g,track,juce::Colour(0xff111211),juce::Colour(0xff64625a),3);
  g.setColour(juce::Colour(0xff09090a));g.fillRoundedRectangle(track,3);
  const float filled=std::max(track.getX(),std::min(track.getRight(),position));
  g.setColour(juce::Colour(0xfff59e0b).withAlpha(0.85f));g.fillRoundedRectangle({track.getX(),track.getY(),filled-track.getX(),track.getHeight()},3);
  const float tr=juce::jmin(9.0f,h*0.32f);
  auto thumb=juce::Rectangle<float>(position-tr,cy-tr,tr*2,tr*2);
  bevel(g,thumb,juce::Colour(0xffe8ddc3),juce::Colour(0xff635e55),tr*0.5f);
  g.setColour(ink);g.drawLine(position,cy-tr*0.6f,position,cy+tr*0.6f,1.5f);
  return;
 }
 if(style!=juce::Slider::LinearVertical){juce::LookAndFeel_V4::drawLinearSlider(g,x,y,w,h,position,minimum,maximum,style,slider);return;}

 const float cx=x+w*0.55f,top=(float)y,bottom=(float)(y+h);

 auto track=juce::Rectangle<float>(cx-5,top,10,bottom-top);

 bevel(g,track.expanded(1),juce::Colour(0xff111211),juce::Colour(0xff64625a),5);

 g.setColour(juce::Colour(0xff09090a));g.fillRoundedRectangle(track,5);

 for(int db=-24;db<=24;db+=2){

  const float yy=slider.getPositionOfValue((double)db);const bool major=db%6==0;

  g.setColour(cream.withAlpha(major?1.0f:0.49f));

  g.drawLine(cx-w*0.29f,yy,cx-w*(major?0.15f:0.21f),yy,db==0?2.0f:1.0f);

  g.drawLine(cx+w*(major?0.15f:0.21f),yy,cx+w*0.29f,yy,db==0?2.0f:1.0f);

  if(major)label(g,(db>0?"+":"")+juce::String(db),{x,(int)yy-7,(int)(w*0.22f),14},juce::jmin(13.0f,w*0.12f),cream,juce::Justification::centredRight);

 }

 const auto cap=juce::Rectangle<float>(cx-w*0.16f,position-w*0.22f,w*0.32f,w*0.44f);

 for(int layer=6;layer>0;--layer){g.setColour(juce::Colours::black.withAlpha(0.06f));g.fillRoundedRectangle(cap.translated(2,(float)layer).expanded(layer*0.6f),3);}

 bevel(g,cap.translated(2,3).expanded(1),juce::Colour(0xff10100f),juce::Colours::black,3);

 bevel(g,cap,juce::Colour(0xffe8ddc3),juce::Colour(0xff635e55),3);

 for(int i=-5;i<=5;++i){

  const float yy=position+i*cap.getHeight()/13;

  g.setColour(ink);g.drawLine(cap.getX()+2,yy,cap.getRight()-2,yy,i==0?1.6f:0.9f);

  g.setColour(cream.withAlpha(0.85f));g.drawLine(cap.getX()+2,yy+1,cap.getRight()-2,yy+1,0.9f);

 }

}

PrimoPreNamAudioProcessorEditor::PrimoPreNamAudioProcessorEditor(PrimoPreNamAudioProcessor& p):AudioProcessorEditor(&p),processor(p){

 setLookAndFeel(&look);

 setResizable(true,true);setResizeLimits(1064,532,1774,886);

 getConstrainer()->setFixedAspectRatio((double)designWidth/designHeight);

 knob("input_gain","INPUT GAIN",{69,163,140,156},juce::Colour(0xff8c2522));

 toggle("phase_flip","POLARITY",{55,389,82,112});

 toggle("auto_gain","AUTO",{144,389,82,112});

 knob("hpfFreq","HPF",{269,163,140,153},silver);

 knob("lpfFreq","LPF",{269,432,140,153},silver);

 knob("highGain","HIGH",{483,143,102,114},blackCap);

 knob("midGain","MID",{483,283,102,114},juce::Colour(0xff205578));

 knob("lowGain","LOW",{483,423,102,114},blackCap);

 knob("carver_dynamic","CARVER",{490,563,88,102},silver);

 knob("dyn_threshold","THRESH",{659,322,106,73},blackCap);

 knob("dyn_ratio","RATIO",{785,322,106,73},blackCap);

 knob("dyn_attack","ATTACK",{911,322,106,73},blackCap);

 knob("dyn_release","RELEASE",{659,430,106,73},blackCap);

 knob("dyn_knee","KNEE",{785,430,106,73},blackCap);

 knob("dyn_makeup","MAKEUP",{911,430,106,73},blackCap);

 knob("dyn_mix","MIX",{663,538,94,59},blackCap);

 toggle("dyn_sc_ext","INT / EXT",{903,549,108,27});

 knob("dyn_sc_hpf","SC HPF",{787,538,94,59},silver);

 knob("drive_amount","SAT",{1091,139,112,101},silver);

 knob("trim","IN TRIM",{1103,273,88,83},silver);

 knob("match","OUT TRIM",{1103,384,88,82},silver);

 knob("mix","MIX",{1110,494,74,76},silver);

 knob("warm","WARM",{1110,598,74,73},silver);

 knob("ir_mix","IR MIX",{1290,305,118,110},silver);

 knob("ir_gain","IR GAIN",{1290,437,118,135},silver);

 toggle("ir_enabled","IR ON",{1300,610,96,28});

 toggle("drive_type","ASYM",{1251,850,87,28});

 toggle("drive_legacy","LEGACY SAT",{937,850,112,28});

 toggles.back().control->setTooltip("Use the original saturation curve. Enabled when restoring pre-1.1 sessions.");

 toggle("reference_ab","DRY A/B",{1352,850,118,28});

 toggles.back().control->setTooltip("Listen to latency-aligned input. Set the reference level in EQ / IR.");

 knob("gate_threshold","THRESH",{659,666,106,79},blackCap);

 knob("gate_hold","HOLD ms",{785,666,106,79},blackCap);

 knob("gate_release","REL ms",{911,666,106,79},blackCap);

 toggle("gate_enabled","GATE",{932,613,80,25});

 knobs.back().control->setTooltip("Gate: 2 ms opening, 3 dB hysteresis, 80 dB maximum attenuation. Hold and release in milliseconds.");

 knob("limiter_ceiling","CEIL",{1618,728,52,72},silver);

 knob("limiter_release","REL",{1680,728,52,72},silver);

 toggle("output_mono","OUTPUT MODE",{1498,850,236,28});

 toggles.back().control->setTooltip("MONO = (L + R) / 2 sui due canali. Transizione morbida; non cambia la configurazione della scheda audio. In un bus mono resta mono.");

 toggle("limiter_enabled","LIMIT",{1630,675,85,25});

 toggles.back().control->setTooltip("Stereo-linked output limiter. MODE selects sample peak or oversampled limiting at the next audio activation.");

 knob("output_gain","",{1480,274,136,535},silver);

 knobs.back().control->setSliderStyle(juce::Slider::LinearVertical);

 toggle("pre_bypass","BYPASS",{84,765,112,58});

 toggle("filter_bypass","BYPASS",{283,765,112,58});

 toggle("eq_bypass","BYPASS",{477,765,112,58});

 toggle("dyn_enabled","COMP BYPASS",{774,765,128,58},true);

 toggle("console_bypass","BYPASS",{1090,765,112,58});

 toggle("tape_bypass","BYPASS",{1293,765,112,58});

 for(int i=0;i<(int)loaders.size();++i){

  auto& button=loaders[(size_t)i];button.getProperties().set("menu",true);

  button.setColour(juce::TextButton::textColourOffId,juce::Colour(0xffffd896));

  addAndMakeVisible(button);button.onClick=[this,i]{openLoaderMenu(i);};

 }

 irDisplay=std::make_unique<studio::IRDisplay>(processor);addAndMakeVisible(*irDisplay);

 doubleCabWarning.setComponentID("double-cab-warning");
 doubleCabWarning.setText("POSSIBLE DOUBLE CABINET\ncheck the NAM capture",juce::dontSendNotification);
 doubleCabWarning.setJustificationType(juce::Justification::centred);
 doubleCabWarning.setFont(juce::Font(juce::FontOptions("Bahnschrift",12,juce::Font::bold)));
 doubleCabWarning.setColour(juce::Label::textColourId,juce::Colour(0xffff9a7a));
 doubleCabWarning.setTooltip("The Amp-slot NAM name/metadata suggests a cabinet is already baked into the capture (amp+cab/combo). Running an IR as well would stack a second cabinet. This is a warning only; a head-only capture with an IR is fine.");
 doubleCabWarning.setInterceptsMouseClicks(false,false);
 addAndMakeVisible(doubleCabWarning);doubleCabWarning.setVisible(false);

 for(auto* b:{&save,&load,&factory,&libraryButton,&eqIRButton,&ioSettings,&clearClip,&tunerButton,&loudnessButton})addAndMakeVisible(*b);

 factory.getProperties().set("menu",true);

 factory.onClick=[this]{openPresetMenu();};load.onClick=[this]{choose(-1);};

 save.onClick=[this]{

  juce::PopupMenu menu;

  const juce::StringArray categories{"Voce","Drum","Bass","Guitar","Keys-Synth","Bus Voce","Bus Drum","Bus Bass","Bus Guitar","Bus Keys-Synth","Mixbus","Master","Mastering"};

  juce::PopupMenu portable;

  for(int i=0;i<categories.size();++i){

   menu.addItem(i+1,categories[i]);

   portable.addItem(i+1+categories.size(),categories[i]);

  }

  menu.addSubMenu("Preset portabile (NAM / IR inclusi)",portable);

  juce::Component::SafePointer<PrimoPreNamAudioProcessorEditor> safe(this);

  menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&save),[safe,categories](int id){

   if(safe&&id>0){

    safe->saveCategory=categories[(id-1)%categories.size()];

    safe->choose(-1,true,id>categories.size());

   }

  });

 };

 libraryButton.onClick=[this]{openLibrary();};eqIRButton.onClick=[this]{openEqIR();};

 ioSettings.onClick=[this]{openInsertSettings();};clearClip.onClick=[this]{processor.clearClip();};loudnessButton.onClick=[this]{

  juce::CallOutBox::launchAsynchronously(std::make_unique<LoudnessPanel>(processor),loudnessButton.getBounds(),this);

 };

 if(processor.wrapperType==juce::AudioProcessor::wrapperType_Standalone){

  addAndMakeVisible(fullscreen);

  fullscreen.setComponentID("standalone_fullscreen");

  fullscreen.setTooltip("Full Screen (F11). Esc to exit.");

  fullscreen.onClick=[this]{

   if(auto* w=findParentComponentOfClass<juce::ResizableWindow>())w->setFullScreen(!w->isFullScreen());

  };

 }

 tunerButton.onClick=[this]{

  if(tunerPanel){tunerPanel.reset();return;}

  tunerPanel=std::make_unique<TunerPanel>(processor);

  addAndMakeVisible(*tunerPanel);

  static_cast<TunerPanel*>(tunerPanel.get())->onClose=[this]{tunerPanel.reset();};

  resized();

 };

 addAndMakeVisible(limiterOptions);

 limiterOptions.onClick=[this]{

  juce::PopupMenu menu;

  menu.addSectionHeader("Next audio activation");

  const juce::StringArray modes{"Sample peak","True peak 4x","True peak 8x"};

  const auto mode=juce::roundToInt(processor.apvts.getRawParameterValue("limiter_quality")->load());

  for(int i=0;i<modes.size();++i)menu.addItem(i+1,modes[i],true,mode==i);

  juce::PopupMenu times;

  const float selected=processor.apvts.getRawParameterValue("limiter_lookahead")->load();

  for(int ms=1;ms<=10;++ms)times.addItem(ms+10,juce::String(ms)+" ms",true,selected==(float)ms);

  menu.addSubMenu("Lookahead",times);

  juce::Component::SafePointer<PrimoPreNamAudioProcessorEditor> safe(this);

  menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&limiterOptions),[safe](int id){

   if(!safe||id==0)return;

   auto* param=safe->processor.apvts.getParameter(id<10?"limiter_quality":"limiter_lookahead");

   param->beginChangeGesture();

   param->setValueNotifyingHost(param->convertTo0to1((float)(id<10?id-1:id-10)));

   param->endChangeGesture();

  });

 };

 quality.addItemList({"Drive: Auto FIR","Drive: 2x FIR","Drive: 4x FIR"},1);

 quality.setTooltip("Drive oversampling. Auto FIR (formerly Native) always oversamples: 4x up to 48 kHz, 2x above. The unfiltered path is retired. Use Fixed Drive latency for changes during playback.");

 addAndMakeVisible(quality);

 qualityAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(processor.apvts,"drive_quality",quality);

 fixedDriveLatency.setTooltip("Applies when the host reinitializes audio. Adds fixed FIR latency and enables a smooth manual quality change.");

 addAndMakeVisible(fixedDriveLatency);

 fixedDriveLatencyAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(processor.apvts,"drive_fixed_latency",fixedDriveLatency);

 addAndMakeVisible(status);status.setColour(juce::Label::textColourId,cream.withAlpha(0.76f));

 drawFaceplate();

 setSize(1440,719);timerCallback();startTimerHz(15);

#if JUCE_LINUX

 // Headless hosts (CI without an X display) have no displays to attach to;
 // attaching a GL context there aborts inside JUCE's X11 peer creation.
 if(!juce::Desktop::getInstance().getDisplays().displays.isEmpty()){
  linuxRenderer.setComponentPaintingEnabled(true);
  linuxRenderer.attachTo(*this);
 }

#endif

}

PrimoPreNamAudioProcessorEditor::~PrimoPreNamAudioProcessorEditor(){

#if JUCE_LINUX

 linuxRenderer.detach();

#endif

 stopTimer();tunerPanel.reset();if(libraryWindow)delete libraryWindow.getComponent();if(eqIRWindow)delete eqIRWindow.getComponent();

 chooser.reset();setLookAndFeel(nullptr);

}

void PrimoPreNamAudioProcessorEditor::knob(const char* id,const char* text,juce::Rectangle<int> bounds,juce::Colour colour){

 Knob k;

 k.control=std::make_unique<juce::Slider>();k.bounds=bounds;k.label=text;k.baseColour=colour;

 auto& slider=*k.control;

 const bool light=(bounds.getX()>635&&bounds.getX()<1044)||(bounds.getX()>1248&&bounds.getX()<1454);

 slider.getProperties().set("lightPanel",light);

 if(juce::String(id)=="drive_amount")slider.setTooltip("Native saturation added after the NAM. Leave at zero to hear the AMP capture alone.");

 if(juce::String(id)=="trim")slider.setTooltip("Level sent to the NAM: changes how hard the capture is driven, not the position of the original hardware controls.");

 slider.setName(*text?text:"Output gain");slider.setComponentID(id);

 slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);

 slider.setRotaryParameters(juce::MathConstants<float>::pi*1.22f,juce::MathConstants<float>::pi*2.78f,true);

 slider.setColour(juce::Slider::rotarySliderFillColourId,colour);

 addAndMakeVisible(slider);

 k.attachment=std::make_unique<SA>(processor.apvts,id,slider);

 knobs.push_back(std::move(k));

}

void PrimoPreNamAudioProcessorEditor::toggle(const char* id,const char* text,juce::Rectangle<int> bounds,bool invertLamp){

 Toggle t;

 t.control=std::make_unique<juce::ToggleButton>(text);t.control->setComponentID(id);t.bounds=bounds;

 t.control->getProperties().set("lightPanel",(bounds.getX()>635&&bounds.getX()<1044)||(bounds.getX()>1248&&bounds.getX()<1454));

 t.control->getProperties().set("invertLamp",invertLamp);

 if(juce::String(id)=="dyn_sc_ext")t.control->setTooltip("Off: internal detector. On: external bus when enabled; otherwise internal.");

 addAndMakeVisible(*t.control);

 t.attachment=std::make_unique<BA>(processor.apvts,id,*t.control);

 toggles.push_back(std::move(t));

}

void PrimoPreNamAudioProcessorEditor::resized(){

 for(int i=0;i<6;++i){auto& handle=dragHandles[i];if(handle.getParentComponent()!=this){handle.setComponentID("drag-section-"+juce::String(i));handle.addMouseListener(this,false);handle.setMouseCursor(juce::MouseCursor::DraggingHandCursor);addAndMakeVisible(handle);}handle.setBounds(sectionHeaderBounds(i));handle.toFront(false);}

 const auto transform=juce::AffineTransform::scale(getWidth()/(float)designWidth,getHeight()/(float)designHeight);

 auto scale=[&](juce::Rectangle<int> r){return r.toFloat().transformedBy(transform).toNearestInt();};

 for(auto& k:knobs){

  auto b=scale(relocate(k.bounds));k.control->setBounds(b);

  k.control->setTextBoxStyle(juce::Slider::TextBoxBelow,false,juce::jmin(72,b.getWidth()-2),juce::jlimit(13,21,b.getHeight()/5));

 }

 for(auto& t:toggles)t.control->setBounds(scale(relocate(t.bounds)));

 for(int i=0;i<(int)loaders.size();++i)loaders[(size_t)i].setBounds(scale(relocate({loaderX[i],i==4?237:loaderY[i]+4,167,30})));

 if(irDisplay)irDisplay->setBounds(scale(relocate({1265,128,167,102})));

 doubleCabWarning.setBounds(scale(relocate({1265,645,167,34})));

 fullscreen.setBounds(scale({476,9,104,38}));

 tunerButton.setBounds(scale({359,9,113,38}));

 if(tunerPanel){tunerPanel->setTopLeftPosition(tunerButton.getX(),tunerButton.getBottom()+5);tunerPanel->toFront(false);}

 factory.setBounds(scale({584,9,265,38}));save.setBounds(scale({860,9,57,38}));load.setBounds(scale({924,9,57,38}));

 libraryButton.setBounds(scale({1016,9,243,38}));ioSettings.setBounds(scale({1284,9,142,38}));eqIRButton.setBounds(scale({1439,9,98,38}));

 limiterOptions.setBounds(scale({1618,701,114,25}));

 quality.setBounds(scale({1060,850,176,28}));fixedDriveLatency.setBounds(scale({1254,850,220,28}));clearClip.setBounds(scale({1620,808,93,24}));loudnessButton.setBounds(scale({1618,850,114,28}));

 status.setBounds(scale({46,851,970,28}));

}

juce::Rectangle<int> PrimoPreNamAudioProcessorEditor::relocate(juce::Rectangle<int> r)const{

 if(r.getY()<56||r.getY()>=844)return r;

 int section=0;for(int i=1;i<7;++i)if(r.getX()>=moduleX[i])section=i;

 return r.translated(sectionX[(size_t)section]-moduleX[section],0);

}

void PrimoPreNamAudioProcessorEditor::updateSectionPositions(){

 visualOrder=processor.getSectionOrder();float x=40;

 for(int section:visualOrder){sectionX[(size_t)section]=juce::roundToInt(x);x+=moduleWidth[section]+3.5f;}

 if(visualOrder==PrimoPreNamAudioProcessor::SectionOrder{0,1,2,3,4,5})for(int i=0;i<6;++i)sectionX[(size_t)i]=moduleX[i];

 resized();repaint();

}

juce::Rectangle<int> PrimoPreNamAudioProcessorEditor::sectionHeaderBounds(int section)const{

 if(section<0||section>5)return {};

 return juce::Rectangle<float>((float)sectionX[(size_t)section]+24,62,(float)moduleWidth[section]-48,45).transformedBy(juce::AffineTransform::scale(getWidth()/(float)designWidth,getHeight()/(float)designHeight)).toNearestInt();

}

void PrimoPreNamAudioProcessorEditor::mouseDown(const juce::MouseEvent& e){

 draggingSection=-1;for(int i=0;i<6;++i)if(sectionHeaderBounds(i).contains(e.getEventRelativeTo(this).getPosition()))draggingSection=i;dropSection=draggingSection;

 if(draggingSection>=0){setMouseCursor(juce::MouseCursor::DraggingHandCursor);repaint();}

}

void PrimoPreNamAudioProcessorEditor::mouseDrag(const juce::MouseEvent& e){

 if(draggingSection<0)return;const float x=e.getEventRelativeTo(this).position.x*designWidth/getWidth();

 for(int i=0;i<6;++i)if(x>=sectionX[(size_t)i]&&x<sectionX[(size_t)i]+moduleWidth[i])dropSection=i;

 repaint();

}

void PrimoPreNamAudioProcessorEditor::mouseUp(const juce::MouseEvent& e){

 if(draggingSection>=0&&dropSection>=0&&dropSection!=draggingSection&&getLocalBounds().contains(e.getEventRelativeTo(this).getPosition())){

  auto order=visualOrder;auto from=std::find(order.begin(),order.end(),draggingSection),to=std::find(order.begin(),order.end(),dropSection);

  if(from<to)std::rotate(from,from+1,to+1);else std::rotate(to,from,from+1);

  processor.setSectionOrder(order);updateSectionPositions();

 }

 draggingSection=dropSection=-1;setMouseCursor(juce::MouseCursor::NormalCursor);repaint();

}

juce::Rectangle<int> PrimoPreNamAudioProcessorEditor::outputFaderBounds() const{return knobs.back().control->getBounds();}

bool PrimoPreNamAudioProcessorEditor::sectionIsLight(int section) const{

 if(section==3)return true;

 const int slot=section==0?0:section==2?1:section==4?2:section==5?3:-1;

 return slot>=0&&appearances[(size_t)slot].light();

}

void PrimoPreNamAudioProcessorEditor::applyProfileControls(){

 for(auto& k:knobs){int section=0;for(int i=1;i<7;++i)if(k.bounds.getX()>=moduleX[i])section=i;

  const int slot=section==0?0:section==2?1:section==4?2:section==5?3:-1;

  k.control->getProperties().set("lightPanel",sectionIsLight(section));

  if(slot>=0){auto& a=appearances[(size_t)slot];k.control->getProperties().set("profileGrip",finishPaths[(size_t)slot].isEmpty()?0:a.grip);k.control->setColour(juce::Slider::rotarySliderFillColourId,finishPaths[(size_t)slot].isEmpty()?k.baseColour:a.knob);}

  k.control->repaint();

 }

 for(auto& t:toggles){int section=0;for(int i=1;i<7;++i)if(t.bounds.getX()>=moduleX[i])section=i;t.control->getProperties().set("lightPanel",sectionIsLight(section));t.control->repaint();}

}

void PrimoPreNamAudioProcessorEditor::drawFaceplate(){

 faceplate=juce::Image(juce::Image::RGB,designWidth*faceplateScale,designHeight*faceplateScale,true);

 juce::Graphics g(faceplate);

 g.addTransform(juce::AffineTransform::scale(static_cast<float>(faceplateScale)));

 bevel(g,{0,0,designWidth,designHeight},juce::Colour(0xffdcb469),juce::Colour(0xff8a6428),12);

 bevel(g,{5,5,1764,876},juce::Colour(0xffc49a4a),juce::Colour(0xff5a4318),9);

 studio::satin(g,{8,8,1758,870},1.4f);

 g.setColour(juce::Colour(0xffffd98a).withAlpha(0.45f));g.drawRoundedRectangle({3,3,1768,880},10,1);

 g.setColour(juce::Colours::black.withAlpha(0.75f));g.drawRoundedRectangle({9,9,1756,868},7,2);

 for(float x:{21.f,1753.f}){bevel(g,{x-8,58,16,783},juce::Colour(0xff434e4c),juce::Colour(0xff192222),6);screw(g,x,230,0.35f);screw(g,x,655,-0.35f);}

 g.setColour(juce::Colour(0xff555451));g.drawRoundedRectangle({1,1,1772,884},4,1);

 studio::relief(g,{0,0,1774,886},true);

 g.setColour(juce::Colour(0xff090a0b));g.fillRoundedRectangle({35,51,1704,798},6);

 const juce::Colour finishes[]={profileFinishes[0],juce::Colour(0xff642525),profileFinishes[1],

  juce::Colour(0xffcac9c3),profileFinishes[2],profileFinishes[3],juce::Colour(0xff282e31)};

 const char* names[]={"PRE","FILTERS","EQ","DYNAMICS","DRIVE/AMP","IR / TAPE","OUTPUT"};

 for(int i=0;i<7;++i){

  juce::Rectangle<float> r((float)moduleX[i],56,(float)moduleWidth[i],788);const auto c=finishes[i];

  const bool light=sectionIsLight(i);

  bevel(g,r,c.brighter(0.58f),c.darker(1.6f),7);

  auto body=r.reduced(4);

  juce::ColourGradient gradient(c.brighter(light?0.32f:0.24f),body.getCentreX(),body.getY(),c.darker(light?0.23f:0.65f),body.getRight(),body.getBottom(),false);

  gradient.addColour(0.49,c);g.setGradientFill(gradient);g.fillRoundedRectangle(body,4);

  const int profileSlot=i==0?0:i==2?1:i==4?2:i==5?3:-1;

  studio::satin(g,body,profileSlot>=0?appearances[(size_t)profileSlot].grain:(light?1.2f:1.65f));

  if(profileSlot>=0&&!finishPaths[(size_t)profileSlot].isEmpty()){g.setColour(appearances[(size_t)profileSlot].accent.withAlpha(0.65f));g.fillRect(body.getX()+10,body.getY()+3,body.getWidth()-20,1.5f);}

  studio::relief(g,r,sectionLights[(size_t)i]);

  g.setColour(juce::Colours::black.withAlpha(0.61f));g.drawRoundedRectangle(body,4,1.3f);

  for(float sx:{r.getX()+16,r.getRight()-16})for(float sy:{74.f,826.f})screw(g,sx,sy,0.2f*(sx+sy));

  label(g,names[i],{moduleX[i]+26,66,moduleWidth[i]-52,43},i==4?23.f:29.f,light?ink:cream,juce::Justification::centred,true);

 }

 screw(g,25,25,0.4f);screw(g,1748,25,0.7f);screw(g,25,866,0.8f);screw(g,1748,866,0.2f);

 studio::paintOfficialPlaque(g,{36,1,340,50});

 if(!fullscreen.isVisible())label(g,"PRESET",{494,8,83,34},19);

 for(const auto& k:knobs){

  if(k.label.isEmpty())continue;

  const auto b=k.bounds;

  int section=0;for(int i=1;i<7;++i)if(b.getX()>=moduleX[i])section=i;

  const bool light=sectionIsLight(section);

  const int y=b.getY()-23;

  const int x=b.getX()-12;

  const int w=b.getWidth()+24;

  label(g,k.label,{x,y,w,24},b.getWidth()<60?11.f:section==3?15.f:k.label=="SC HPF"?16.0f:21.0f,light?ink:cream,juce::Justification::centred,true);

 }

 for(int i=0;i<4;++i)label(g,juce::StringArray{"NAM INPUT","NAM EQ","NAM DRIVE / AMP","NAM TAPE"}[i],{loaderX[i]+3,679,160,27},18,appearances[(size_t)i].light()?ink:cream,juce::Justification::centredLeft);

 label(g,"GAIN REDUCTION (dB)",{711,254,260,20},14,ink,juce::Justification::centred,true);

 g.setColour(ink.withAlpha(0.16f));g.drawRoundedRectangle({650,278,376,325},5,1);

 label(g,"COMPRESSOR",{665,278,160,19},12,ink,juce::Justification::centredLeft,true);

 g.setColour(ink.withAlpha(0.16f));g.drawLine(780,514,1013,514,1);

 label(g,"SIDECHAIN",{900,523,113,20},12,ink,juce::Justification::centred,true);

 g.setColour(ink.withAlpha(0.11f));g.fillRoundedRectangle({650,608,376,145},5);

 g.setColour(ink.withAlpha(0.20f));g.drawLine(663,641,1013,641,1);

 label(g,"NOISE GATE",{666,614,166,21},14,ink,juce::Justification::centredLeft,true);

 // L/R ladder labels are drawn dynamically in paint() (stereo/mono/M-S aware).

 for(const auto& line:std::array<juce::Rectangle<int>,5>{{{58,360,161,1},{259,377,159,1},{451,265,164,1},{451,405,164,1},{451,545,164,1}}}){

  g.setColour(cream.withAlpha(0.35f));g.fillRect(line);

 }

}

void PrimoPreNamAudioProcessorEditor::paint(juce::Graphics& g){

 ++editorPaints;

 if(paintObserver)paintObserver(juce::Time::getMillisecondCounterHiRes());

 const auto scale=g.getInternalContext().getPhysicalPixelScaleFactor()

                 *std::max(getWidth()/(float)designWidth,getHeight()/(float)designHeight);

 const int required=juce::jlimit(2,3,static_cast<int>(std::ceil(scale*1.6)));

 if(required!=faceplateScale){faceplateScale=required;drawFaceplate();}

 g.addTransform(juce::AffineTransform::scale(getWidth()/(float)designWidth,getHeight()/(float)designHeight));

 g.drawImage(faceplate,0,0,designWidth,designHeight,0,0,faceplate.getWidth(),faceplate.getHeight());

 g.setColour(juce::Colour(0xff090a0b));g.fillRect(39,55,1415,790);

 for(int i=0;i<6;++i)g.drawImage(faceplate,sectionX[(size_t)i],56,moduleWidth[i],788,moduleX[i]*faceplateScale,56*faceplateScale,moduleWidth[i]*faceplateScale,788*faceplateScale);

 for(int i=0;i<6;++i){g.setColour(cream.withAlpha(0.55f));for(int dot=-1;dot<=1;++dot)g.fillEllipse((float)sectionX[(size_t)i]+moduleWidth[i]*0.5f+dot*5-1,61,2,2);}

 for(int i=0;i<7;++i)studio::lamp(g,{(float)(sectionX[(size_t)i]+moduleWidth[i]-18),118},sectionLights[(size_t)i]);

 drawMeter(g,{713+sectionX[3]-moduleX[3],111,256,140},true,grNeedle,studio::on(processor,"dyn_enabled")&&!studio::on(processor,"reference_ab"),meterStyle);

 drawMeter(g,{1466,111,256,140},false,vuNeedle,true,meterStyle);

 label(g,juce::String(processor.getGateReductionDb(),0)+" dB",{862+sectionX[3]-moduleX[3],615,65,20},11,ink);

 label(g,juce::String(processor.getLimiterReductionDb(),1)+" dB GR",{1618,656,114,16},10,cream);

 {
  const bool monoOut=studio::on(processor,"output_mono");
  // Ladders tap the post-limiter output buffer: always L/R (M if summed).
  // NAM mid/side is converted back to L/R before this tap, so it must not
  // relabel these meters as M/S.
  if(monoOut){
   drawLadder(g,1657,ladderDb[0]);
   label(g,"M",{1657,275,31,25},17);
  }else{
   for(int c=0;c<2;++c)drawLadder(g,1637+40*c,ladderDb[(size_t)c]);
   label(g,"L",{1637,275,31,25},17);
   label(g,"R",{1677,275,31,25},17);
  }
 }

 label(g,"0 VU = -18 dBFS RMS",{1475,254,236,20},13);

 const float peak=juce::Decibels::gainToDecibels(processor.getPeakLevel(),-100.0f);

 label(g,juce::String(peak,1)+" dBFS"+(processor.hasClipped()?" CLIP":""),{1492,813,116,21},15,processor.hasClipped()?juce::Colours::salmon:cream);

 label(g,"PDC "+juce::String(processor.getTotalPdcLatency())+" smp",{1546,8,169,34},17);

}

juce::Image PrimoPreNamAudioProcessorEditor::createMeterDesignPreview(int style){

 juce::Image image(juce::Image::RGB,600,242,true);juce::Graphics g(image);g.fillAll(juce::Colour(0xff263432));

 label(g,juce::StringArray{"A  /  IVORY & BAKELITE","B  /  AMBER & BRONZE","C  /  SATIN SILVER"}[juce::jlimit(0,2,style)],{15,9,570,28},20,cream);

 label(g,"DYNAMICS",{27,44,256,23},14,cream);label(g,"OUTPUT",{317,44,256,23},14,cream);

 drawMeter(g,{27,73,256,140},true,4,true,style);drawMeter(g,{317,73,256,140},false,-3,true,style);

 label(g,"SAME SIZE  /  256 x 140",{20,218,560,18},11,cream.withAlpha(0.7f));return image;

}

void PrimoPreNamAudioProcessorEditor::paintOverChildren(juce::Graphics& g){

 if(dropSection>=0){g.setColour(juce::Colour(0xffffcd78));g.drawRoundedRectangle(sectionHeaderBounds(dropSection).toFloat(),4,2.5f);}

 g.addTransform(juce::AffineTransform::scale(getWidth()/(float)designWidth,getHeight()/(float)designHeight));

 for(int i=0;i<6;++i)if(!sectionLights[(size_t)i]){g.setColour(juce::Colours::black.withAlpha(0.30f));g.fillRoundedRectangle({(float)sectionX[(size_t)i]+5,60,(float)moduleWidth[i]-10,779},4);}

}

void PrimoPreNamAudioProcessorEditor::timerCallback(){

 if(fullscreen.isVisible())

  if(auto* w=findParentComponentOfClass<juce::ResizableWindow>())

   fullscreen.setButtonText(w->isFullScreen()?"Exit (F11)":"Full Screen");

 for(auto& t:toggles)if(t.control->getComponentID()=="output_mono"){bool monoBus=processor.getMainBusNumOutputChannels()==1;t.control->getProperties().set("forcedMono",monoBus);t.control->setEnabled(!monoBus);t.control->toFront(false);t.control->repaint();}

 if(processor.getSectionOrder()!=visualOrder)updateSectionPositions();

 bool changed=false;

 for(int i=0;i<7;++i){auto active=studio::sectionOn(processor,i);if(active!=sectionLights[(size_t)i]){sectionLights[(size_t)i]=active;changed=true;}}

 for(auto& t:toggles)if(t.control->getComponentID()=="ir_enabled"){

  bool standby=!studio::sectionOn(processor,5);if((bool)t.control->getProperties()["standby"]!=standby){t.control->getProperties().set("standby",standby);t.control->repaint();}

 }

 for(auto& k:knobs){int section=0;for(int i=1;i<7;++i)if(k.bounds.getX()>=moduleX[i])section=i;bool standby=!sectionLights[(size_t)section];

  if((bool)k.control->getProperties()["standby"]!=standby){k.control->getProperties().set("standby",standby);k.control->setColour(juce::Slider::textBoxTextColourId,standby?juce::Colour(0xff89928d):cream);k.control->repaint();}

 }

 for(int i=0;i<4;++i){auto info=processor.getModelInfo(i);auto identity=info.state==PrimoPreNamAudioProcessor::ModelState::ready?info.path:juce::String{};

  if(identity!=finishPaths[(size_t)i]){finishPaths[(size_t)i]=identity;appearances[(size_t)i]=profileAppearance(identity,info.gear,i);profileFinishes[(size_t)i]=appearances[(size_t)i].panel;changed=true;}

 }

 if(changed){applyProfileControls();drawFaceplate();repaint();}

 factory.setButtonText(processor.getPresetDisplayName());

 factory.setTooltip(processor.getPresetNotes());

 status.setText(processor.getStatus(),juce::dontSendNotification);

 for(int i=0;i<(int)loaders.size();++i){

  const auto info=i<4?processor.getModelInfo(i):processor.getIRInfo();

  auto name=info.path.isEmpty()?juce::String(i<4?"Load NAM":"Load IR"):juce::File(info.path).getFileNameWithoutExtension();

  if(name.length()>18)name=name.substring(0,16)+"...";

  auto& button=loaders[(size_t)i];

  button.setButtonText(i==4?"SELECT IR":info.loading?"Loading...":name+"  ");

  button.setTooltip(info.path.isEmpty()?"Choose a file or open the library":info.path+"\n"+info.detail+(i<4?"\nVisual: "+appearances[(size_t)i].family:juce::String{}));

 }

 const bool doubleCabRisk=processor.isDoubleCabinetRisk();
 if(doubleCabRisk!=doubleCabWarning.isVisible())doubleCabWarning.setVisible(doubleCabRisk);

}

void PrimoPreNamAudioProcessorEditor::animateMeters(double time){

 ++meterUpdates;

 const auto elapsed=lastPresentation>0?juce::jlimit(0.0,0.1,time-lastPresentation):1.0/60;

 lastPresentation=time;

 const auto smooth=[elapsed](float current,float target,double seconds){

  return current+static_cast<float>(1-std::exp(-elapsed/seconds))*(target-current);

 };

 const auto vuTarget=juce::jlimit(-24.f,3.f,juce::Decibels::gainToDecibels(processor.getRmsLevel(),-100.f)+18.f);

 const auto grTarget=studio::sectionOn(processor,3)?processor.getGainReductionDb():0.f;

 vuNeedle=smooth(vuNeedle,vuTarget,0.168);

 grNeedle=smooth(grNeedle,grTarget,grTarget>grNeedle?0.056:0.191);

 for(size_t channel=0;channel<ladderDb.size();++channel){

  const float target=juce::Decibels::gainToDecibels(processor.getChannelRms((int)channel),-100.f);

  ladderDb[channel]=smooth(ladderDb[channel],target,target>ladderDb[channel]?0.028:0.095);

 }

 const auto transform=juce::AffineTransform::scale(getWidth()/(float)designWidth,getHeight()/(float)designHeight);

 for(auto area:{juce::Rectangle<float>((float)(707+sectionX[3]-moduleX[3]),105,268,171),{1460,105,268,170},{1610,246,125,565},{1490,810,130,27},{1540,5,178,39}})

  repaint(area.transformedBy(transform).getSmallestIntegerContainer());

 repaint(juce::Rectangle<float>((float)(855+sectionX[3]-moduleX[3]),609,80,28).transformedBy(transform).getSmallestIntegerContainer());

}

void PrimoPreNamAudioProcessorEditor::openLoaderMenu(int slot){

 juce::PopupMenu menu;

 menu.addItem(1,slot<4?"Open NAM file...":"Open WAV / AIFF...");

 menu.addItem(2,"Browse library...");

 menu.addItem(3,slot<4?"Clear NAM":"Clear IR");

 if(slot==2)menu.addItem(4,"Amplificatori NAM...");

 if(slot<4){

  const auto index=(size_t)slot;

  const bool ms=processor.apvts.getRawParameterValue(PrimoPreNamAudioProcessor::namMsModeIds[index])->load()>0.5f;

  const float balance=processor.apvts.getRawParameterValue(PrimoPreNamAudioProcessor::namMsBalanceIds[index])->load();

  menu.addSeparator();

  menu.addItem(10,"Left / Right",true,!ms);

  menu.addItem(11,"Mid / Side",true,ms);

  juce::PopupMenu gain;

  constexpr const char* labels[]{"Mid only","Mid focus","Centered","Side focus","Side only"};

  for(int step=0;step<5;++step)gain.addItem(20+step,labels[step],true,std::abs(balance-(step-2)*0.5f)<0.001f);

  menu.addSubMenu("M/S balance",gain,ms);

 }

 juce::Component::SafePointer<PrimoPreNamAudioProcessorEditor> safe(this);

 menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&loaders[(size_t)slot]),[safe,slot](int id){

  if(!safe)return;

  if(id==1)safe->choose(slot);

  else if(id==2)safe->openLibrary(slot);

  else if(id==4&&slot==2)safe->openLibrary(2,true);

  else if(slot<4 && (id==10 || id==11 || (id>=20 && id<=24))){

   const bool mode=id<20;

   const auto index=(size_t)slot;

   const auto* key=mode?PrimoPreNamAudioProcessor::namMsModeIds[index]:PrimoPreNamAudioProcessor::namMsBalanceIds[index];

   auto* parameter=safe->processor.apvts.getParameter(key);

   const float value=mode?(id==11?1.f:0.f):(id-22)*0.5f;

   parameter->beginChangeGesture();

   parameter->setValueNotifyingHost(parameter->convertTo0to1(value));

   parameter->endChangeGesture();

  }

  else if(id==3){

   if(slot<4)safe->processor.clearModel(slot);

   else safe->processor.clearIR();

  }

 });

}

void PrimoPreNamAudioProcessorEditor::choose(int slot,bool writing,bool portable){

 const bool ir=slot==4,model=slot>=0&&!ir;

 chooser=std::make_unique<juce::FileChooser>(model?"Select NAM":ir?"Select IR":"Primo preset",

     slot>=0?processor.getNamLibraryRoot():juce::File{},model?"*.nam":ir?"*.wav;*.aif;*.aiff":writing?(portable?"*.primo-bundle":"*.primo"):"*.primo;*.primo-bundle");

 const auto chooserFlags=juce::FileBrowserComponent::canSelectFiles|(writing?juce::FileBrowserComponent::saveMode|juce::FileBrowserComponent::warnAboutOverwriting:juce::FileBrowserComponent::openMode);

 juce::Component::SafePointer<PrimoPreNamAudioProcessorEditor> safe(this);

 chooser->launchAsync(chooserFlags,[safe,slot,writing,portable](const juce::FileChooser& dialog){

  if(!safe)return;

  auto file=dialog.getResult();if(file==juce::File{})return;

  if(slot==4)safe->processor.loadIRAsync(file);

  else if(slot>=0)safe->processor.loadModelAsync(slot,file);

  else if(writing){

   if(!safe->processor.saveUserPreset(file.withFileExtension(portable?"primo-bundle":"primo"),safe->saveCategory))

    juce::AlertWindow::showMessageBoxAsync(juce::AlertWindow::WarningIcon,"PrimoCSNam","Preset save failed");

  }else safe->processor.loadPresetAsync(file);

 });

}

void PrimoPreNamAudioProcessorEditor::openInsertSettings(){

 

 auto panel=std::make_unique<InsertPanel>(processor);panel->setSize(1080,660);juce::CallOutBox::launchAsynchronously(std::move(panel),ioSettings.getBounds(),this);

}

void PrimoPreNamAudioProcessorEditor::chooseNamRoot(){

 chooser=std::make_unique<juce::FileChooser>("Main NAM library folder",processor.getNamLibraryRoot());

 juce::Component::SafePointer<PrimoPreNamAudioProcessorEditor> safe(this);

 chooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectDirectories,[safe](const juce::FileChooser& c){if(safe&&c.getResult().isDirectory())safe->processor.setNamLibraryRoot(c.getResult());});

}

void PrimoPreNamAudioProcessorEditor::openPresetMenu(){

 juce::PopupMenu menu;menu.addItem(1,"Default / bypass NAM");

 auto entries=PrimoPreNamAudioProcessor::getPresetCatalog();

 // The menu follows the catalogue taxonomy, retaining stable catalogue indices.

 std::vector<juce::StringArray> paths;

 for(auto e:entries){

  juce::StringArray path;auto origin=e["origin"].toString();path.add(origin);

  if(origin=="Pedali"){path.add(e["tone"].toString());path.add(e["family"].toString());}

  else if(origin=="Guitar"){path.add(e["genre"].toString());path.add(e["tone"].toString());}

  else if(origin=="Guitar Bus")path.add(e["genre"].toString());

  else {path.add(e["category"].toString());if(origin=="Outboard"||origin=="Amplificatori")path.add(e["family"].toString());}

  paths.push_back(path);

 }

 std::function<juce::PopupMenu(const std::vector<int>&,int)> branch;

 branch=[&](const std::vector<int>& ids,int depth){

  juce::PopupMenu result;juce::StringArray groups;

  for(auto i:ids){auto& path=paths[(size_t)i];if(depth>=path.size())result.addItem(100+i,entries[i]["name"].toString());else groups.addIfNotAlreadyThere(path[depth]);}

  for(auto key:groups){std::vector<int> children;for(auto i:ids)if(depth<paths[(size_t)i].size()&&paths[(size_t)i][depth]==key)children.push_back(i);result.addSubMenu(key,branch(children,depth+1));}

  return result;

 };

 for(auto origin:{"Pedali","Amplificatori","Outboard","Guitar","Guitar Bus","Standard","Personali"}){

  std::vector<int> ids;for(int i=0;i<entries.size();++i)if(paths[(size_t)i][0]==origin)ids.push_back(i);

  if(!ids.empty())menu.addSubMenu(origin,branch(ids,1));

 }

 menu.addSeparator();menu.addItem(2,"Choose NAM library folder...");menu.addItem(3,"Current preset notes...");

 juce::Component::SafePointer<PrimoPreNamAudioProcessorEditor> safe(this);

 menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&factory),[safe,entries](int result){if(!safe)return;

  if(result==1)safe->processor.resetPreset();else if(result==2)safe->chooseNamRoot();

  else if(result==3)juce::AlertWindow::showMessageBoxAsync(juce::AlertWindow::InfoIcon,"Note preset",safe->processor.getPresetNotes());

  else if(result>=100&&result<100+entries.size())safe->processor.applyCatalogPresetAsync(result-100);

 });

}

void PrimoPreNamAudioProcessorEditor::openLibrary(int target,bool ampsOnly){

 if(libraryWindow){

  if(target<0){libraryWindow->toFront(true);return;}

  delete libraryWindow.getComponent();

 }

 juce::DialogWindow::LaunchOptions options;options.dialogTitle="PrimoCSNam - Library NAM / IR";options.content.setOwned(new LibraryPanel(processor,target,ampsOnly));options.componentToCentreAround=this;options.useNativeTitleBar=true;options.resizable=true;options.escapeKeyTriggersCloseButton=true;libraryWindow=options.launchAsync();if(libraryWindow)libraryWindow->setResizeLimits(800,500,1600,1000);

}

void PrimoPreNamAudioProcessorEditor::openEqIR(){

 if(eqIRWindow){eqIRWindow->toFront(true);return;}

 juce::DialogWindow::LaunchOptions options;options.dialogTitle="PrimoCSNam - EQ / IR";options.content.setOwned(new EqIRPanel(processor));options.componentToCentreAround=this;options.useNativeTitleBar=true;options.resizable=false;options.escapeKeyTriggersCloseButton=true;eqIRWindow=options.launchAsync();

}

