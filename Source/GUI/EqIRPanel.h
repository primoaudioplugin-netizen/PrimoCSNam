#pragma once
#include "../PluginProcessor.h"
#include "PluginEditor.h"
#include "OfficialPlaque.h"
class EqIRPanel final : public juce::Component,private juce::Timer {
public:
 explicit EqIRPanel(PrimoPreNamAudioProcessor& p):processor(p),irDisplay(p){
  setLookAndFeel(&look);addAndMakeVisible(irDisplay);addAndMakeVisible(eqPower);eqPower.setComponentID("eq_bypass");eqPower.getProperties().set("invertLamp",true);eqPower.setTooltip("ON: equalizzatore e NAM EQ attivi. OFF: bypass della sezione EQ; IR ha il proprio interruttore.");eqPowerAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.apvts,"eq_bypass",eqPower);
  const char* ids[]={"lowFreq","lowGain","midFreq","midGain","midQ","highFreq","highGain","ir_mix","ir_gain","carver_boxiness","carver_recovery","reference_gain","carver_threshold_db","carver_attack_ms","carver_release_ms","carver_q"};
  const char* names[]={"FREQUENCY","GAIN","FREQUENCY","GAIN","WIDTH / Q","FREQUENCY","GAIN","WET / DRY","OUTPUT","BOXINESS","RECOVERY","DRY LEVEL","THRESHOLD","ATTACK","RELEASE","Q"};
  const juce::uint32 colours[]={0xff464743,0xff205578,0xff464743,0xff205578,0xffb6afa1,0xff464743,0xff205578,0xff9e7938,0xffb6afa1,0xff464743,0xff8c2522,0xffb6afa1,0xff464743,0xff464743,0xff8c2522,0xffb6afa1};
  for(int i=0;i<16;++i){
   auto s=std::make_unique<juce::Slider>();s->setComponentID(ids[i]);s->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
   s->setRotaryParameters(juce::MathConstants<float>::pi*1.25f,juce::MathConstants<float>::pi*2.75f,true);
   s->setTextBoxStyle(juce::Slider::TextBoxBelow,false,92,22);
   s->setColour(juce::Slider::rotarySliderFillColourId,juce::Colour(colours[i]));
   s->setColour(juce::Slider::textBoxTextColourId,juce::Colour(0xffeee1bc));s->setColour(juce::Slider::textBoxBackgroundColourId,juce::Colour(0xff172328));s->setColour(juce::Slider::textBoxOutlineColourId,juce::Colour(0xff45545a));
   auto* parameter=p.apvts.getParameter(ids[i]);s->setDoubleClickReturnValue(true,parameter->convertFrom0to1(parameter->getDefaultValue()));
   s->setTooltip(juce::String(names[i])+" - trascina o digita il valore. Doppio clic: valore iniziale.");
   addAndMakeVisible(*s);sliders.push_back(std::move(s));auto& label=labels[(size_t)i];label.setText(names[i],juce::dontSendNotification);label.setJustificationType(juce::Justification::centred);
   label.setFont(juce::Font(juce::FontOptions("Bahnschrift",13,juce::Font::plain)));label.setColour(juce::Label::textColourId,juce::Colour(0xffeee6d7));addAndMakeVisible(label);
   attachments.push_back(std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.apvts,ids[i],*sliders.back()));
   sliders.back()->setTextValueSuffix(i==0||i==2||i==5?" Hz":i==7?" %":i==12?" dBFS":i==13||i==14?" ms":i==15?"":i==4||i==9||i==10?"":" dB");
  }
  for(auto* b:{&load,&clear})addAndMakeVisible(*b);addAndMakeVisible(enabled);addAndMakeVisible(carverShelf);
  addAndMakeVisible(advanced);
  advanced.setTooltip("Threshold is measured on the stereo-linked broadband detector. Full cut at threshold +12 dB.");
  advancedAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.apvts,"carver_advanced",advanced);
  carverMode=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.apvts,"carver_mode",carverShelf);addAndMakeVisible(info);
  toggle=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.apvts,"ir_enabled",enabled);
  load.onClick=[this]{chooser=std::make_unique<juce::FileChooser>("Load mono/stereo IR (WAV/AIFF)",processor.getNamLibraryRoot(),"*.wav;*.aif;*.aiff");juce::Component::SafePointer<EqIRPanel> safe(this);chooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles,[safe](const juce::FileChooser& c){if(safe&&c.getResult().existsAsFile())safe->processor.loadIRAsync(c.getResult());});};
  info.setColour(juce::Label::textColourId,juce::Colour(0xffd8d2c5));info.setFont(juce::Font(juce::FontOptions(14)));
  clear.onClick=[this]{processor.clearIR();};setSize(1120,704);startTimerHz(5);timerCallback();
 }
 ~EqIRPanel() override{stopTimer();setLookAndFeel(nullptr);}
 void resized() override{
  eqPower.setBounds(883,60,155,22);
  auto place=[this](int i,int x,int y,int w,int h){labels[(size_t)i].setBounds(x,y,w,24);sliders[(size_t)i]->setBounds(x,y+26,w,h);};
  place(0,92,134,112,160);place(1,222,134,112,160);
  place(2,413,134,112,160);place(3,543,134,112,160);place(4,673,134,100,160);
  place(5,850,134,100,160);place(6,970,134,100,160);
  place(9,62,417,88,81);place(10,171,417,113,81);
  place(12,162,417,94,81);place(15,259,417,91,81);
  place(13,96,525,100,70);place(14,211,525,107,70);
  advanced.setBounds(70,389,255,25);place(11,425,446,100,134);place(7,635,491,100,125);place(8,755,491,100,125);
  carverShelf.setBounds(105,630,215,25);enabled.setBounds(922,500,142,32);load.setBounds(906,548,174,36);clear.setBounds(926,602,134,32);info.setBounds(55,679,1010,23);irDisplay.setBounds(615,395,461,89);
 }
 void paint(juce::Graphics& g) override{
  g.fillAll(juce::Colour(0xff111314));
  auto text=[&](juce::String s,juce::Rectangle<int> r,float size,juce::Colour colour){g.setColour(colour);g.setFont(juce::Font(juce::FontOptions("Bahnschrift",size,juce::Font::bold)));g.drawFittedText(s,r,juce::Justification::centred,1);};
  const auto cream=juce::Colour(0xffe6ddc6),muted=juce::Colour(0xffb5b9b1);
  const auto eqInk=eqAppearance.light()?juce::Colour(0xff171c1c):cream;
  // Two continuous rack faceplates, with separate mounting ears and restrained brushing.
  for(int unit=0;unit<2;++unit){const float y=unit==0?12.f:340.f,h=unit==0?316.f:334.f;
   juce::Rectangle<float> r(5,y,1110,h);g.setGradientFill({juce::Colour(0xff50504a),0,y,juce::Colour(0xff1b1e1e),0,y+h,false});g.fillRoundedRectangle(r,6);
   auto face=r.withTrimmedLeft(39).withTrimmedRight(39).reduced(0,3);auto base=unit==0?eqAppearance.panel:juce::Colour(0xff292f2d);
   g.setGradientFill({base.brighter(0.22f),face.getX(),face.getY(),base.darker(0.42f),face.getRight(),face.getBottom(),false});g.fillRoundedRectangle(face,3);
   studio::satin(g,face,unit==0?eqAppearance.grain:1.5f);
   studio::relief(g,face,unit==0?eqLit:true);
   g.setColour(juce::Colour(0xff7d847e));g.drawRoundedRectangle(face,3,0.8f);g.setColour(juce::Colours::black);g.drawRoundedRectangle(r.reduced(1),5,1.5f);
   for(float x:{24.f,1096.f})for(float sy:{y+27,y+h-27}){g.setColour(juce::Colour(0xff090b0b));g.fillRoundedRectangle(x-9,sy-13,18,26,8);g.setGradientFill({juce::Colour(0xffb4b1a4),x-6,sy-6,juce::Colour(0xff4c4e48),x+6,sy+6,false});g.fillEllipse(x-7,sy-7,14,14);g.setColour(juce::Colour(0xff1a1b18));g.drawLine(x-4,sy+2,x+4,sy-2,2);}
  }
  studio::paintOfficialPlaque(g,{57,26,237,42});text("STUDIO EQUALIZER",{354,35,410,32},25,eqInk);
  text(eqLit?"EQ  ACTIVE":"EQ  STANDBY",{872,38,166,20},13,eqLit?eqInk:muted);studio::lamp(g,{1049,48},eqLit,4);
  g.setColour(eqInk.withAlpha(0.35f));g.drawHorizontalLine(83,65,1065);
  text("LOW SHELF",{90,99,246,25},20,eqInk);text("MID PARAMETRIC",{410,99,367,25},20,eqInk);text("HIGH SHELF",{846,99,226,25},20,eqInk);
  for(int x:{373,809}){g.setColour(eqInk.withAlpha(0.25f));g.drawVerticalLine(x,102,303);}
  text("CARVER",{86,359,255,25},18,cream);text("REFERENCE",{389,359,174,25},18,cream);text("IMPULSE RESPONSE",{611,359,457,25},18,cream);
  for(int x:{365,586}){g.setColour(cream.withAlpha(0.22f));g.drawVerticalLine(x,397,656);}
  studio::lamp(g,{327,372},eqLit);studio::lamp(g,{547,372},true);studio::lamp(g,{1057,372},irDisplay.isIlluminated());
  text("A / B  MATCH",{398,633,154,18},10,muted);
 }
 void paintOverChildren(juce::Graphics& g) override{
  if(!eqLit){g.setColour(juce::Colours::black.withAlpha(0.28f));g.fillRoundedRectangle({44,16,1032,309},3);}
 }
