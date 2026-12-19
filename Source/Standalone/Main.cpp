#include <JuceHeader.h>
#include "HardwareLoopProbe.h"
#include "../GUI/StandaloneIOPanel.h"
#include "../GUI/PluginEditor.h"
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

class PrimoStandaloneWindow final : public juce::StandaloneFilterWindow {
public:
 using juce::StandaloneFilterWindow::StandaloneFilterWindow;
 void resized() override {
  auto* content=getContentComponent();
  if(!content || !isFullScreen()){
   if(content)content->setTransform({});
   juce::StandaloneFilterWindow::resized();
   if(content)windowedContent=content->getLocalBounds();
   return;
  }
  if(windowedContent.isEmpty())windowedContent=content->getLocalBounds();
  const auto area=getContentComponentBorder().subtractedFrom(getLocalBounds());
  if(area.isEmpty() || windowedContent.isEmpty())return;
  content->setBounds(windowedContent);
  content->setTransform(juce::RectanglePlacement(juce::RectanglePlacement::centred)
                         .getTransformToFit(windowedContent.toFloat(),area.toFloat()));
 }
 void childBoundsChanged(juce::Component* child) override {
  if(!isFullScreen())juce::StandaloneFilterWindow::childBoundsChanged(child);
 }
 juce::Rectangle<int> windowedContent;
 bool keyPressed(const juce::KeyPress& key) override {
  if(key == juce::KeyPress::F11Key || (isFullScreen() && key == juce::KeyPress::escapeKey)){
   setFullScreen(!isFullScreen());
   return true;
  }
  return juce::StandaloneFilterWindow::keyPressed(key);
 }
};

