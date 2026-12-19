#pragma once
#include "DriveFinish.h"

// Visual interpretation of identifiable hardware, not a claim about capture
// settings or editable controls inside a NAM model. No DSP parameters change.
struct ProfileAppearance {
 juce::Colour panel,knob,accent;
 juce::String family;
 int grip=0; // 0 satin inset, 1 smooth, 2 moulded, 3 bakelite
 float grain=1.4f;
 bool light() const{return panel.getPerceivedBrightness()>0.54f;}
};
inline ProfileAppearance profileAppearance(juce::String path,juce::String gear,int slot){
 const juce::Colour defaults[]={juce::Colour(0xff263c4a),juce::Colour(0xff314450),juce::Colour(0xff353534),juce::Colour(0xffc6b9a1)};
 ProfileAppearance p{defaults[juce::jlimit(0,3,slot)],juce::Colour(0xffc1bcb0),juce::Colour(0xffb4a486),"PRIMO",0,1.4f};
 if(path.isEmpty())return p;
 const juce::File file(path);
 auto identity=(gear+" "+file.getParentDirectory().getFileName()+" "+file.getFileNameWithoutExtension()).toLowerCase();
 for(auto dash:{juce::juce_wchar('-'),juce::juce_wchar('_'),juce::juce_wchar(0x2011),juce::juce_wchar(0x2013)})identity=identity.replaceCharacter(dash,' ');
 auto has=[&](const char* s){return identity.containsWholeWord(s);};
 auto set=[&](const char* family,juce::uint32 panel,juce::uint32 knob,juce::uint32 accent,int grip,float grain){p={juce::Colour(panel),juce::Colour(knob),juce::Colour(accent),family,grip,grain};};
 // Specific variants precede family rules. Whole words avoid DS-10 -> DS-1.
 if(has("ds 1")||has("ds1"))set("BOSS DS-1",0xffbf5726,0xff242827,0xffe5cba4,2,0.55f);
 else if(has("sd 1")||has("sd1"))set("BOSS SD-1",0xffc6a53a,0xff252927,0xff514d35,2,0.55f);
 else if(has("bd 2")||has("bd2")||has("blues driver"))set("BOSS BD-2",0xff285d91,0xff252927,0xffd6d9cf,2,0.55f);
 else if(has("mt 2")||has("metal zone"))set("BOSS MT-2",0xff24272a,0xff252927,0xffcf702c,2,0.55f);
 else if(has("neve")||has("1073")){if(has("tape")||has("silk"))set("NEVE SILK",0xff414348,0xff8e3029,0xffbda779,3,1.1f);else set("NEVE",0xff344957,0xff933631,0xffb4c5c7,2,1.1f);}
 else if(has("api"))set("API",0xff24394c,0xff343b41,0xffb4c8d6,3,1.25f);
 else if(has("avalon"))set("AVALON",0xffbabdb7,0xffb2b8b6,0xff8b6e34,1,1.8f);
 else if(has("610")||has("610b"))set("UA 610",0xff272b2d,0xff282a28,0xffc5b990,3,0.7f);
 else if(has("manley")||has("massive passive"))set("MANLEY",0xff303e5a,0xffa3a9ad,0xffbdc1c8,1,1.6f);
 else if(has("pultec"))set("PULTEC",0xff294c69,0xff292d2c,0xffd0d7ce,3,1.3f);
 else if(has("ssl")||has("4000g")||has("4000"))set("SSL",0xff454b4d,0xff566d72,0xffb2c5bc,2,0.8f);
 else if(has("studer"))set("STUDER",0xffb8b6aa,0xff303535,0xff9b3f32,3,1.6f);
 else if(has("revox"))set("REVOX",0xffb5b9b6,0xff303535,0xff486e7c,3,1.7f);
 else if(has("tascam"))set("TASCAM",0xff454b50,0xff333a3c,0xffb67a44,2,0.8f);
 else if(has("ts9")||has("tube screamer"))set("TUBE SCREAMER",0xff37774c,0xff292d2a,0xffd6dfbd,2,0.6f);
 else if(has("centaur"))set("CENTAUR",0xffa28a50,0xff30332b,0xffdfcf94,2,1.5f);
 else if(has("sovtek")&&has("muff"))set("SOVTEK MUFF",0xff4f5b3e,0xff292d2a,0xffc8c3a2,2,0.75f);
 else if(has("big muff")||has("bigmuff"))set("BIG MUFF",0xffadae9f,0xff252928,0xffa12c28,3,1.4f);
 else if(has("rat")||has("rat2"))set("RAT",0xff252829,0xff2b2f2d,0xffd3d1b4,2,0.75f);
 else if(has("sansamp"))set("SANSAMP",0xff272b2a,0xffbab8a5,0xffc7ab62,1,0.7f);
 else if(has("darkglass"))set("DARKGLASS",0xff353e40,0xffa6b0ad,0xff95b6c6,1,1.7f);
 else if(has("marshall")||has("plexi"))set("MARSHALL",0xff9c895b,0xffb5a071,0xffe2d6ac,1,1.6f);
 else if(has("blackstar"))set("BLACKSTAR",0xff272c30,0xffb6b9b6,0xffdadbd3,1,1.1f);
 else if(has("brunetti"))set("BRUNETTI",0xff30373f,0xffbabebd,0xff6b92a6,1,1.3f);
 else if(has("gallien")||has("krueger"))set("GALLIEN KRUEGER",0xff343c42,0xffb4b9ba,0xff8b9ca6,1,1.2f);
 else if(has("fender"))set("FENDER",0xff282d2c,0xff292e2b,0xffd6d5be,3,0.7f);
 else if(has("orange"))set("ORANGE",0xffb4672d,0xff34372f,0xffd7d4ae,2,0.7f);
 else if(has("vox"))set("VOX",0xff51443a,0xff34322b,0xffbdac78,3,0.7f);
 else {p.panel=namProfileFinish(path,p.panel);p.family="LIBRARY / NEUTRAL";}
 return p;
}
