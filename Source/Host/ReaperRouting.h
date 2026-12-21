#pragma once
#include <JuceHeader.h>
#include <pluginterfaces/base/funknown.h>
// Mirror of the Cockos IReaperHostApplication ABI
// (https://github.com/justinfrankel/reaper-sdk/blob/main/sdk/reaper_vst3_interfaces.h).
// Declared once here so the product code and the routing tests share a single
// vtable layout instead of relying on two independently declared mirror
// classes staying slot-compatible across translation units.
class ReaperApplication : public Steinberg::FUnknown {
public:
 virtual void* PLUGIN_API getReaperApi(Steinberg::CStringA)=0;
 virtual void* PLUGIN_API getReaperParent(Steinberg::uint32)=0;
 virtual void* PLUGIN_API reaperExtended(Steinberg::uint32,void*,void*)=0;
};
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
