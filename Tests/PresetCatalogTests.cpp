#include "PluginProcessor.h"
#include "GUI/PluginEditor.h"
#include "GUI/LibraryPanel.h"
#include "GUI/DriveFinish.h"
#include <iostream>
#include <set>
static void require(bool x,const char* msg){if(!x)throw std::runtime_error(msg);}
int main(int argc,char** argv){juce::ScopedJuceInitialiser_GUI init;try{
 auto entries=PrimoPreNamAudioProcessor::getPresetCatalog();require(entries.size()==415,"expected 408 factory + 7 personal recipes");
 PrimoPreNamAudioProcessor p;p.prepareToPlay(48000,64);auto originalRoot=p.getNamLibraryRoot();
 const auto presetRoot=argc>3?juce::File(juce::String(argv[3])):originalRoot;
 auto scratch=argc>1?juce::File(juce::String(argv[1])):juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("PrimoPresetTests");require(scratch.createDirectory().wasOk(),"cannot create test output");
 p.setNamLibraryRoot(scratch.getChildFile("missing-library"));auto before=p.getPresetDisplayName();require(p.applyCatalogPreset(0).failed()&&p.getPresetDisplayName()==before,"missing model changed current preset");p.setNamLibraryRoot(presetRoot);
 std::set<std::string> ids,categories,used;int standard=0,personal=0;juce::MidiBuffer midi;
 for(int i=0;i<entries.size();++i){auto e=entries[i];require(ids.insert(e["id"].toString().toStdString()).second,"duplicate catalog ID");categories.insert(e["category"].toString().toStdString());if(auto* cats=e["categories"].getArray())for(auto& c:*cats)categories.insert(c.toString().toStdString());if(e["origin"].toString()=="Personali")++personal;else ++standard;
  if(auto* params=e["params"].getDynamicObject())for(auto& prop:params->getProperties()){auto* parameter=p.apvts.getParameter(prop.name.toString());require(parameter!=nullptr,"unknown catalog parameter");float x=(float)prop.value;auto r=parameter->getNormalisableRange();require(std::isfinite(x)&&x>=r.start&&x<=r.end,"out of range catalog parameter");}
  auto result=p.applyCatalogPreset(i);if(result.failed())throw std::runtime_error(result.getErrorMessage().toStdString());require(p.getPresetDisplayName()==e["name"].toString(),"preset display label stale");
  for(int s=0;s<4;++s){auto rel=e["models"][s].toString();if(rel.isNotEmpty()){used.insert(rel.toStdString());require(p.getModelInfo(s).state==PrimoPreNamAudioProcessor::ModelState::ready,"actual NAM did not load");}else require(p.getModelInfo(s).state==PrimoPreNamAudioProcessor::ModelState::bypass,"empty slot retained prior model");}
  const bool hasIR=e["ir"].toString().isNotEmpty();
  require(p.getIRInfo().state==(hasIR?PrimoPreNamAudioProcessor::ModelState::ready:PrimoPreNamAudioProcessor::ModelState::bypass),"IR recall mismatch");
  // Fresh histories with preset values, then stream unequal stereo signals through every full chain.
  p.prepareToPlay(48000,64);juce::AudioBuffer<float> signal(2,64);float maximum=0;auto start=juce::Time::getHighResolutionTicks();
  for(int block=0;block<32;++block){for(int n=0;n<64;++n){float t=(float)(block*64+n);signal.setSample(0,n,0.05f*std::sin(t*0.0576f));signal.setSample(1,n,0.03f*std::sin(t*0.091f));}p.processBlock(signal,midi);for(int c=0;c<2;++c)for(int n=0;n<64;++n){float x=signal.getSample(c,n);require(std::isfinite(x),"nonfinite audio with user NAM");maximum=std::max(maximum,std::abs(x));}}
  auto elapsed=juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks()-start);
  require(maximum>1e-8f,"silent catalog chain");if(e["origin"].toString()=="Guitar"||e["origin"].toString()=="Guitar Bus")require(maximum<1.0f,"new guitar preset clips probe");require(p.apvts.getRawParameterValue("hw_insert")->load()==0,"catalog enabled hardware");
  auto folder=scratch.getChildFile(e["origin"].toString()).getChildFile(e["category"].toString());require(folder.createDirectory().wasOk(),"cannot create preset folder");auto file=folder.getChildFile(e["id"].toString()+".primo");require(p.savePreset(file),"preset export failed");
  if(hasIR){p.clearIR();require(p.loadPreset(file)&&p.getIRInfo().state==PrimoPreNamAudioProcessor::ModelState::ready,"exported IR preset failed to reload");}
  std::cout<<"PASS preset "<<i+1<<"/"<<entries.size()<<" "<<e["name"].toString()<<" | peak "<<maximum<<" | PDC "<<p.getTotalPdcLatency()<<" | elapsed/realtime % "<<100*elapsed/(2048.0/48000.0)<<std::endl;
 }
 require(standard==408&&personal==7&&categories.size()==18&&used.size()>=110,"catalog coverage mismatch");
 // A real external container through the streaming rate adapter.
 require(p.applyCatalogPreset(0).wasOk(),"container rate test load");p.prepareToPlay(44100,64);require(p.getInternalLatencySamples()>0,"48k container at 44.1k did not report adapter PDC");
 PrimoPreNamAudioProcessor reference;reference.setNamLibraryRoot(presetRoot);require(reference.applyCatalogPreset(0).wasOk(),"reference container load");reference.prepareToPlay(44100,64);juce::AudioBuffer<float> silence(2,64);juce::AudioBuffer<float> rateSignal(2,64);float ratePeak=0;for(int b=0;b<40;++b){for(int n=0;n<64;++n){rateSignal.setSample(0,n,0.02f*std::sin((float)(b*64+n)*0.1f));rateSignal.setSample(1,n,0);}silence.clear();reference.processBlock(silence,midi);p.processBlock(rateSignal,midi);for(int n=0;n<64;++n){require(std::isfinite(rateSignal.getSample(0,n)),"container rate adapter invalid");require(std::abs(rateSignal.getSample(1,n)-silence.getSample(1,n))<1e-6f,"container rate adapter crosstalk");ratePeak=std::max(ratePeak,std::abs(rateSignal.getSample(0,n)));}}require(ratePeak>1e-8f,"silent rate-adapted container");p.prepareToPlay(48000,64);
 // Actual file format roundtrip and selected-root relocation, without copying NAM weights.
 auto relPreset=scratch.getChildFile("Standard/Voce/standard-voce-1.primo");p.resetPreset();require(p.loadPreset(relPreset),"exported .primo cannot reload");require(p.getPresetDisplayName()=="Voce - Avalon pulita","roundtrip name failed");
 auto custom=scratch.getChildFile("Custom test.primo");require(p.saveUserPreset(custom,"Keys-Synth"),"custom save failed");juce::MemoryBlock bytes;require(custom.loadFileAsData(bytes),"custom bytes missing");auto xml=juce::AudioProcessor::getXmlFromBinary(bytes.getData(),(int)bytes.getSize());require(xml&&xml->getStringAttribute("presetCategory")=="Keys-Synth"&&xml->getStringAttribute("presetOrigin")=="Utente","custom category not saved");
 p.setNamLibraryRoot(scratch.getChildFile("missing-library"));before=p.getPresetDisplayName();require(!p.loadPreset(relPreset)&&p.getPresetDisplayName()==before,"file load ignored selected root or changed state on failure");p.setNamLibraryRoot(presetRoot);
 if(argc>2){for(int i=0;i<entries.size();++i)if(entries[i]["id"].toString()=="guitar-00-puliti"){require(p.applyCatalogPreset(i).wasOk(),"preview preset failed");break;}std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());editor->setSize(1774,886);juce::Thread::sleep(60);juce::Timer::callPendingTimersSynchronously();auto shot=editor->createComponentSnapshot(editor->getLocalBounds());juce::FileOutputStream stream{juce::File(juce::String(argv[2]))};stream.setPosition(0);stream.truncate();juce::PNGImageFormat png;require(png.writeImageToStream(shot,stream),"screenshot failed");}
 require(namProfileFinish("Neve 1073/Neve 1073 Line 0.nam",juce::Colours::red)==juce::Colour(0xff263c4a),"Neve palette mismatch");
 require(namProfileFinish("Studer A807 (Pushed)/Studer A807 L.nam",juce::Colours::red)==juce::Colour(0xffc6b9a1),"Studer palette mismatch");
 if(argc>2){LibraryPanel panel(p);panel.setSize(1100,700);juce::File file{juce::String(argv[2])};juce::FileOutputStream stream(file.getSiblingFile("PrimoPreNam-2.3.0-Library.png"));stream.setPosition(0);stream.truncate();juce::PNGImageFormat png;require(png.writeImageToStream(panel.createComponentSnapshot(panel.getLocalBounds()),stream),"library preview failed");}
 if(argc>3)std::cout<<"PASS: 415 catalog presets with temporary deterministic NAM/IR fixtures, finite stereo DSP, missing-root rollback, categorized export/restore and hardware off. Production model audio still requires the installed library.\n";
 else std::cout<<"PASS: 415 catalog presets, 18 categories, 110+ actual NAM files, finite non-silent stereo DSP, strict missing-root rollback, categorized .primo export/restore, user save metadata, hardware off. Sound character requires listening on real sources.\n";
 }catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<std::endl;return 1;}return 0;}
