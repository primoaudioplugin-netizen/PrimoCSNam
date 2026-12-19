#pragma once
#include <JuceHeader.h>
#include "PrimoSkin.h"

namespace studio {
inline void paintOfficialPlaque(juce::Graphics& graphics, juce::Rectangle<int> area){
 const auto source=juce::ImageCache::getFromMemory(PrimoSkin::PrimoPlaque_png,PrimoSkin::PrimoPlaque_pngSize);
 const auto plate=source.getClippedImage({0,136,2172,394});
 juce::Graphics::ScopedSaveState saved(graphics);
 graphics.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
 graphics.drawImageWithin(plate,area.getX(),area.getY(),area.getWidth(),area.getHeight(),juce::RectanglePlacement::centred);
}
}