class PrimoStandaloneApp final : public juce::JUCEApplication {
public:
 const juce::String getApplicationName() override { return "PrimoCSNam"; }
 const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
 bool moreThanOneInstanceAllowed() override { return false; }
 void anotherInstanceStarted(const juce::String&) override {if(window)window->toFront(true);}
 void initialise(const juce::String& arguments) override {
  juce::StringArray args;
  args.addTokens(arguments,true);
  args.removeEmptyStrings();
 #if JUCE_WINDOWS && JUCE_ASIO
  if(args.size()==2 && args[0]=="--check-audient-loop"){
   bool ok=false;
   const auto result=verifyAudientLoop(ok);
   const bool written=juce::File(args[1].unquoted()).replaceWithText(result);
   setApplicationReturnValue(ok && written?0:1);
   quit();
   return;
  }
 #endif
  const bool extended=args.size()==2 && args[0]=="--check-render-extended";
  const bool renderCheck=extended || (args.size()==2 && args[0]=="--check-render");
  const bool windowCheck=(args.size()==2 || args.size()==3) && args[0]=="--check-window";
  const bool moveCheck=(args.size()==2 || args.size()==3) && args[0]=="--check-fullscreen-move";
  const bool check=renderCheck || windowCheck || moveCheck;
  if((windowCheck || moveCheck) && args.size()==3) checkDisplay=args[2].getIntValue();
  if(check){report=juce::File(args[1].unquoted());report.replaceWithText("Avvio standalone\n");}
  juce::PropertiesFile::Options options;
  options.applicationName="PrimoPreNam Standalone 2";
  options.folderName="PrimoAudio";options.filenameSuffix=".settings";
  options.osxLibrarySubFolder="Application Support";
  const auto previous=options.getDefaultFile();
  options.applicationName="PrimoCSNam Standalone";
  const auto current=options.getDefaultFile();
  if(!check && previous.existsAsFile() && !current.exists()){
   juce::TemporaryFile staging(current);
   if(!previous.copyFileTo(staging.getFile()) || !staging.overwriteTargetFileWithTemporary())
    options.applicationName="PrimoPreNam Standalone 2";
  }
  if(!check)properties.setStorageParameters(options);
  auto holder=std::make_unique<juce::StandalonePluginHolder>(check?nullptr:properties.getUserSettings(),false,juce::String{},nullptr,juce::Array<juce::StandalonePluginHolder::PluginInOuts>{},false);
  if(check)report.appendText("Motore audio inizializzato\n");
  auto* primo=static_cast<PrimoPreNamAudioProcessor*>(holder->processor.get());
  primo->openStandaloneIO=[this](juce::Component& editor){
   if(ioWindow){ioWindow->toFront(true);return;}
   juce::DialogWindow::LaunchOptions options;
   options.dialogTitle="PrimoCSNam - I/O";
   options.componentToCentreAround=&editor;
   auto viewport=std::make_unique<juce::Viewport>();
   viewport->setViewedComponent(new StandaloneIOPanel(window->getDeviceManager(),window->pluginHolder->getMuteInputValue()),true);
   const auto* display=juce::Desktop::getInstance().getDisplays().getDisplayForRect(editor.getScreenBounds());
   auto area=display?display->userArea:juce::Rectangle<int>(800,600);
   viewport->setSize(juce::jlimit(200,680,area.getWidth()-44),juce::jlimit(180,710,area.getHeight()-80));
   options.content.setOwned(viewport.release());
   options.dialogBackgroundColour=juce::Colour(0xff1c2225);
   options.escapeKeyTriggersCloseButton=true;
   options.useNativeTitleBar=true;
   options.resizable=true;
   ioWindow=options.launchAsync();
  };
  window=std::make_unique<PrimoStandaloneWindow>(getApplicationName()+" "+getApplicationVersion(),juce::Colour(0xff202b30),std::move(holder));
  if(check)report.appendText("Finestra creata\n");
  window->setVisible(true);
 #if JUCE_WINDOWS
  if(auto* peer=window->getPeer()){
   const auto engines=peer->getAvailableRenderingEngines();
   for(int i=0;i<engines.size();++i)
    if(engines[i].containsIgnoreCase("Direct2D")){peer->setCurrentRenderingEngine(i);break;}
  }
 #endif
  if(renderCheck)juce::Timer::callAfterDelay(750,[this,extended]{checkRender(extended);});
  else if(moveCheck)juce::Timer::callAfterDelay(350,[this]{checkFullscreenMove();});
  else if(check)juce::Timer::callAfterDelay(350,[this]{checkWindow();});
 }
 void systemRequestedQuit() override {
  if(window)window->pluginHolder->savePluginState();
  if(juce::ModalComponentManager::getInstance()->cancelAllModalComponents()){
   juce::Timer::callAfterDelay(100,[]{if(auto* app=juce::JUCEApplicationBase::getInstance())app->systemRequestedQuit();});
  }else quit();
 }
 void shutdown() override {if(ioWindow)delete ioWindow.getComponent();window.reset();properties.saveIfNeeded();}
private:
 juce::File report;
 void checkRender(bool extended){
  auto* editor=dynamic_cast<PrimoPreNamAudioProcessorEditor*>(window->getAudioProcessor()->getActiveEditor());
  auto* peer=window->getPeer();
  if(!editor || !peer){report.appendText("FAIL editor or renderer missing\n");setApplicationReturnValue(1);quit();return;}
  const auto engines=peer->getAvailableRenderingEngines();
  const auto index=peer->getCurrentRenderingEngine();
  const auto renderer=engines[index];
  const auto counts=editor->getFrameCounts();
  const auto start=juce::Time::getMillisecondCounterHiRes();
  juce::Component::SafePointer<PrimoPreNamAudioProcessorEditor> safe(editor);
  auto intervals=std::make_shared<std::vector<double>>();
  if(extended){
   intervals->reserve(4096);
   editor->setPaintObserver([intervals,previous=0.0](double now) mutable {
    if(previous>0)intervals->push_back(now-previous);
    previous=now;
   });
  }
  juce::Timer::callAfterDelay(extended?30000:3000,[this,safe,renderer,counts,start,extended,intervals]{
   if(!safe){setApplicationReturnValue(1);quit();return;}
   safe->setPaintObserver({});
   const auto end=safe->getFrameCounts();
   const double seconds=(juce::Time::getMillisecondCounterHiRes()-start)*0.001;
   report.appendText("Renderer: "+renderer+"\n"
     +"Seconds: "+juce::String(seconds,3)+"\n"
     +"Animation callbacks/s: "+juce::String(double(end.updates-counts.updates)/seconds,2)+"\n"
     +"Editor paint calls/s: "+juce::String(double(end.paints-counts.paints)/seconds,2)+"\n"
     +"Faceplate cache scale: "+juce::String(end.rasterScale)+"x\n");
   bool active=end.updates>counts.updates && end.paints>counts.paints;
   if(extended){
    std::sort(intervals->begin(),intervals->end());
    active=active && !intervals->empty();
    if(!intervals->empty()){
     const auto p95=static_cast<size_t>(std::ceil(0.95*intervals->size()))-1;
     const auto slow=std::count_if(intervals->begin(),intervals->end(),[](double ms){return ms>33.4;});
     report.appendText("Paint intervals: "+juce::String(static_cast<int>(intervals->size()))
       +"\nPaint interval p95 ms: "+juce::String((*intervals)[p95],2)
       +"\nPaint interval max ms: "+juce::String(intervals->back(),2)
       +"\nPaint intervals over 33.4 ms: "+juce::String(static_cast<int>(slow))+"\n");
    }
   }
   for(int width:{3840,5120}){
    if(!extended && width==3840)continue;
    const auto snapshot=safe->createComponentSnapshot(safe->getLocalBounds(),true,(float)width/safe->getWidth());
    const auto hiDpi=safe->getFrameCounts().rasterScale;
    const auto height=juce::roundToInt((double)width*safe->getHeight()/safe->getWidth());
    report.appendText("Snapshot: "+juce::String(snapshot.getWidth())+" x "+juce::String(snapshot.getHeight())
       +"\nSnapshot faceplate cache scale: "+juce::String(hiDpi)+"x\n");
    active=active && snapshot.isValid() && std::abs(snapshot.getWidth()-width)<=1
          && std::abs(snapshot.getHeight()-height)<=1 && hiDpi==3;
   }
   setApplicationReturnValue(active?0:1);
   quit();
  });
 }
 void checkFullscreenMove(){
  const auto& displays=juce::Desktop::getInstance().getDisplays();
  if(juce::isPositiveAndBelow(checkDisplay-1,displays.displays.size())){
   auto bounds=window->getBounds();
   bounds.setCentre(displays.displays.getReference(checkDisplay-1).userArea.getCentre());
   window->setBounds(bounds);
  }
  const auto before=window->getScreenBounds();
  const auto* start=displays.getDisplayForRect(before);
  if(!start || displays.displays.size()<2){
   report.appendText("Servono almeno due display attivi.\n");
   setApplicationReturnValue(2);
   quit();
   return;
  }
  window->toFront(true);
  window->setFullScreen(true);
  report.appendText("READY "+window->getScreenBounds().toString()+"\n");
  juce::Timer::callAfterDelay(9500,[this,before,initial=start->totalArea]{
   const auto& displaysNow=juce::Desktop::getInstance().getDisplays();
   const auto final=window->getScreenBounds();
   const auto* destination=displaysNow.getDisplayForRect(final);
   const auto* editor=window->getAudioProcessor()->getActiveEditor();
   const bool full=window->isFullScreen();
   const bool moved=destination && destination->totalArea!=initial;
   const bool fits=destination && final==destination->totalArea;
   const bool panel=editor && final.contains(editor->getScreenBounds())
       && std::abs(editor->getScreenBounds().toFloat().getAspectRatio()-1774.f/886.f)<0.015f;
   window->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
   const auto restored=window->getScreenBounds();
   const bool escaped=!window->isFullScreen() && restored==before;
   report.appendText("FINAL "+final.toString()+" ripristino="+restored.toString()
       +" moved="+juce::String(static_cast<int>(moved))
       +" full="+juce::String(static_cast<int>(full))
       +" fits="+juce::String(static_cast<int>(fits))
       +" panel="+juce::String(static_cast<int>(panel))
       +" escaped="+juce::String(static_cast<int>(escaped))+"\n");
   setApplicationReturnValue(moved && full && fits && panel && escaped?0:1);
   quit();
  });
 }
 int checkDisplay=0;
 void checkWindow(){
  juce::StringArray lines;
  bool ok=true;
  auto verify=[&](bool result,const juce::String& text){ok=ok&&result;lines.add((result?"PASS ":"FAIL ")+text);report.appendText(lines[lines.size()-1]+"\n");};
  auto* editor=window->getAudioProcessor()->getActiveEditor();
  verify(window->isShowing() && window->getPeer()!=nullptr && editor,"avvio autonomo "+getApplicationVersion());
  if(editor){
   auto findButton=[&](const juce::String& name)->juce::Button*{
    for(auto* c:editor->getChildren())if(auto* b=dynamic_cast<juce::Button*>(c))
     if(b->getComponentID()==name || b->getButtonText()==name)return b;
    return nullptr;
   };
   auto* button=findButton("standalone_fullscreen");
   verify(button && button->isShowing(),"comando visibile");
   if(button){
    const auto originalBounds=window->getBounds();
    const auto& displays=juce::Desktop::getInstance().getDisplays().displays;
    lines.add("Display rilevati: "+juce::String(displays.size()));
    for(int index=0;index<displays.size();++index){
     const auto& display=displays.getReference(index);
     const auto tag="display "+juce::String(index+1);
     auto requested=originalBounds.withSizeKeepingCentre(
         juce::jmin(originalBounds.getWidth(),display.userArea.getWidth()),
         juce::jmin(originalBounds.getHeight(),display.userArea.getHeight()));
     requested.setCentre(display.userArea.getCentre());
     window->setBounds(requested);
     const auto before=window->getScreenBounds();
     verify(display.totalArea.contains(before.getCentre()),tag+" posizionamento");
     const auto f11=window->keyPressed(juce::KeyPress(juce::KeyPress::F11Key));
     const auto actual=window->getScreenBounds();
     const auto panel=editor->getScreenBounds();
     lines.add(tag+" scale="+juce::String(display.scale,3)+" atteso="+display.totalArea.toString()
                       +" effettivo="+actual.toString()+" editor="+panel.toString());
     verify(f11 && window->isFullScreen() && actual==display.totalArea,tag+" fullscreen F11");
     verify(actual.contains(panel) && std::abs(panel.toFloat().getAspectRatio()-1774.f/886.f)<0.015f,
            tag+" editor proporzionato e interamente visibile");
     const auto escape=window->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
     verify(escape && !window->isFullScreen() && window->getScreenBounds()==before,tag+" ripristino Esc");
    }
    window->setBounds(originalBounds);
    if(checkDisplay!=0){
     verify(juce::isPositiveAndBelow(checkDisplay-1,displays.size()),"display richiesto disponibile");
     if(juce::isPositiveAndBelow(checkDisplay-1,displays.size())){
      auto requested=originalBounds;
      requested.setCentre(displays.getReference(checkDisplay-1).userArea.getCentre());
      window->setBounds(requested);
     }
    }
    button->onClick();
    verify(window->isFullScreen(),"entrata a schermo intero");
    auto screen=window->getScreenBounds(), panel=editor->getScreenBounds();
    lines.add("Window "+screen.toString()+" editor "+panel.toString());
    verify(screen.contains(panel) && std::abs(panel.toFloat().getAspectRatio()-1774.f/886.f)<0.015f,"proporzioni e pannello interamente sullo schermo");
    for(auto* child:editor->getChildren())
     if(child->isShowing() && child->isEnabled() && (dynamic_cast<juce::Button*>(child)||dynamic_cast<juce::Slider*>(child)||dynamic_cast<juce::ComboBox*>(child)))
      verify(screen.contains(child->getScreenBounds()),"accesso "+child->getName()+" "+child->getComponentID());
    for(auto pair:{std::make_pair("NAM / IR LIBRARY","PrimoCSNam - Library NAM / IR"),std::make_pair("EQ / IR","PrimoCSNam - EQ / IR"),std::make_pair("I/O","PrimoCSNam - I/O")}){
     auto* opener=findButton(pair.first);
     if(opener && opener->onClick)opener->onClick();
     juce::DialogWindow* dialog=nullptr;
     for(int i=0;i<juce::TopLevelWindow::getNumTopLevelWindows();++i){
      auto* w=juce::TopLevelWindow::getTopLevelWindow(i);
      if(w->getName()==pair.second)dialog=dynamic_cast<juce::DialogWindow*>(w);
     }
     if(dialog)lines.add(juce::String(pair.second)+" bounds="+dialog->getScreenBounds().toString());
     verify(dialog && dialog->isShowing() && screen.contains(dialog->getScreenBounds()),pair.second);
     if(dialog)dialog->exitModalState(0);
    }
    button->onClick();
    verify(!window->isFullScreen(),"uscita con lo stesso comando");
   }
  }
  bool wrote=report.replaceWithText(lines.joinIntoString("\n"));
  setApplicationReturnValue(ok&&wrote?0:1);
  quit();
 }
 juce::Component::SafePointer<juce::DialogWindow> ioWindow;
 juce::ApplicationProperties properties;
 std::unique_ptr<juce::StandaloneFilterWindow> window;
};
START_JUCE_APPLICATION(PrimoStandaloneApp)


