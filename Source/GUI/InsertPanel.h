#pragma once
#include "StudioLighting.h"
#include "../PluginProcessor.h"
// INSERT panel - approved window layout (hardware send/return).
// Controls, and only these: Send/Return level faders with LED meters,
// hardware send/return channel selectors (applied immediately on change),
// hardware position (signal path) selector, automatic device latency
// checkbox with reported latency, additional delay compensation field
// (samples, applied on Enter/focus loss) and Ping detect.
class InsertPanel final : public juce::Component, private juce::Timer {
public:
 explicit InsertPanel(PrimoPreNamAudioProcessor& p):processor(p){
  title.setText("INSERT",juce::dontSendNotification);addAndMakeVisible(title);title.setFont(juce::Font(juce::FontOptions("Bahnschrift",26,juce::Font::bold)));
  title.setColour(juce::Label::textColourId,juce::Colour(0xff2e2108));
  addAndMakeVisible(device);addAndMakeVisible(message);
  device.setColour(juce::Label::textColourId,juce::Colour(0xff969ca2));
  message.setColour(juce::Label::textColourId,juce::Colours::ivory);
  const char* names[]={"SEND LEFT / MONO","SEND RIGHT","RETURN LEFT / MONO","RETURN RIGHT"};
  for(size_t i=0;i<channels.size();++i){addAndMakeVisible(channels[i]);channels[i].onChange=[this]{applySelection();};labels[i].setText(names[i],juce::dontSendNotification);addAndMakeVisible(labels[i]);}
  addAndMakeVisible(send);send.setSliderStyle(juce::Slider::LinearVertical);send.setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);send.setTextValueSuffix(" dB");sendAttachment=std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(processor.apvts,"send_gain",send);
  addAndMakeVisible(returnGain);returnGain.setSliderStyle(juce::Slider::LinearVertical);returnGain.setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);returnGain.setTextValueSuffix(" dB");
  returnAttachment=std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(processor.apvts,"hw_return_gain",returnGain);
  returnLabel.setText("Return vol:",juce::dontSendNotification);returnLabel.setJustificationType(juce::Justification::centred);addAndMakeVisible(returnLabel);
  addAndMakeVisible(ping);
  ping.onClick=[this]{if(processor.isPingInProgress())processor.cancelPingDetection();else processor.triggerPingDetection();message.setText(processor.getStatus(),juce::dontSendNotification);};
  position.addItem("Before Output",1);
  for(const auto* prefix:{"Before ", "After ", "Replace "})
   for(const auto* section:{"PRE","Filters","EQ","Dynamics","Drive / Amp","IR / Tape"})
    position.addItem(juce::String(prefix)+section,position.getNumItems()+1);
  addAndMakeVisible(position);
  positionAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(processor.apvts,"hw_position",position);
  positionLabel.setText("HARDWARE POSITION",juce::dontSendNotification);addAndMakeVisible(positionLabel);
   // Manual fallback for hosts that do not enumerate physical ports (any
   // non-REAPER DAW): route the auxiliary buses in the DAW itself, then
   // select Mono/Stereo here and enable the insert. In REAPER the automatic
   // routing above owns hw_routing, so these controls stay hidden there.
   manualRoutingLabel.setText("Manual routing (DAW aux buses):",juce::dontSendNotification);addAndMakeVisible(manualRoutingLabel);
   manualRouting.setComponentID("hw-manual-routing");manualRouting.addItem("Off",1);manualRouting.addItem("Mono",2);manualRouting.addItem("Stereo",3);addAndMakeVisible(manualRouting);
   manualRoutingAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(processor.apvts,"hw_routing",manualRouting);
   manualInsert.setComponentID("hw-manual-insert");addAndMakeVisible(manualInsert);
   manualInsertAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(processor.apvts,"hw_insert",manualInsert);
   confirmCalibration.setComponentID("hw-confirm-calibration");addAndMakeVisible(confirmCalibration);
   confirmCalibration.onClick=[this]{processor.confirmHardwareCalibration();message.setText(processor.getStatus(),juce::dontSendNotification);repaint();};
  manualLabel.setText("Additional Delay Compensation:",juce::dontSendNotification);
  manualValue.setTitle("Manual hardware delay");
  manualValue.setInputRestrictions(12,"0123456789.,");
  addAndMakeVisible(manualLabel);addAndMakeVisible(manualValue);
  manualValue.onReturnKey=[this]{applyManualDelay();};
  manualValue.onFocusLost=[this]{if(manualValue.getText().trim().isNotEmpty())applyManualDelay();};
  startTimerHz(10);
  sendLabel.setText("Send vol:",juce::dontSendNotification);sendLabel.setJustificationType(juce::Justification::centred);addAndMakeVisible(sendLabel);refreshPorts();
 }
 void paint(juce::Graphics& g) override {
  const int W=getWidth(), H=getHeight();
  g.setGradientFill({juce::Colour(0xff2b2d30),0,0,juce::Colour(0xff141518),0,(float)H,false});
  g.fillAll(juce::Colour(0xff1b1c1f));
  studio::relief(g,getLocalBounds().toFloat(),true);
  // gold header band (approved window)
  g.setGradientFill({juce::Colour(0xfff2d492),0,10,juce::Colour(0xffc9973f),0,60,false});
  g.fillRoundedRectangle({14,10,(float)W-28,50},8);
  g.setColour(juce::Colour(0xff8a5f1d).withAlpha(0.55f));g.drawLine(22,58,(float)W-22,58,2.0f);
  g.setFont(juce::Font(juce::FontOptions("Bahnschrift",14,juce::Font::bold)));g.setColour(juce::Colour(0xff2e2108));
  g.drawText("HARDWARE SEND / RETURN  |  PING DETECT",juce::Rectangle<float>{480,17,(float)W-48,36},juce::Justification::centredRight);
  // group boxes with titles on the border (approved layout)
  auto groupBox=[&](float x,float y,float w,float h,const char* txt,float tw){
   g.setColour(juce::Colour(0xff6a7076));g.drawRoundedRectangle({x,y,w,h},8,1.5f);
   g.setFont(juce::Font(juce::FontOptions("Bahnschrift",15,juce::Font::bold)));
   g.setColour(juce::Colour(0xff1e1f22));g.fillRect(juce::Rectangle<float>{x+12,y-9,tw+16,18});
   g.setColour(juce::Colour(0xffc8ccd0));g.drawText(txt,juce::Rectangle<float>{x+20,y-9,tw,18},juce::Justification::centredLeft);
  };
  groupBox(240,120,600,130,"Hardware Sends",118);
  groupBox(240,270,600,130,"Hardware Returns",132);
  auto meterStrip=[&](juce::Rectangle<float> r,float level){
   g.setColour(juce::Colour(0xff08090b));g.fillRoundedRectangle(r,6);
   g.setColour(juce::Colour(0xff3d4148));g.drawRoundedRectangle(r,6,1);
   const int segs=24;const float gap=3.0f;const float segH=(r.getHeight()-(segs-1)*gap)/segs;
   const int lit=juce::jlimit(0,segs,juce::roundToInt((juce::jlimit(-60.0f,3.0f,level>1e-6f?juce::Decibels::gainToDecibels(level):-60.0f)+60.0f)/63.0f*segs));
   for(int i=0;i<segs;++i){
    const float sy=r.getBottom()-segH-static_cast<float>(i)*(segH+gap);
    juce::Colour col=i<15?juce::Colour(0xff2ecc5a):(i<20?juce::Colour(0xfff5aa28):juce::Colour(0xffeb3c32));
    if(i>=lit)col=juce::Colour(0xff1b1f24);
    if(i==lit&&lit<segs)col=juce::Colours::white;
    g.setColour(col);g.fillRoundedRectangle({r.getX()+4,sy,r.getWidth()-8,segH},2);
   }
  };
  // fader columns: LED meter on outer side, dB scale from the real range, amber 0 dB line, value well
  auto faderColumn=[&](const juce::Slider& s,float cx,float meterX,float level,bool meterLeft){
   meterStrip({meterX,140,26,400},level);
   const float top=(float)s.getY(), bottom=(float)s.getBottom();
   const double mn=s.getMinimum(), mx=s.getMaximum();
   g.setFont(juce::Font(juce::FontOptions("Bahnschrift",11,juce::Font::plain)));
   for(int i=0;i<12;++i){
    const float yy=top+(bottom-top)*(float)i/11.0f;
    const int v=(int)std::round(mx-(mx-mn)*(double)i/11.0);
    const juce::String lab=i==0?("+"+juce::String(v)):juce::String(v);
    g.setColour(i==0?juce::Colour(0xffff6b6b):juce::Colour(0xffb4b9be));
    g.drawText(lab,juce::Rectangle<float>{cx-52,yy-8,34,16},juce::Justification::centredRight);
    g.setColour(juce::Colour(0xffaab0b5));g.drawLine(cx-16,yy,cx-10,yy,1.5f);
   }
   const float y0=(float)s.getY()+s.getPositionOfValue(0.0);
   g.setColour(juce::Colour(0xfff59e0b).withAlpha(0.95f));
   if(meterLeft)g.drawLine(cx-78,y0,cx+42,y0,3.0f);else g.drawLine(cx-42,y0,cx+78,y0,3.0f);
   g.setColour(juce::Colour(0xff0c0d0f));g.fillRoundedRectangle({cx-31,550,62,26},4);
   g.setColour(juce::Colour(0xff3d4148));g.drawRoundedRectangle({cx-31,550,62,26},4,1);
   g.setColour(juce::Colour(0xffe2e4e6));g.setFont(juce::Font(juce::FontOptions("Bahnschrift",15,juce::Font::bold)));
   const double val=s.getValue();
   g.drawText((val>=0?"+":"")+juce::String(val,1),juce::Rectangle<float>{cx-31,550,62,26},juce::Justification::centred);
  };
  faderColumn(send,122,48,processor.getSendLevel(),true);
  faderColumn(returnGain,960,1000,processor.getReturnLevel(),false);
  {
   const bool autoLat=processor.apvts.getRawParameterValue("hw_auto_latency")->load()>0.5f;
   auto cb=juce::Rectangle<float>(250,474,26,26);
   g.setColour(autoLat?juce::Colour(0xffe8e8ea):juce::Colour(0xff101214));g.fillRoundedRectangle(cb,4);
   g.setColour(juce::Colour(0xff8b9096));g.drawRoundedRectangle(cb,4,1);
   if(autoLat){g.setColour(juce::Colour(0xff2a6ad4));g.drawLine(cb.getX()+6,cb.getY()+13,cb.getX()+11,cb.getY()+20,3.0f);g.drawLine(cb.getX()+11,cb.getY()+20,cb.getX()+20,cb.getY()+6,3.0f);}
   g.setFont(juce::Font(juce::FontOptions("Bahnschrift",15,juce::Font::bold)));g.setColour(juce::Colour(0xffe2e4e6));
   g.drawText("Automatic device latency adjustment",juce::Rectangle<float>{284,474,560,26},juce::Justification::centredLeft);
   g.setFont(juce::Font(juce::FontOptions("Bahnschrift",13,juce::Font::plain)));g.setColour(juce::Colour(0xff969ca2));
   const int lat=(int)std::round(processor.apvts.getRawParameterValue("hw_latency")->load());
   g.drawText("Reported latency: "+juce::String(lat)+" samples",juce::Rectangle<float>{284,502,560,20},juce::Justification::centredLeft);
  }
  g.setFont(juce::Font(juce::FontOptions("Bahnschrift",13,juce::Font::plain)));g.setColour(juce::Colour(0xffa8adb2));
  g.drawText("samples",juce::Rectangle<float>{666,590,90,36},juce::Justification::centredLeft);
  g.setColour(juce::Colour(0xffc3a45e));g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1),8,1);
 }
 void resized() override {
  title.setBounds(24,17,340,36);
  device.setBounds(24,64,760,18);message.setBounds(24,84,760,18);
  sendLabel.setBounds(22,108,200,24);returnLabel.setBounds(860,108,200,24);
  send.setBounds(100,140,44,400);returnGain.setBounds(938,140,44,400);
  labels[0].setBounds(256,140,130,34);channels[0].setBounds(394,140,430,34);
  labels[1].setBounds(256,182,130,34);channels[1].setBounds(394,182,430,34);
  labels[2].setBounds(256,290,130,34);channels[2].setBounds(394,290,430,34);
  labels[3].setBounds(256,332,130,34);channels[3].setBounds(394,332,430,34);
  positionLabel.setBounds(240,416,150,34);position.setBounds(394,416,430,34);
  manualLabel.setBounds(240,590,300,36);manualValue.setBounds(548,590,110,36);
   manualRoutingLabel.setBounds(240,452,150,24);manualRouting.setBounds(394,452,180,24);manualInsert.setBounds(590,452,230,24);
   confirmCalibration.setBounds(768,590,124,36);
  ping.setBounds(902,590,150,36);
 }
 void mouseDown(const juce::MouseEvent& e) override{
  if(juce::Rectangle<int>(250,474,26,26).contains(e.getPosition())){
   auto* par=processor.apvts.getParameter("hw_auto_latency");
   if(par!=nullptr){const bool cur=processor.apvts.getRawParameterValue("hw_auto_latency")->load()>0.5f;par->setValueNotifyingHost(cur?0.0f:1.0f);repaint();}
  }
 }
