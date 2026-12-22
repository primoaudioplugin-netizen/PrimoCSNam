#pragma once

#include "../PluginProcessor.h"

#include "PluginEditor.h"

#include "PrimoSkin.h"

#include "OfficialPlaque.h"

#include "Tone3000Api.h"

#include <cstdlib>

#include <functional>

#include <unordered_map>

class LibraryPanel final : public juce::Component,public juce::FileDragAndDropTarget,private juce::ListBoxModel,private juce::Timer {

public:

 explicit LibraryPanel(PrimoPreNamAudioProcessor& p,int target=-1,bool ampsOnly=false):processor(p),list("Library",this){

  setLookAndFeel(&look);search.setComponentID("local_library_search");search.setTextToShowWhenEmpty("Search name, family, category or path",juce::Colours::grey);search.onTextChange=[this]{filter();};

  type.addItemList({"All formats","NAM","IR WAV / AIFF","TIR / WMIR (external)"},1);type.setSelectedId(target==4?3:target>=0?2:1);type.onChange=[this]{filter();};

  category.addItem("All instruments/functions",1);category.setSelectedId(1);category.onChange=[this]{filter();};

  slot.addItemList({"NAM: Input","NAM: Carver EQ","NAM: Drive / Amp","NAM: Tape / Output"},1);slot.setSelectedId(target>=0&&target<4?target+1:1);

  for(auto* c:std::array<juce::Component*,8>{&search,&type,&category,&slot,&list,&load,&refresh,&details})addAndMakeVisible(c);

  for(auto* c:std::array<juce::Component*,8>{&localTab,&cloudTab,&openCloud,&importModel,&cloudInfo,&keepTone,&cancelTone,&cloudGear})addChildComponent(c);

  localTab.setClickingTogglesState(false);cloudTab.setClickingTogglesState(false);

  localTab.onClick=[this]{showCloud(false);};cloudTab.onClick=[this]{showCloud(true);};

  cloudGear.addItemList({"Tutte le categorie","Amplificatore + cassa","Testata","Pedale","Outboard"},1);

  cloudGear.setSelectedId(1,juce::dontSendNotification);

  cloudGear.setTitle("Categoria catalogo Tone3000");

  openCloud.onClick=[this] {

   if(!toneCatalogUrl(cloudGear.getSelectedId()).launchInDefaultBrowser())

    cloudInfo.setText("Cannot open the browser. Visit tone3000.com/search.",juce::dontSendNotification);

  };

  importModel.onClick=[this]{importTone();};

  addChildComponent(cloudQuery);

  addChildComponent(cloudFind);

  cloudQuery.setTextToShowWhenEmpty("Search a NAM profile",juce::Colours::grey);

  cloudQuery.setInputRestrictions(120);

  cloudQuery.onReturnKey=[this]{loadCloudLibrary(1,true);};

  cloudFind.onClick=[this]{loadCloudLibrary(1,true);};

  cloudGear.onChange=[this]{loadCloudLibrary(1,true);};

  for(auto* c:std::array<juce::Component*,7>{&cloudLogin,&cloudAccount,&cloudCollection,&cloudResults,&cloudPage,&cloudPrevious,&cloudNext})addChildComponent(c);

  cloudCollection.addItemList({"Preferiti","Creati","Scaricati","Catalogo pubblico"},1);

  cloudCollection.setSelectedId(1,juce::dontSendNotification);

  cloudCollection.onChange=[this]{loadCloudLibrary(1,true);};

  cloudLogin.onClick=[this]{toggleCloudLogin();};

  cloudPrevious.onClick=[this]{loadCloudLibrary(pageNumber-1);};

  cloudNext.onClick=[this]{loadCloudLibrary(pageNumber+1);};

  addChildComponent(cloudArchitecture);

  addChildComponent(cloudModels);

  addChildComponent(cloudTags);

  cloudTags.setTitle("Tag del profilo Tone3000");

  addChildComponent(cloudDownload);

  cloudArchitecture.addItemList({"A1 Legacy","A2","Custom"},1);

  cloudArchitecture.setSelectedId(2,juce::dontSendNotification);

  cloudModels.setTextWhenNothingSelected("Select a NAM model");

  cloudResults.onChange=[this]{loadCloudModels();};

  cloudArchitecture.onChange=[this]{loadCloudModels();};

  cloudModels.onChange=[this]{refreshCloudAccount();};

  cloudDownload.onClick=[this]{downloadCloudModel();};

  keepTone.onClick=[this]{endPreview(true);};cancelTone.onClick=[this]{endPreview(false);};

  cloudInfo.setText(cloudInstructions(),juce::dontSendNotification);

  showCloud(false);

  list.setRowHeight(50);load.onClick=[this]{loadSelected();};refresh.onClick=[this]{scan();};

  auto json=juce::JSON::parse(juce::String::fromUTF8(PrimoSkin::library_json,PrimoSkin::library_jsonSize));if(auto* a=json["files"].getArray())entries=*a;indexedRoot=processor.getNamLibraryRoot();auto cached=juce::JSON::parse(cacheFile(indexedRoot));if(cached["root"].toString()==indexedRoot.getFullPathName())if(auto* a=cached["files"].getArray())entries=*a;rebuildCategories();if(ampsOnly)category.setSelectedId(2,juce::dontSendNotification);filter();setSize(1000,650);startTimerHz(5);

 }

