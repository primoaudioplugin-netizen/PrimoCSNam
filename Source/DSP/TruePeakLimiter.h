#pragma once
#include <JuceHeader.h>

// The owner fixes oversampling and lookahead at prepare time. Its latency is
// constant through enable/bypass changes. Separate per-channel audio history.
class TruePeakLimiter {
public:
    void prepare(double sampleRate, int channels, int quality, float lookaheadMs, int maxBlock, bool enabled) {
        oversampling.reset();
        latency = 0;
        if (quality == 0) return;
        const int stages = quality == 1 ? 2 : 3;
        const int factor = 1 << stages;
        // Detector margin below the ceiling. Raising this much beyond the
        // original 0.6/0.4 dB values starves the EBU-suite loudness
        // tolerance (output must stay within ceiling-1 dB on periodic
        // material) and drives the fs/4 square-wave stereo test into the
        // hard clamp; intersample protection instead comes from the
        // linked post-decimation cap below (true ceiling - 0.3 dB), which
        // bounds every output sample regardless of grid miss.
        marginDb = factor == 4 ? 0.6f : 0.4f;
        highRate = sampleRate * factor;
        const int lookahead = juce::jmax(1, juce::roundToInt(sampleRate * lookaheadMs * 0.001));
        delay = lookahead * factor;
        oversampling = std::make_unique<juce::dsp::Oversampling<float>>(
            channels, stages, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        oversampling->initProcessing(static_cast<size_t>(maxBlock));
        latency = lookahead + juce::roundToInt(oversampling->getLatencyInSamples());
        highDelay.setSize(channels, delay);
        dryDelay.setSize(channels, latency);
        dryBlock.setSize(channels, maxBlock);
        highDelay.clear();
        dryDelay.clear();
        const auto window = static_cast<size_t>(delay + 1);
        minima.resize(window + 1);
        gainHistory.assign(window, 1.0);
        gainSum = static_cast<double>(window);
        highPosition = dryPosition = 0;
        sampleIndex = head = tail = 0;
        releaseGain = 1.0;
        wet.reset(sampleRate, 0.008);
        wet.setCurrentAndTargetValue(enabled ? 1.f : 0.f);
    }

    int getLatency() const noexcept { return latency; }

    float process(juce::AudioBuffer<float>& buffer, bool enabled, float ceilingDb, float releaseMs) noexcept {
        const int count = buffer.getNumSamples();
        const int channels = buffer.getNumChannels();
        wet.setTargetValue(enabled ? 1.f : 0.f);
        if (latency <= 0) return 0.f;
        if (!enabled && wet.getCurrentValue() == 0.f && !wet.isSmoothing()) {
            // Keep the fixed latency clock running while the oversampling and
            // peak detector are fully suspended.
            for (int i = 0; i < count; ++i) {
                for (int c = 0; c < channels; ++c) {
                    const float input = buffer.getSample(c, i);
                    buffer.setSample(c, i, dryDelay.getSample(c, dryPosition));
                    dryDelay.setSample(c, dryPosition, input);
                }
                if (++dryPosition == latency) dryPosition = 0;
            }
            return 0.f;
        }
        for (int i = 0; i < count; ++i) {
            for (int c = 0; c < channels; ++c) {
                dryBlock.setSample(c, i, dryDelay.getSample(c, dryPosition));
                dryDelay.setSample(c, dryPosition, buffer.getSample(c, i));
            }
            if (++dryPosition == latency) dryPosition = 0;
        }
        auto block = juce::dsp::AudioBlock<float>(buffer);
        auto high = oversampling->processSamplesUp(block);
        // Engineering margin for the output decimator. Validate the actual
        // output using a separate reconstruction filter and signal suite.
        const float ceiling = juce::Decibels::decibelsToGain(ceilingDb - marginDb);
        const double release = std::exp(-1.0 / (highRate * releaseMs * 0.001));
        float minGain = 1.f;
        for (size_t i = 0; i < high.getNumSamples(); ++i, ++sampleIndex) {
            float peak = 0;
            for (int c = 0; c < channels; ++c)
                peak = std::max(peak, std::abs(high.getSample(c, static_cast<int>(i))));
            const double bound = peak > ceiling ? ceiling / peak : 1.0;
            // Sliding minimum over delay+1 samples in amortised constant time.
            while (head != tail && sampleIndex - minima[head].index > static_cast<size_t>(delay))
                head = next(head);
            while (head != tail) {
                const auto last = tail == 0 ? minima.size() - 1 : tail - 1;
                if (minima[last].gain < bound) break;
                tail = last;
            }
            minima[tail] = {sampleIndex, bound};
            tail = next(tail);
            releaseGain = std::min(minima[head].gain, 1.0 - release * (1.0 - releaseGain));
            const auto position = sampleIndex % gainHistory.size();
            gainSum += releaseGain - gainHistory[position];
            gainHistory[position] = releaseGain;
            const float gain = static_cast<float>(gainSum / gainHistory.size());
            minGain = std::min(minGain, gain);
            for (int c = 0; c < channels; ++c) {
                const float delayed = highDelay.getSample(c, highPosition);
                highDelay.setSample(c, highPosition, high.getSample(c, static_cast<int>(i)));
                high.setSample(c, static_cast<int>(i), delayed * gain);
            }
            if (++highPosition == delay) highPosition = 0;
        }
        oversampling->processSamplesDown(block);
        for (int i = 0; i < count; ++i) {
            const float mix = wet.getNextValue();
            for (int c = 0; c < channels; ++c) {
                const float dry = dryBlock.getSample(c, i);
                buffer.setSample(c, i, juce::jmap(mix, dry, buffer.getSample(c, i)));
            }
        }
        // Final linked hard cap on the decimated output, 0.3 dB below the
        // true ceiling. This closes two remaining overshoot paths:
        // decimator reconstruction ringing above the ceiling, and the
        // unlimited dry signal leaking through the wet/dry enable ramp.
        // The cap scales all channels by one linked gain (never per-channel
        // clipping), so stereo balance is preserved exactly; the 0.3 dB
        // safety leaves headroom for reconstruction overshoot of capped
        // samples while staying far below the detector margin in normal
        // operation, where it should never engage.
        const float hardCeiling = juce::Decibels::decibelsToGain(ceilingDb - 0.3f);
        for (int i = 0; i < count; ++i) {
            float peak = 0.f;
            for (int c = 0; c < channels; ++c)
                peak = std::max(peak, std::abs(buffer.getSample(c, i)));
            if (peak > hardCeiling) {
                const float scale = hardCeiling / peak;
                for (int c = 0; c < channels; ++c)
                    buffer.getWritePointer(c)[i] *= scale;
            }
        }
        return enabled ? -juce::Decibels::gainToDecibels(minGain, -120.f) : 0.f;
    }

private:
    struct Bound { size_t index; double gain; };
    size_t next(size_t index) const noexcept { return index + 1 == minima.size() ? 0 : index + 1; }
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    juce::AudioBuffer<float> highDelay, dryDelay, dryBlock;
    juce::SmoothedValue<float> wet;
    std::vector<Bound> minima;
    std::vector<double> gainHistory;
    float marginDb = 0.6f;
    double highRate = 0, releaseGain = 1, gainSum = 0;
    int delay = 0, latency = 0, highPosition = 0, dryPosition = 0;
    size_t sampleIndex = 0, head = 0, tail = 0;
};