private:
 void timerCallback() override{
  const bool useAdvanced=processor.apvts.getRawParameterValue("carver_advanced")->load()>0.5f;
  for(int index:{10,12,13,14,15}){
   const bool show=index==10?!useAdvanced:useAdvanced;
   sliders[(size_t)index]->setVisible(show);
   labels[(size_t)index].setVisible(show);
  }
  auto model=processor.getModelInfo(1);auto path=model.state==PrimoPreNamAudioProcessor::ModelState::ready?model.path:juce::String{};
  if(path!=eqPath){eqPath=path;eqAppearance=profileAppearance(path,model.gear,1);
   for(int i=0;i<7;++i){auto& k=*sliders[(size_t)i];k.setColour(juce::Slider::rotarySliderFillColourId,eqAppearance.knob);k.getProperties().set("profileGrip",eqAppearance.grip);k.getProperties().set("lightPanel",eqAppearance.light());labels[(size_t)i].setColour(juce::Label::textColourId,eqAppearance.light()?juce::Colour(0xff171c1c):juce::Colour(0xffeee6d7));}
  }

  bool powered=studio::sectionOn(processor,2);if(powered!=eqLit){eqLit=powered;repaint();}
  irDisplay.refresh();enabled.getProperties().set("standby",!irDisplay.isIlluminated());
  for(int i=0;i<16;++i){bool lit=i==11?true:(i==7||i==8)?irDisplay.isIlluminated():eqLit;
   auto& knob=*sliders[(size_t)i];if((bool)knob.getProperties()["standby"]==lit){knob.getProperties().set("standby",!lit);knob.setColour(juce::Slider::textBoxTextColourId,lit?juce::Colour(0xffeee1bc):juce::Colour(0xff84918a));knob.repaint();}
  }
  repaint();
auto ir=processor.getIRInfo();info.setText((ir.loading?"Loading IR...  ":"")+(ir.path.isEmpty()?"IR  /  No impulse loaded":juce::File(ir.path).getFileName())+(ir.detail.isNotEmpty()?"   |   "+ir.detail:juce::String{})+(processor.isDoubleCabinetRisk()?"   |   (!) POSSIBLE DOUBLE CABINET: amp+cab/combo NAM with IR active":""),juce::dontSendNotification);info.setTooltip("IR: mono/stereo WAV or AIFF, max 30 s. TIR/WMIR require compatible conversion. No automatic trimming or normalisation. Avoid an extra cabinet after an amp+cab capture.");}
 PrimoPreNamAudioProcessor& processor;MetalLook look;studio::IRDisplay irDisplay;bool eqLit=true;juce::String eqPath;ProfileAppearance eqAppearance=profileAppearance({}, {},1);std::vector<std::unique_ptr<juce::Slider>> sliders;std::array<juce::Label,16> labels;
 juce::ToggleButton advanced{"PARAMETRIC"};
 juce::ToggleButton eqPower{"EQ ON / OFF"};
 juce::ToggleButton enabled{"IR IN"},carverShelf{"SHELF MODE"};juce::TextButton load{"LOAD IMPULSE"},clear{"CLEAR"};juce::Label info;std::unique_ptr<juce::FileChooser> chooser;
 std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> attachments;std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> toggle,carverMode,eqPowerAttachment,advancedAttachment;
};
