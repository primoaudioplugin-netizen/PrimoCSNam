#pragma once
#include <JuceHeader.h>
#include "PrimoSkin.h"

inline juce::Colour namDriveFinish(juce::String identity)
{
 identity=identity.toLowerCase();
 for(auto dash:{juce::juce_wchar('-'),juce::juce_wchar(0x2011),juce::juce_wchar(0x2013)})
  identity=identity.replaceCharacter(dash,' ');
 auto has=[&](const char* text){return identity.containsWholeWord(text);};
 if(has("ds 1")||has("ds1")||has("ds 1w"))return juce::Colour(0xffa94e22);
 if(has("sd 1")||has("sd1")||has("sd 1w"))return juce::Colour(0xff82601d);
 if(has("bd 2")||has("bd2")||has("bd 2w")||has("blues driver"))return juce::Colour(0xff254d86);
 if(has("mt 2")||has("metal zone"))return juce::Colour(0xff3b313c);
 if(has("ts9")||has("tube screamer"))return juce::Colour(0xff37644a);
 if(has("centaur"))return juce::Colour(0xff75613c);
 if(has("big muff"))return juce::Colour(0xff703338);
 return juce::Colour(0xff353534);
}

// Resolve the curated capture palette only when the loaded path changes.
// Unknown captures retain the section's readable default finish.
inline juce::Colour namProfileFinish(juce::String path,juce::Colour fallback)
{
 if(path.isEmpty())return fallback;
 static const auto library=juce::JSON::parse(juce::String::fromUTF8(PrimoSkin::library_json,PrimoSkin::library_jsonSize));
 path=path.replaceCharacter('\\','/');
 if(auto* files=library["files"].getArray())for(auto entry:*files){
  auto relative=entry["path"].toString();auto hex=entry["colour"].toString();
  if(entry["kind"].toString()=="NAM"&&hex.length()==6&&(path==relative||path.endsWithIgnoreCase("/"+relative)))
   return juce::Colour::fromString("ff"+hex);
 }
 return fallback;
}
