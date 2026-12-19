#pragma once
#include <JuceHeader.h>

class FilterModule {
public:
    void prepare(const juce::dsp::ProcessSpec& spec) {
        sampleRate = spec.sampleRate;
        hpf.prepare(spec);
        lpf.prepare(spec);
        updateFilters();
    }

    void setParameters(float hpfFreq, float lpfFreq) {
        hpfCutoff = juce::jlimit(10.0f, 1000.0f, hpfFreq);
        lpfCutoff = juce::jlimit(1000.0f, 22000.0f, lpfFreq);
        updateFilters();
    }

    void process(juce::dsp::AudioBlock<float>& block) {
        juce::dsp::ProcessContextReplacing<float> context(block);
        hpf.process(context);
        lpf.process(context);
    }

    void reset() {
        hpf.reset();
        lpf.reset();
    }

private:
    void updateFilters() {
        if (sampleRate <= 0.0) return;

        // Coefficienti per HPF e LPF del secondo ordine (12 dB/oct)
        *hpf.state = *juce::dsp::IIR::Coefficients<float>::makeHighPass(sampleRate, hpfCutoff);
        *lpf.state = *juce::dsp::IIR::Coefficients<float>::makeLowPass(sampleRate, lpfCutoff);
    }

    double sampleRate = 44100.0;
    float hpfCutoff = 20.0f;
    float lpfCutoff = 20000.0f;

    juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>, juce::dsp::IIR::Coefficients<float>> hpf;
    juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>, juce::dsp::IIR::Coefficients<float>> lpf;
};