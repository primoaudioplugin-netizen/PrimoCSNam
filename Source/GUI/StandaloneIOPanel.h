#pragma once
#include "PluginEditor.h"

#if JUCE_MAC
bool primoMicrophoneAccessDenied();
#endif

class StandaloneIOPanel final : public juce::Component,private juce::Timer
{
public:
 StandaloneIOPanel(juce::AudioDeviceManager& manager,juce::Value& mute)
  : devices(manager), muteInput(mute), selector(manager,0,2,1,2,false,false,false,false)
 {
  setLookAndFeel(&look);
  for(auto* c:std::array<juce::Component*,6>{&title,&summary,&monitor,&help,&selector,&separator})
   addAndMakeVisible(*c);
  title.setText("I/O  /  STANDALONE",juce::dontSendNotification);
  title.setFont(juce::Font(juce::FontOptions("Bahnschrift",27,juce::Font::bold)));
  monitor.onClick=[this]{muteInput.setValue(!(bool)muteInput.getValue());refresh();};
  help.setText("Software monitoring plays the input processed by PrimoCSNam.\nFor direct monitoring, turn software monitoring off and use your audio interface's mixer or controls.",juce::dontSendNotification);
  separator.setText("SCHEDA AUDIO  /  DRIVER, PORTE E BUFFER",juce::dontSendNotification);
  separator.setColour(juce::Label::textColourId,juce::Colour(0xfff0cb87));
  setSize(650,690);
  refresh();startTimerHz(5);
 }
 ~StandaloneIOPanel() override {stopTimer();setLookAndFeel(nullptr);}
 void resized() override
 {
  auto area=getLocalBounds().reduced(22);
  title.setBounds(area.removeFromTop(36));summary.setBounds(area.removeFromTop(26));
  monitor.setBounds(area.removeFromTop(40).removeFromLeft(245));
  help.setBounds(area.removeFromTop(55));area.removeFromTop(12);
  separator.setBounds(area.removeFromTop(26));selector.setBounds(area);
 }
 void paint(juce::Graphics& g) override
 {
  g.fillAll(juce::Colour(0xff1c2225));
  g.setGradientFill({juce::Colour(0xff3c4d56),0,0,juce::Colour(0xff23292c),0,195,false});
  g.fillRect(1,1,getWidth()-2,195);
  studio::relief(g,getLocalBounds().toFloat(),true);
  g.setColour(juce::Colour(0xff8b7960));
  g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1),5,1);
  g.drawHorizontalLine(193,20,(float)getWidth()-20);
 }
private:
 void timerCallback() override {refresh();}
 void refresh()
 {
  const bool muted=(bool)muteInput.getValue();
  monitor.setToggleState(!muted,juce::dontSendNotification);
  monitor.setButtonText(muted?"MONITOR SOFTWARE  OFF":"MONITOR SOFTWARE  ON");
  if(auto* device=devices.getCurrentAudioDevice())
   summary.setText(device->getTypeName()+"  /  "+device->getName()+"  /  "+juce::String(device->getCurrentSampleRate(),0)+" Hz",juce::dontSendNotification);
  else summary.setText("Nessun dispositivo audio attivo",juce::dontSendNotification);
#if JUCE_MAC
  if(primoMicrophoneAccessDenied())
#else
  if(juce::RuntimePermissions::isRequired(juce::RuntimePermissions::recordAudio) &&
     !juce::RuntimePermissions::isGranted(juce::RuntimePermissions::recordAudio))
#endif
   summary.setText("Ingresso audio senza permesso microfono. Controlla le impostazioni di privacy.",juce::dontSendNotification);
 }
 juce::AudioDeviceManager& devices;
 juce::Value muteInput;
 MetalLook look;
 juce::AudioDeviceSelectorComponent selector;
 juce::Label title,summary,help,separator;
 juce::ToggleButton monitor;
};