 ~LibraryPanel() override{stopTimer();processor.finishModelPreview(previewToken,false);++scanTicket;scanner.removeAllJobs(true,-1);list.setModel(nullptr);setLookAndFeel(nullptr);}

 void resized() override{

  localTab.setBounds(15,14,132,34);cloudTab.setBounds(155,14,132,34);

  search.setBounds(15,61,getWidth()-30,32);auto row=getLocalBounds().reduced(15,0).withY(101).withHeight(30);

  refresh.setBounds(row.removeFromRight(135));row.removeFromRight(10);

  slot.setBounds(row.removeFromRight(205));row.removeFromRight(10);

  type.setBounds(row.removeFromLeft(175));row.removeFromLeft(10);

  category.setBounds(row);

  list.setBounds(15,141,getWidth()-30,juce::jmax(0,getHeight()-301));

  details.setBounds(15,getHeight()-150,getWidth()-210,140);

  load.setBounds(getWidth()-185,getHeight()-100,170,40);

  cloudInfo.setBounds(23,61,juce::jmax(0,getWidth()-265),75);

  cloudGear.setBounds(27,147,215,34);

  openCloud.setBounds(254,147,185,34);

  importModel.setBounds(27,199,210,40);

  keepTone.setBounds(27,253,185,40);cancelTone.setBounds(225,253,185,40);

  cloudLogin.setBounds(27,325,190,34);

  cloudAccount.setBounds(227,322,juce::jmax(0,getWidth()-250),70);

  cloudCollection.setBounds(27,404,190,34);

  cloudResults.setBounds(227,404,juce::jmax(0,getWidth()-252),34);

  cloudPrevious.setBounds(27,452,90,30);cloudNext.setBounds(127,452,90,30);

  cloudPage.setBounds(227,452,180,30);

  cloudArchitecture.setBounds(417,452,112,30);

  cloudModels.setBounds(539,452,juce::jmax(0,getWidth()-562),30);

  cloudDownload.setBounds(451,199,215,40);

  cloudTags.setBounds(451,246,juce::jmax(0,getWidth()-475),58);

  cloudFind.setBounds(getWidth()-118,147,94,34);

  cloudQuery.setBounds(451,147,juce::jmax(0,getWidth()-581),34);

 }

 static const char* toneGear(int categoryId){

  constexpr std::array<const char*,5> gears{"","amp-cab","amp","pedal","outboard"};

  return gears[(size_t)juce::jlimit(0,4,categoryId-1)];

 }

 static juce::URL toneCatalogUrl(int categoryId){

  const auto gear=toneGear(categoryId);

  juce::URL catalog("https://www.tone3000.com/search");

  return *gear?catalog.withParameter("gears",gear):catalog;

 }

 bool isInterestedInFileDrag(const juce::StringArray& files) override{

  return cloudTab.getToggleState() && previewToken==0 && files.size()==1

      && juce::File::isAbsolutePath(files[0]) && juce::File(files[0]).hasFileExtension("nam");

 }

 void filesDropped(const juce::StringArray& files,int,int) override{

  if(isInterestedInFileDrag(files))previewTone(juce::File(files[0]),slot.getSelectedId()-1);

 }

 void paint(juce::Graphics& g) override{

  g.fillAll(juce::Colour(0xff182122));studio::relief(g,getLocalBounds().toFloat(),true);

  {

   juce::ColourGradient goldFrame(juce::Colour(0xffdcb469),0,0,juce::Colour(0xff8a6428),(float)getWidth(),(float)getHeight(),false);

   goldFrame.addColour(0.5,juce::Colour(0xffc49a4a));

   g.setGradientFill(goldFrame);

   g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(7),8,11);

   g.setColour(juce::Colour(0xff0a0805));g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1.5f),10,3);

   g.setColour(juce::Colours::white.withAlpha(0.35f));g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(13),6,1.5f);

   g.setColour(juce::Colours::black.withAlpha(0.45f));g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(3.5f),9,2);

  }

  studio::paintOfficialPlaque(g,{getWidth()-240,8,224,45});

 }

