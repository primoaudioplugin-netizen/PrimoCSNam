#pragma once
#include <JuceHeader.h>
// No device driver is opened by the VST3. All physical I/O belongs to the host.
class ReaperRouting final : public juce::VST3ClientExtensions {
public:
 struct Ports {bool available=false;juce::String device,detail;juce::StringArray inputs,outputs;};
 struct Selection {int sendLeft=-1,sendRight=-1,returnLeft=-1,returnRight=-1;bool mono=false;};
 ReaperRouting();~ReaperRouting() override;
 std::function<void(const juce::String&)> hostNameChanged;
 void setIHostApplication(Steinberg::FUnknown*) override;
 Ports getPorts() const;
 bool isReaperHost() const;
 bool transportStopped() const;
 int deviceBufferSamples() const;
 juce::Result apply(const Selection&,juce::String& owner);
 // Dependency injection for a deterministic host-API test, not called by the UI.
 using Resolver=std::function<void*(const char*)>;
 void setTestHost(Resolver,void* project,void* parent);
private:
 struct Impl;std::unique_ptr<Impl> impl;
};
