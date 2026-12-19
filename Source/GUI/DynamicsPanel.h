#pragma once
#include "../PluginProcessor.h"
class DynamicsPanel final : public juce::Component,private juce::Timer {
public:
 explicit DynamicsPanel(PrimoPreNamAudioProcessor& p):processor(p){
  enabled.setButtonText("Compressor enabled");addAndMakeVisible(enabled);toggle=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.apvts,"dyn_enabled",enabled);
  const char* ids[]={"dyn_threshold","dyn_ratio","dyn_attack","dyn_release","dyn_knee","dyn_makeup","dyn_mix"};const char* names[]={"Threshold dBFS","Ratio : 1","Attack ms","Release ms","Knee dB","Makeup dB","Parallel mix %"};
  for(int i=0;i<7;++i){auto slider=std::make_unique<juce::Slider>();slider->setSliderStyle(juce::Slider::LinearHorizontal);slider->setTextBoxStyle(juce::Slider::TextBoxRight,false,90,24);addAndMakeVisible(*slider);sliders.push_back(std::move(slider));labels[(size_t)i].setText(names[i],juce::dontSendNotification);addAndMakeVisible(labels[(size_t)i]);attachments.push_back(std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.apvts,ids[i],*sliders.back()));}
  note.setText("Stereo-linked peak compressor, zero lookahead.\nIndependent DSP stage after EQ/NAM EQ and before Console/Drive.\nNAM compressor captures keep their fixed response; enabling this stage adds a second compressor.\nGain reduction excludes makeup gain. This is not a true-peak limiter.",juce::dontSendNotification);addAndMakeVisible(note);setSize(720,540);startTimerHz(20);
 }
 ~DynamicsPanel() override{stopTimer();}
 void resized() override{enabled.setBounds(20,42,300,30);for(int i=0;i<7;++i){int y=82+i*39;labels[(size_t)i].setBounds(20,y,150,30);sliders[(size_t)i]->setBounds(170,y,getWidth()-190,30);}note.setBounds(20,410,getWidth()-40,115);}
 void paint(juce::Graphics& g) override{g.fillAll(juce::Colour(0xff20272a));g.setColour(juce::Colours::gold);g.setFont(20);g.drawText("PrimoCSNam DYNAMICS",20,8,getWidth()-40,28,juce::Justification::centredLeft);auto track=juce::Rectangle<float>(20,368,(float)getWidth()-40,27);g.setColour(juce::Colours::black);g.fillRoundedRectangle(track,4);g.setColour(juce::Colour(0xffb77720));g.fillRoundedRectangle(track.withWidth(track.getWidth()*juce::jlimit(0.0f,1.0f,processor.getGainReductionDb()/24)),4);g.setColour(juce::Colours::ivory);g.setFont(16);g.drawText("Gain reduction: -"+juce::String(processor.getGainReductionDb(),1)+" dB",track.toNearestInt(),juce::Justification::centred);}
private:
 void timerCallback() override{repaint();}
 PrimoPreNamAudioProcessor& processor;juce::ToggleButton enabled;juce::Label note;std::array<juce::Label,7> labels;std::vector<std::unique_ptr<juce::Slider>> sliders;
 std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> attachments;std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> toggle;
};
