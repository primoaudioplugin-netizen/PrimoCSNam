#pragma once
#include <JuceHeader.h>

class ParametricEQ {
public:
    void prepare(const juce::dsp::ProcessSpec& spec) {
        sampleRate = spec.sampleRate;
        lowShelf.prepare(spec);
        peakMid.prepare(spec);
        highShelf.prepare(spec);
        updateCoefficients();
    }

    void setBandParameters(float lowFreq, float lowGainDb,
                           float midFreq, float midGainDb, float midQ,
                           float highFreq, float highGainDb) {
        lFreq = lowFreq; lGain = lowGainDb;
        mFreq = midFreq; mGain = midGainDb; mQ = midQ;
        hFreq = highFreq; hGain = highGainDb;
        updateCoefficients();
    }

    void process(juce::dsp::AudioBlock<float>& block) {
        juce::dsp::ProcessContextReplacing<float> context(block);
        lowShelf.process(context);
        peakMid.process(context);
        highShelf.process(context);
    }

    void reset() {
        lowShelf.reset();
        peakMid.reset();
        highShelf.reset();
    }

private:
    void updateCoefficients() {
        if (sampleRate <= 0.0) return;

        *lowShelf.state  = *juce::dsp::IIR::Coefficients<float>::makeLowShelf(sampleRate, lFreq, 0.707f, juce::Decibels::decibelsToGain(lGain));
        *peakMid.state   = *juce::dsp::IIR::Coefficients<float>::makePeakFilter(sampleRate, mFreq, mQ, juce::Decibels::decibelsToGain(mGain));
        *highShelf.state = *juce::dsp::IIR::Coefficients<float>::makeHighShelf(sampleRate, hFreq, 0.707f, juce::Decibels::decibelsToGain(hGain));
    }

    double sampleRate = 44100.0;
    float lFreq = 100.0f, lGain = 0.0f;
    float mFreq = 1000.0f, mGain = 0.0f, mQ = 1.0f;
    float hFreq = 8000.0f, hGain = 0.0f;

    juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>, juce::dsp::IIR::Coefficients<float>> lowShelf;
    juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>, juce::dsp::IIR::Coefficients<float>> peakMid;
    juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>, juce::dsp::IIR::Coefficients<float>> highShelf;
};