private:

 static juce::String cloudInstructions(){

  return "Apri il catalogo nel browser, scarica un .NAM e trascinalo qui o scegli Importa. Provalo nello slot selezionato e conferma per conservarlo.";

 }

 void endPreview(bool keep){

  processor.finishModelPreview(previewToken,keep);

  previewToken=0;

  refreshPreviewControls();

  cloudInfo.setText(cloudInstructions(),juce::dontSendNotification);

 }

 void refreshPreviewControls(){

  importModel.setEnabled(previewToken==0);

  slot.setEnabled(previewToken==0);

  keepTone.setEnabled(processor.isModelPreviewActive(previewToken));

  cancelTone.setEnabled(previewToken!=0);

  cloudDownload.setEnabled(!cloudBusy && previewToken==0 && cloudModels.getSelectedId()>0);

 }

 void showCloud(bool cloud){

  if(!cloud && previewToken!=0)endPreview(false);

  localTab.setVisible(true);cloudTab.setVisible(true);

  localTab.setToggleState(!cloud,juce::dontSendNotification);cloudTab.setToggleState(cloud,juce::dontSendNotification);

  for(auto* component:std::array<juce::Component*,7>{&search,&type,&category,&list,&load,&refresh,&details})component->setVisible(!cloud);

  for(auto* component:std::array<juce::Component*,6>{&openCloud,&importModel,&cloudInfo,&keepTone,&cancelTone,&cloudGear})component->setVisible(cloud);

  refreshPreviewControls();

  refreshCloudAccount();

 }

 void previewTone(const juce::File& file,int selectedSlot){

  if(previewToken!=0 || !file.existsAsFile() || !file.hasFileExtension("nam"))return;

  previewToken=processor.previewModelAsync(selectedSlot,file);

  refreshPreviewControls();

 }

 void importTone(){

  const int selectedSlot=slot.getSelectedId()-1;

  cloudChooser=std::make_unique<juce::FileChooser>("Seleziona un modello Tone3000",juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Downloads"),"*.nam");

  juce::Component::SafePointer<LibraryPanel> safe(this);

  cloudChooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles,[safe,selectedSlot](const juce::FileChooser& dialog){

   if(!safe || !safe->cloudTab.getToggleState())return;

   safe->previewTone(dialog.getResult(),selectedSlot);

  });

 }

 void timerCallback() override{

  if(!accessToken.isEmpty()){

   const double now=cloudNow();

   // Renew proactively shortly before expiry (120 s, or 10% of short
   // lifetimes) when the server issued a refresh token, so a search
   // session is not dropped mid-work at the one-hour cliff. On any
   // refresh failure we fall through to the previous expiry behaviour.
   const double lead=tokenLifetime>0?juce::jmin(120.0,tokenLifetime*0.1):120.0;

   if(!cloudBusy && !cloudRefreshInFlight && !cloudRefreshToken.isEmpty() && now>=tokenDeadline-lead)

    refreshCloudSession();

   else if(now>=tokenDeadline){

    clearCloudSession();

    cloudAccount.setText("Session expired. Sign in again.",juce::dontSendNotification);

    refreshCloudAccount();

   }

  }

  if(!device.secret.isEmpty() && cloudNow()>=deviceDeadline){

   clearCloudSession();

   cloudAccount.setText("Code expired. Start a new sign-in.",juce::dontSendNotification);

   refreshCloudAccount();

  }

  if(!cloudBusy && !device.secret.isEmpty() && cloudNow()>=nextPoll)

   pollCloudLogin();

  if(previewToken!=0){

   refreshPreviewControls();

   cloudInfo.setText(processor.getStatus(),juce::dontSendNotification);

  }

  if(indexedRoot!=processor.getNamLibraryRoot()){indexedRoot=processor.getNamLibraryRoot();entries.clear();rebuildCategories();filter();details.setText("Library root changed. Click Rescan root to index this folder.",juce::dontSendNotification);}if(scanning.load())refresh.setButtonText("Scanning...");else refresh.setButtonText("Rescan root");}

 using CloudCallback=std::function<void(primo::tone::Reply)>;

 static double cloudNow(){return juce::Time::getMillisecondCounterHiRes()/1000.0;}

 void cloudRequest(juce::URL url,juce::String token,bool post,CloudCallback done){

  const auto ticket=++cloudTicket;

  cloudBusy=true;

  refreshCloudAccount();

  juce::Component::SafePointer<LibraryPanel> safe(this);

  cloudWorker.addJob([safe,ticket,url=std::move(url),token=std::move(token),post,done=std::move(done)]() mutable {

   auto reply=primo::tone::request(url,token,post);

   juce::MessageManager::callAsync([safe,ticket,reply=std::move(reply),done=std::move(done)]() mutable {

    if(!safe || ticket!=safe->cloudTicket)return;

    safe->cloudBusy=false;

    done(std::move(reply));

    safe->refreshCloudAccount();

   });

  });

 }

 void refreshCloudAccount(){

  const bool cloud=cloudTab.getToggleState(), authenticated=accessToken.isNotEmpty();

  cloudTags.setVisible(cloud && authenticated && cloudTags.getText().isNotEmpty());

  cloudLogin.setVisible(cloud);cloudAccount.setVisible(cloud);

  for(auto* c:std::array<juce::Component*,10>{&cloudCollection,&cloudResults,&cloudPage,&cloudPrevious,&cloudNext,&cloudQuery,&cloudFind,&cloudArchitecture,&cloudModels,&cloudDownload})

   c->setVisible(cloud&&authenticated);

  cloudLogin.setButtonText(authenticated?"Disconnetti":(!device.secret.isEmpty()?"Annulla accesso":"Accedi a Tone3000"));

  cloudLogin.setEnabled(!cloudBusy || authenticated || !device.secret.isEmpty());

  cloudCollection.setEnabled(!cloudBusy);

  cloudGear.setEnabled(!cloudBusy);

  cloudFind.setEnabled(!cloudBusy);

  cloudArchitecture.setEnabled(!cloudBusy && cloudResults.getSelectedId()>0);

  cloudModels.setEnabled(!cloudBusy && !cloudModelRows.empty());

  cloudDownload.setEnabled(!cloudBusy && previewToken==0 && cloudModels.getSelectedId()>0);

  cloudQuery.setEnabled(!cloudBusy);

  cloudResults.setEnabled(!cloudBusy && !cloudTones.empty());

  cloudPrevious.setEnabled(!cloudBusy && pageNumber>1);

  cloudNext.setEnabled(!cloudBusy && pageNumber<pageCount);

 }

 void clearCloudSession(){

  ++cloudTicket;cloudBusy=false;device={};accessToken.clear();cloudRefreshToken.clear();tokenLifetime=0;cloudRefreshInFlight=false;

  cloudTones.clear();cloudResults.clear(juce::dontSendNotification);

  clearCloudModels();

  pageNumber=pageCount=1;

 }

 void toggleCloudLogin(){

  if(!accessToken.isEmpty() || !device.secret.isEmpty()){

   clearCloudSession();cloudAccount.setText({},juce::dontSendNotification);refreshCloudAccount();

   return;

  }

  if(clientId.isEmpty()){

   cloudAccount.setText("Sign-in not configured in this build. Set PRIMOCSNAM_TONE3000_CLIENT_ID or rebuild with -DPRIMO_TONE3000_CLIENT_ID=<public id>.",juce::dontSendNotification);

   return;

  }

  cloudAccount.setText("Requesting sign-in code...",juce::dontSendNotification);

  cloudRequest(primo::tone::deviceUrl(clientId),{},true,[this](auto reply){

   device=primo::tone::deviceCode(reply);

   if(device.secret.isEmpty()){

    cloudAccount.setText("Could not obtain a code from Tone3000.",juce::dontSendNotification);

    return;

   }

   const double now=cloudNow();

   nextPoll=now+device.interval;deviceDeadline=now+device.expires;

   juce::URL(juce::String(primo::tone::origin)+"/activate").launchInDefaultBrowser();

   cloudAccount.setText("Enter code "+device.visible+" at tone3000.com/activate.",juce::dontSendNotification);

  });

 }

 void pollCloudLogin(){

  cloudRequest(primo::tone::tokenUrl(clientId,device.secret),{},true,[this](auto reply){

   switch(primo::tone::pollState(reply)){

    case primo::tone::PollState::success:

     accessToken=reply.body["access_token"].toString();

     tokenLifetime=static_cast<int>(reply.body["expires_in"]);

     tokenDeadline=cloudNow()+tokenLifetime;

     // Captured only when the server issues one; empty otherwise, in
     // which case the session still expires at tokenDeadline as before.
     cloudRefreshToken=primo::tone::refreshToken(reply);

     device={};

     loadCloudLibrary(1,true);

     return;

    case primo::tone::PollState::slowDown:

     device.interval+=5;

     [[fallthrough]];

    case primo::tone::PollState::pending:

     nextPoll=cloudNow()+device.interval;

     return;

    default:

     clearCloudSession();

     cloudAccount.setText("Sign-in interrupted. You can request a new code.",juce::dontSendNotification);

   }

  });

 }

 void refreshCloudSession(){

   if(cloudRefreshToken.isEmpty()||cloudRefreshInFlight||clientId.isEmpty())return;

   cloudRefreshInFlight=true;

   cloudRequest(primo::tone::refreshUrl(clientId,cloudRefreshToken),{},true,[this](auto reply){

    cloudRefreshInFlight=false;

    if(primo::tone::pollState(reply)==primo::tone::PollState::success){

     accessToken=reply.body["access_token"].toString();

     tokenLifetime=static_cast<int>(reply.body["expires_in"]);

     tokenDeadline=cloudNow()+tokenLifetime;

     // Rotate when the server issues a replacement refresh token; keep
     // the current one when it does not.
     if(const auto rotated=primo::tone::refreshToken(reply);rotated.isNotEmpty())
      cloudRefreshToken=rotated;

     cloudAccount.setText("Tone3000 session renewed.",juce::dontSendNotification);

     return;

    }

    clearCloudSession();

    cloudAccount.setText("Session expired. Sign in again.",juce::dontSendNotification);

    refreshCloudAccount();

   });

  }

 void loadCloudLibrary(int page,bool applyFilters=false){

  if(accessToken.isEmpty() || cloudBusy)return;

  const int selected=cloudCollection.getSelectedId()-1;

  if(applyFilters){

   pageNumber=pageCount=1;

   cloudPage.setText({},juce::dontSendNotification);

   activeCloudQuery=cloudQuery.getText().trim();

   activeCloudGear=toneGear(cloudGear.getSelectedId());

  }

  cloudTones.clear();

  cloudResults.clear(juce::dontSendNotification);

  clearCloudModels();

  cloudResults.setTextWhenNothingSelected("Select a Tone3000 profile");

  cloudAccount.setText(selected==3?"Searching the public catalog...":"Loading your library...",juce::dontSendNotification);

  cloudRequest(primo::tone::libraryUrl(selected,page,activeCloudQuery,activeCloudGear),accessToken,false,[this,page](auto reply){

   if(reply.status==401){

    clearCloudSession();

    cloudAccount.setText("Session expired. Sign in again.",juce::dontSendNotification);

    return;

   }

   if(reply.status!=200 || !reply.body["data"].isArray()){

    cloudAccount.setText(reply.status==429?"Request limit reached. Try again later.":reply.status==403?"Access denied to this collection.":"Servizio non disponibile. Riprova.",juce::dontSendNotification);

    return;

   }

   pageNumber=page;pageCount=juce::jmax(1,static_cast<int>(reply.body["total_pages"]));

   cloudPage.setText("Page "+juce::String(pageNumber)+" of "+juce::String(pageCount),juce::dontSendNotification);

   cloudAccount.setText("Connected to Tone3000",juce::dontSendNotification);

   cloudTones=primo::tone::searchResults(reply);

   for(size_t i=0;i<cloudTones.size();++i)cloudResults.addItem(cloudTones[i].description,(int)i+1);

   if(cloudTones.empty())cloudResults.setTextWhenNothingSelected("No NAM profiles on this page");

  });

 }

 void clearCloudModels(){

  cloudTags.setText({},juce::dontSendNotification);

  cloudTags.setTooltip({});

  cloudTags.setVisible(false);

  cloudModelRows.clear();

  cloudModels.clear(juce::dontSendNotification);

 }

 void loadCloudModels(){

  clearCloudModels();

  const int selected=cloudResults.getSelectedId()-1;

  if(cloudBusy || accessToken.isEmpty() || !juce::isPositiveAndBelow(selected,(int)cloudTones.size())){

   refreshCloudAccount();

   return;

  }

  const auto& profile=cloudTones[(size_t)selected];

  juce::StringArray labels;

  for(const auto& tag:profile.tags)labels.add("#"+tag);

  const auto tagText=labels.joinIntoString("   ");

  cloudTags.setText(tagText,juce::dontSendNotification);

  cloudTags.setTooltip(tagText);

  const auto tone=profile.id;

  cloudAccount.setText("Loading models...",juce::dontSendNotification);

  cloudRequest(primo::tone::modelsUrl(tone,cloudArchitecture.getSelectedId()-1),accessToken,false,[this,tone](auto reply){

   if(reply.status==401){

    clearCloudSession();

    cloudAccount.setText("Session expired. Sign in again.",juce::dontSendNotification);

    return;

   }

   cloudModelRows=primo::tone::models(reply,tone);

   for(size_t i=0;i<cloudModelRows.size();++i)

    cloudModels.addItem(cloudModelRows[i].name,(int)i+1);

   cloudModels.setSelectedId(cloudModelRows.empty()?0:1,juce::dontSendNotification);

   cloudAccount.setText(reply.status!=200?"Model list unavailable."

      :cloudModelRows.empty()?"No models for this architecture.":"Choose a model to try.",juce::dontSendNotification);

  });

 }

 void downloadCloudModel(){

  const int selected=cloudModels.getSelectedId()-1;

  if(cloudBusy || previewToken!=0 || accessToken.isEmpty()

     || !juce::isPositiveAndBelow(selected,(int)cloudModelRows.size()))return;

  const auto ticket=++cloudTicket;

  const int selectedSlot=slot.getSelectedId()-1;

  cloudBusy=true;

  cloudAccount.setText("Downloading model...",juce::dontSendNotification);

  refreshCloudAccount();

  juce::Component::SafePointer<LibraryPanel> safe(this);

  cloudWorker.addJob([safe,ticket,selectedSlot,model=cloudModelRows[(size_t)selected],token=accessToken]{

   auto result=primo::tone::downloadModel(model,token);

   juce::MessageManager::callAsync([safe,ticket,selectedSlot,result=std::move(result)]{

    if(!safe || ticket!=safe->cloudTicket)return;

    safe->cloudBusy=false;

    if(result.status==401){

     safe->clearCloudSession();

     safe->cloudAccount.setText("Session expired. Sign in again.",juce::dontSendNotification);

    }else if(!result.file.existsAsFile()){

     safe->cloudAccount.setText("Download failed or invalid model.",juce::dontSendNotification);

    }else{

     safe->cloudAccount.setText("Model downloaded.",juce::dontSendNotification);

     if(safe->cloudTab.getToggleState())safe->previewTone(result.file,selectedSlot);

    }

    safe->refreshCloudAccount();

   });

  });

 }

 void rebuildCategories(){juce::StringArray names;for(auto& e:entries){if(auto* a=e["tags"].getArray())for(auto& t:*a)names.addIfNotAlreadyThere(t.toString());names.addIfNotAlreadyThere(e["role"].toString());}names.removeEmptyStrings();names.sort(true);category.clear();category.addItem("All instruments/functions",1);category.addItem("Amplificatori NAM",2);names.removeString("Amplificatori NAM");category.addItemList(names,3);category.setSelectedId(1,juce::dontSendNotification);}

 void filter(){const auto previous=selectedPath;int restored=-1;indices.clear();auto q=search.getText().trim().toLowerCase();auto cat=category.getSelectedId()==1?juce::String{}:category.getText();for(int i=0;i<entries.size();++i){auto e=entries[i];auto kind=e["kind"].toString();auto text=(e["path"].toString()+" "+e["role"].toString()+" "+e["family"].toString()+" "+e["comparison"].toString()+" "+e["cabinetBrand"].toString()+" "+e["cabinetModel"].toString()+" "+e["speakerModel"].toString()+" "+e["configuration"].toString()).toLowerCase();bool matchesCategory=cat.isEmpty()||e["role"].toString()==cat||(cat=="Amplificatori NAM"&&(bool)e["ampCandidate"]);if(auto* a=e["tags"].getArray())for(auto& t:*a){text+=" "+t.toString().toLowerCase();if(t.toString()==cat)matchesCategory=true;}bool format=type.getSelectedId()==1||(type.getSelectedId()==2&&kind=="NAM")||(type.getSelectedId()==3&&(kind=="WAV"||kind=="AIFF"||kind=="AIF"))||(type.getSelectedId()==4&&(kind=="TIR"||kind=="WMIR"));if(format&&matchesCategory&&(q.isEmpty()||text.contains(q))){if(e["path"].toString()==previous)restored=(int)indices.size();indices.push_back(i);}}list.updateContent();if(restored>=0){list.selectRow(restored);selectedRowsChanged(restored);return;}list.deselectAllRows();selectedPath.clear();details.setText(juce::String((int)indices.size())+" results. Root: "+processor.getNamLibraryRoot().getFullPathName()+"\nCategories are proposed from file names. A NAM snapshot does not expose the original hardware knobs.\nSelect a NAM target slot or load an IR into the dedicated convolution stage.",juce::dontSendNotification);load.setEnabled(false);}

 int getNumRows() override{return (int)indices.size();}

 void paintListBoxItem(int row,juce::Graphics& g,int width,int,bool selected) override{if(row<0||row>=(int)indices.size())return;auto e=entries[indices[(size_t)row]];g.fillAll(selected?juce::Colour(0xff425046):juce::Colour(0xff202a2b));if(e["colour"].toString().length()==6){g.setColour(juce::Colour::fromString("ff"+e["colour"].toString()));g.fillRect(0,0,5,50);}g.setColour(juce::Colours::ivory);g.setFont(15);g.drawText(e["kind"].toString()+" / "+e["role"].toString()+"  "+juce::File(e["path"].toString()).getFileName(),8,3,width-16,23,juce::Justification::centredLeft);g.setColour(juce::Colours::silver);g.setFont(11);g.drawText(e["path"].toString(),8,27,width-16,19,juce::Justification::centredLeft);}

 void selectedRowsChanged(int row) override{if(row<0||row>=(int)indices.size()){selectedPath.clear();load.setEnabled(false);return;}auto e=entries[indices[(size_t)row]];selectedPath=e["path"].toString();auto kind=e["kind"].toString();bool longAudio=e["validation"].toString()=="over_30s_review";bool supported=!longAudio&&(kind=="NAM"||kind=="WAV"||kind=="AIFF"||kind=="AIF");load.setEnabled(supported);auto file=processor.getNamLibraryRoot().getChildFile(e["path"].toString());details.setText(file.getFullPathName()+"\n"+e["role"].toString()+" / "+e["family"].toString()+"\n"+e["comparison"].toString()+"\n"+(e["configuration"].isVoid()?juce::String{}:"CAB: "+e["cabinetBrand"].toString()+" / "+e["cabinetModel"].toString()+" / "+e["configuration"].toString()+" | SPEAKER: "+e["speakerModel"].toString()+"\n")+e["suggestedContext"].toString()+"\n"+(kind=="NAM"?"NAM capture: original hardware controls are not inferred from the filename.":"IR parameters (gain/mix/bypass) belong to this plugin, not to knobs stored in the file.")+"\n"+(longAudio?"Audio longer than 30 seconds: retained as reference, not assumed to be an IR.":supported?"Load validates the real file before replacing the current model.":"Proprietary format: convert with compatible software before loading."),juce::dontSendNotification);}

 void listBoxItemDoubleClicked(int,const juce::MouseEvent&) override{loadSelected();}

 void loadSelected(){int row=list.getSelectedRow();if(row<0||row>=(int)indices.size())return;auto e=entries[indices[(size_t)row]];if(e["validation"].toString()=="over_30s_review")return;auto f=processor.getNamLibraryRoot().getChildFile(e["path"].toString());auto k=e["kind"].toString();if(k=="NAM")processor.loadModelAsync(slot.getSelectedId()-1,f);else if(k=="WAV"||k=="AIFF"||k=="AIF")processor.loadIRAsync(f);}

 static juce::String pathKey(juce::String path){

#if JUCE_WINDOWS

  return path.toLowerCase();

#else

  return path;

#endif

 }

 static juce::File cacheFile(const juce::File& root){return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("PrimoAudio/LibraryIndex").getChildFile(juce::String::toHexString(pathKey(root.getFullPathName()).hashCode64())+"-primocsnam240-pedals-cabs.json");}

 void scan(){if(scanning.exchange(true))return;const auto ticket=++scanTicket;auto root=processor.getNamLibraryRoot();juce::Component::SafePointer<LibraryPanel> safe(this);

  std::unordered_map<std::string,juce::var> known;for(auto& e:entries)known.emplace(pathKey(e["path"].toString()).toStdString(),e);

  scanner.addJob([this,safe,root,ticket,known=std::move(known)]{juce::Array<juce::var> found;

   for(auto entry:juce::RangedDirectoryIterator(root,true,"*",juce::File::findFiles)){if(ticket!=scanTicket.load())return;auto f=entry.getFile();auto rel=f.getRelativePathFrom(root).replaceCharacter('\\','/');if(rel.contains("__MACOSX")||f.getFileName().startsWith("._"))continue;auto ext=f.getFileExtension().toLowerCase();if(ext!=".nam"&&ext!=".wav"&&ext!=".aif"&&ext!=".aiff"&&ext!=".tir"&&ext!=".wmir")continue;

    juce::var row;auto it=known.find(pathKey(rel).toStdString());if(it!=known.end())row=it->second.clone();else{auto* obj=new juce::DynamicObject();obj->setProperty("path",rel);obj->setProperty("kind",ext.substring(1).toUpperCase());obj->setProperty("role","Unclassified / rescan");obj->setProperty("tags",juce::Array<juce::var>{juce::var("Da verificare")});row=juce::var(obj);}

    if(auto* obj=row.getDynamicObject()){auto size=f.getSize(),modified=f.getLastModificationTime().toMilliseconds();if((juce::int64)row["fileSize"]!=size||std::abs((double)(juce::int64)row["modifiedMillis"]-(double)modified)>2){obj->setProperty("validation","changed_or_not_validated");obj->removeProperty("metadata");for(auto id:{"cabinetBrand","cabinetModel","speakerModel","configuration","pedalReference","pedalTone","ampCandidate","pedalCandidate"})obj->removeProperty(id);obj->removeProperty("comparison");obj->removeProperty("colour");obj->setProperty("role","Changed / review");obj->setProperty("tags",juce::Array<juce::var>{juce::var("Da verificare")});}obj->setProperty("fileSize",size);obj->setProperty("modifiedMillis",modified);}found.add(row);

   }

   auto* cached=new juce::DynamicObject();cached->setProperty("root",root.getFullPathName());cached->setProperty("files",found);auto file=cacheFile(root);bool saved=file.getParentDirectory().createDirectory().wasOk()&&file.replaceWithText(juce::JSON::toString(juce::var(cached),true));

   juce::MessageManager::callAsync([safe,found=std::move(found),ticket,root,saved]() mutable {if(!safe||ticket!=safe->scanTicket.load())return;safe->scanning=false;if(root!=safe->processor.getNamLibraryRoot())return;safe->indexedRoot=root;safe->entries=std::move(found);safe->rebuildCategories();safe->filter();if(!saved)safe->details.setText("Index updated for this session; the cache could not be saved.",juce::dontSendNotification);});

  });

 }

 PrimoPreNamAudioProcessor& processor;MetalLook look;juce::TextEditor search;juce::ComboBox type,category,slot;juce::ListBox list;juce::TextButton load{"Load selected"},refresh{"Rescan root"};juce::Label details;

 juce::TextButton localTab{"Local library"},cloudTab{"Tone3000"};

 juce::TextButton openCloud{"Apri catalogo"},importModel{"Importa e prova .NAM"};

 juce::TextButton keepTone{"Conserva nello slot"},cancelTone{"Annulla ascolto"};

 juce::Label cloudInfo;

 juce::ComboBox cloudGear;

 juce::TextButton cloudLogin{"Accedi a Tone3000"},cloudPrevious{"Indietro"},cloudNext{"Avanti"};

 juce::Label cloudAccount,cloudPage,cloudTags;

 juce::ComboBox cloudCollection,cloudResults,cloudArchitecture,cloudModels;

 juce::TextButton cloudDownload{"Scarica e prova"};

 juce::TextEditor cloudQuery;

 juce::TextButton cloudFind{"Cerca"};

 juce::String activeCloudQuery,activeCloudGear;

 juce::ThreadPool cloudWorker{1};

 const juce::String clientId=[]{

  const char* environmentValue=std::getenv("PRIMOCSNAM_TONE3000_CLIENT_ID");

#if defined(PRIMO_TONE3000_CLIENT_ID)
  constexpr const char* bakedValue=PRIMO_TONE3000_CLIENT_ID;
#else
  constexpr const char* bakedValue="";
#endif

  return primo::tone::resolveClientId(environmentValue?environmentValue:"",bakedValue);

 }();

 primo::tone::DeviceCode device;

 juce::String accessToken,cloudRefreshToken;

 double tokenLifetime=0;

 bool cloudRefreshInFlight=false;

 std::vector<primo::tone::Tone> cloudTones;

 std::vector<primo::tone::Model> cloudModelRows;

 double nextPoll=0,deviceDeadline=0,tokenDeadline=0;

 uint64_t cloudTicket=0;

 int pageNumber=1,pageCount=1;

 bool cloudBusy=false;

 uint64_t previewToken=0;

 std::unique_ptr<juce::FileChooser> cloudChooser;

 juce::String selectedPath;

 juce::File indexedRoot;juce::Array<juce::var> entries;std::vector<int> indices;juce::ThreadPool scanner{1};std::atomic<bool> scanning{false};std::atomic<uint64_t> scanTicket{0};

};

