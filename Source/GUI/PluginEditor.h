#pragma once
#include <JuceHeader.h>
#if JUCE_LINUX
 #include <juce_opengl/juce_opengl.h>
#endif
#include "../PluginProcessor.h"
#include "StudioLighting.h"
#include "ProfileAppearance.h"

class MetalLook final : public juce::LookAndFeel_V4 {
public:
 MetalLook();
 void drawButtonBackground(juce::Graphics&,juce::Button&,const juce::Colour&,bool,bool) override;
 juce::Font getTextButtonFont(juce::TextButton&,int) override;
 void drawComboBox(juce::Graphics&,int,int,bool,int,int,int,int,juce::ComboBox&) override;
 void drawToggleButton(juce::Graphics&,juce::ToggleButton&,bool,bool) override;
 void drawRotarySlider(juce::Graphics&,int,int,int,int,float,float,float,juce::Slider&) override;
 int getSliderThumbRadius(juce::Slider&) override;
 void drawLinearSlider(juce::Graphics&,int,int,int,int,float,float,float,const juce::Slider::SliderStyle,juce::Slider&) override;
private:
 juce::Image knobSilverImg,knobBlackImg,knobBlueImg,knobGoldImg,knobRedImg;
};

class PrimoPreNamAudioProcessorEditor : public juce::AudioProcessorEditor,private juce::Timer {
public:
 explicit PrimoPreNamAudioProcessorEditor(PrimoPreNamAudioProcessor&);
 ~PrimoPreNamAudioProcessorEditor() override;
 void paint(juce::Graphics&) override;
 void paintOverChildren(juce::Graphics&) override;
 void resized() override;
 void mouseDown(const juce::MouseEvent&) override;
 void mouseDrag(const juce::MouseEvent&) override;
 void mouseUp(const juce::MouseEvent&) override;
 juce::Rectangle<int> sectionHeaderBounds(int section)const;

 void setMeterPreviewStyle(int style){meterStyle=juce::jlimit(0,2,style);repaint();}
 juce::Image createMeterDesignPreview(int style);
 bool has3DAssets() const{return faceplate.isValid();}
 juce::Rectangle<int> outputFaderBounds() const;
 struct FrameCounts { uint64_t updates=0, paints=0; int rasterScale=1; };
 FrameCounts getFrameCounts() const { return {meterUpdates,editorPaints,faceplateScale}; }
 void setPaintObserver(std::function<void(double)> observer){paintObserver=std::move(observer);}
private:
 using SA=juce::AudioProcessorValueTreeState::SliderAttachment;
 using BA=juce::AudioProcessorValueTreeState::ButtonAttachment;
 struct Knob {std::unique_ptr<juce::Slider> control;std::unique_ptr<SA> attachment;juce::Rectangle<int> bounds;juce::String label;juce::Colour baseColour;};
 struct Toggle {std::unique_ptr<juce::ToggleButton> control;std::unique_ptr<BA> attachment;juce::Rectangle<int> bounds;};
 void knob(const char*,const char*,juce::Rectangle<int>,juce::Colour);
 void toggle(const char*,const char*,juce::Rectangle<int>,bool=false);
 void openLibrary(int=-1,bool=false);void openEqIR();void openInsertSettings();void openPresetMenu();void chooseNamRoot();
 void openLoaderMenu(int);void choose(int,bool=false,bool portable=false);void timerCallback() override;
 void drawFaceplate();
 void animateMeters(double);
 void updateSectionPositions();
 juce::Rectangle<int> relocate(juce::Rectangle<int>)const;
 std::array<int,7> sectionX{40,242,438,635,1044,1248,1454};
 PrimoPreNamAudioProcessor::SectionOrder visualOrder{0,1,2,3,4,5};
 std::array<juce::Component,6> dragHandles;
 int draggingSection=-1,dropSection=-1;

 bool sectionIsLight(int section) const;
 void applyProfileControls();
 PrimoPreNamAudioProcessor& processor;
 MetalLook look;
 juce::Image faceplate;
 int faceplateScale=1;
 uint64_t meterUpdates=0,editorPaints=0;
 std::function<void(double)> paintObserver;
 double lastPresentation=0;
 std::array<float,2> ladderDb{-100.f,-100.f};
 int meterStyle=1;
 float vuNeedle=-24.f,grNeedle=0.f;
 std::array<bool,7> sectionLights{true,true,true,true,true,true,true};
 std::unique_ptr<studio::IRDisplay> irDisplay;
 std::array<juce::Colour,4> profileFinishes{juce::Colour(0xff263c4a),juce::Colour(0xff314450),juce::Colour(0xff353534),juce::Colour(0xffc6b9a1)};
 std::array<juce::String,4> finishPaths;
 std::array<ProfileAppearance,4> appearances{profileAppearance({}, {},0),profileAppearance({}, {},1),profileAppearance({}, {},2),profileAppearance({}, {},3)};
 std::vector<Knob> knobs;
 std::vector<Toggle> toggles;
 std::array<juce::TextButton,5> loaders;
 juce::Label doubleCabWarning;
 juce::ComboBox quality;
 juce::ToggleButton fixedDriveLatency{"Fixed Drive latency"};
 std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> fixedDriveLatencyAttachment;
 std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> qualityAttachment;
 std::unique_ptr<juce::Component> tunerPanel;
 juce::TextButton limiterOptions{"MODE"};
 juce::TextButton fullscreen{"Full Screen"};
 juce::TextButton tunerButton{"TUNER"};
 juce::TextButton ioSettings{"INSERT"},clearClip{"RESET CLIP"},loudnessButton{"LUFS"};
 juce::TextButton save{"SAVE"},load{"LOAD"},factory{"Default"};
 juce::String saveCategory="Voce";
 juce::TextButton libraryButton{"NAM / IR LIBRARY"},eqIRButton{"EQ / IR"};
 juce::Component::SafePointer<juce::DialogWindow> libraryWindow,eqIRWindow;
 juce::VBlankAttachment meterPresentation{this,[this](double time){animateMeters(time);}};
#if JUCE_LINUX
 juce::OpenGLContext linuxRenderer;
#endif
 juce::Label status;
 std::unique_ptr<juce::FileChooser> chooser;
 JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PrimoPreNamAudioProcessorEditor)
};