private:
 void applySelection(){
  ReaperRouting::Selection s;
  s.sendLeft=channels[0].getSelectedId()-1;s.sendRight=channels[1].getSelectedId()-1;
  s.returnLeft=channels[2].getSelectedId()-1;s.returnRight=channels[3].getSelectedId()-1;
  s.mono=false;
  const auto result=processor.applyHardwareSelection(s);
  message.setText(result.wasOk()?"Routing applied. Click Ping detect to measure and apply compensation.":result.getErrorMessage(),juce::dontSendNotification);
 }
 void applyManualDelay(){
  const auto text=manualValue.getText().trim().replaceCharacter(',','.');
  if(text.removeCharacters(".").isEmpty() || text.indexOfChar('.')!=text.lastIndexOfChar('.')){
   message.setText("Enter a numeric delay in samples.",juce::dontSendNotification);
   return;
  }
  if(auto* par=processor.apvts.getParameter("hw_insert"))par->setValueNotifyingHost(1.0f);
  const auto result=processor.setManualHardwareDelay(text.getDoubleValue(),false);
  message.setText(result.wasOk()?processor.getStatus():result.getErrorMessage(),juce::dontSendNotification);
 }
 void timerCallback() override {
   repaint();ping.setButtonText(processor.isPingInProgress()?"Cancel Ping":"Ping detect");const auto status=processor.getStatus();if(status!=lastStatus){lastStatus=status;message.setText(status,juce::dontSendNotification);}
   // Ports can become available after the panel opens (REAPER device/track
   // context ready later): refresh only on an actual change so we never
   // clobber an in-progress selection or a status message.
   const auto currentPorts=processor.getHardwarePorts();
   if(currentPorts.available!=ports.available||currentPorts.detail!=ports.detail)refreshPorts();
   const bool manualMode=!ports.available;
   manualRoutingLabel.setVisible(manualMode);manualRouting.setVisible(manualMode);manualInsert.setVisible(manualMode);
   manualRouting.setEnabled(manualMode);
   manualInsert.setEnabled(manualMode&&processor.isHardwareBusesReady());
   confirmCalibration.setVisible(processor.needsHardwareConfirmation());
   confirmCalibration.setEnabled(processor.isHardwareBusesReady());
  }
 juce::String lastStatus;
 void refreshPorts(){ports=processor.getHardwarePorts();const bool standalone=processor.wrapperType==juce::AudioProcessor::wrapperType_Standalone;device.setText(standalone?"Standalone: hardware insert needs a DAW with auxiliary buses; physical ports cannot be enumerated here.":ports.device.isEmpty()?ports.detail:ports.device,juce::dontSendNotification);auto s=processor.getHardwareSelection();int selected[]={s.sendLeft,s.sendRight,s.returnLeft,s.returnRight};
  for(size_t i=0;i<channels.size();++i){channels[i].clear();channels[i].addItemList(i<2?ports.outputs:ports.inputs,1);channels[i].setSelectedId(selected[i]+1,juce::dontSendNotification);channels[i].setTextWhenNothingSelected(ports.available?"Choose channel":standalone?"Unavailable in Standalone (needs DAW aux buses)":"Physical ports unavailable in this host");channels[i].setEnabled(ports.available);}
  message.setText(ports.detail,juce::dontSendNotification);
 }
 PrimoPreNamAudioProcessor& processor;ReaperRouting::Ports ports;
 juce::Label title,device,message,sendLabel,returnLabel,positionLabel,manualLabel,manualRoutingLabel;std::array<juce::Label,4> labels;std::array<juce::ComboBox,4> channels;
 juce::ComboBox manualRouting;
 juce::ToggleButton manualInsert{"Hardware Insert"};
 juce::TextButton confirmCalibration{"Confirm calibration"};
 juce::Slider send,returnGain;
 juce::ComboBox position;
 juce::TextEditor manualValue;
 juce::TextButton ping{"Ping detect"};
 std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> positionAttachment,manualRoutingAttachment;
 std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> manualInsertAttachment;
 std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sendAttachment,returnAttachment;
};
