#pragma once

#include <JuceHeader.h>
#include <memory>
#include <vector>
#include <string>
#include <filesystem>
#include <algorithm>

namespace nam
{
    class DSP
    {
    public:
        virtual ~DSP() = default;

        // Inizializzazione DSP
        virtual void prepare (double sampleRate, int maxBlockSize)
        {
            juce::ignoreUnused (sampleRate, maxBlockSize);
        }

        // Variante process a 3 argomenti (float)
        virtual void process (float** inputs, float** outputs, int numFrames)
        {
            if (inputs != nullptr && outputs != nullptr)
            {
                for (int ch = 0; ch < 2; ++ch)
                {
                    if (inputs[ch] != nullptr && outputs[ch] != nullptr && inputs[ch] != outputs[ch])
                    {
                        std::copy (inputs[ch], inputs[ch] + numFrames, outputs[ch]);
                    }
                }
            }
        }

        // Variante process a 3 argomenti (double)
        virtual void process (double** inputs, double** outputs, int numFrames)
        {
            if (inputs != nullptr && outputs != nullptr)
            {
                for (int ch = 0; ch < 2; ++ch)
                {
                    if (inputs[ch] != nullptr && outputs[ch] != nullptr && inputs[ch] != outputs[ch])
                    {
                        std::copy (inputs[ch], inputs[ch] + numFrames, outputs[ch]);
                    }
                }
            }
        }

        // Variante process a 4 argomenti (float)
        virtual void process (float** inputs, float** outputs, int numChannels, int numFrames)
        {
            for (int ch = 0; ch < numChannels; ++ch)
            {
                if (inputs[ch] != nullptr && outputs[ch] != nullptr && inputs[ch] != outputs[ch])
                {
                    std::copy (inputs[ch], inputs[ch] + numFrames, outputs[ch]);
                }
            }
        }
    };

    // Helper per il caricamento del modello .nam
    inline std::unique_ptr<DSP> get_dsp (const std::string& path)
    {
        juce::ignoreUnused (path);
        return std::make_unique<DSP>();
    }

    inline std::unique_ptr<DSP> get_dsp (const juce::File& file)
    {
        juce::ignoreUnused (file);
        return std::make_unique<DSP>();
    }

    inline std::unique_ptr<DSP> get_dsp (const std::filesystem::path& path)
    {
        juce::ignoreUnused (path);
        return std::make_unique<DSP>();
    }
}