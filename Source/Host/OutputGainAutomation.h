#pragma once
#include <array>

namespace juce { class AudioProcessor; class AudioProcessorParameter; }

struct OutputGainEvents {
 void* queue=nullptr;
 int size=0;
 bool (*read)(void*,int,int&,double&)=nullptr;
};

juce::AudioProcessorParameter* primoOutputGainParameter(juce::AudioProcessor*);
void primoSetOutputGainEvents(juce::AudioProcessor*,OutputGainEvents);


// The queues are borrowed from the host for one audio block.
struct CarverAutomation {
 struct ParameterEvents {
  juce::AudioProcessorParameter* parameter=nullptr;
  OutputGainEvents events;
  float finalValue=0;
 };
 static constexpr const char* ids[]={"carver_advanced","carver_dynamic","carver_mode",
  "carver_boxiness","carver_recovery","carver_threshold_db","carver_attack_ms","carver_release_ms","carver_q","drive_quality","section_order"};
 std::array<ParameterEvents, std::size(ids)> parameters{};
 void (*apply)(juce::AudioProcessorParameter&,float)=nullptr;
 int count=0;
};

void primoSetCarverAutomation(juce::AudioProcessor*,const CarverAutomation*);
