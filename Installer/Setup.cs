using System;
using System.IO;
using System.IO.Compression;

using System.Reflection;
using System.Security.Cryptography;
using System.Windows.Forms;
using Microsoft.Win32;
using System.Drawing;
using System.Collections.Generic;
using System.Threading;

[assembly: AssemblyTitle("PrimoCSNam Setup")]
[assembly: AssemblyProduct("PrimoCSNam")]
[assembly: AssemblyCompany("PrimoAudio")]
[assembly: AssemblyFileVersion("2.0.1.0")]
[assembly: AssemblyVersion("2.0.1.0")]

class Setup {
 const string Product = "PrimoCSNam";
 const string RegistryPath = @"SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\PrimoCSNam";
 static bool installProfile=false;
 static string Bundle {get {return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.CommonProgramFiles),"VST3",Product+".vst3");}}
 static string AppFolder {get {return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),"PrimoAudio",Product);}}
 static string Shortcut {get {return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.CommonPrograms),"PrimoAudio",Product+".lnk");}}
 internal static void InstallStandalone(string stagedExe,string destination,string link,string temp,List<string> saved,Stack<Action> undo) {
  if(FileVersionInfoFor(stagedExe)!=Assembly.GetExecutingAssembly().GetName().Version.ToString(3))
   throw new IOException("Versione dello standalone diversa dal setup.");
  ReplaceFile(stagedExe,destination,saved,undo);
  string stagedLink=Path.Combine(temp,"PrimoCSNam.lnk");
  Type shellType=Type.GetTypeFromProgID("WScript.Shell",true);
  object shell=Activator.CreateInstance(shellType);
  object shortcut=null;
  try{
   shortcut=shellType.InvokeMember("CreateShortcut",BindingFlags.InvokeMethod,null,shell,new object[]{stagedLink});
   Type t=shortcut.GetType();
   t.InvokeMember("TargetPath",BindingFlags.SetProperty,null,shortcut,new object[]{destination});
   t.InvokeMember("WorkingDirectory",BindingFlags.SetProperty,null,shortcut,new object[]{Path.GetDirectoryName(destination)});
   t.InvokeMember("Save",BindingFlags.InvokeMethod,null,shortcut,null);
  }finally{
   if(shortcut!=null)System.Runtime.InteropServices.Marshal.FinalReleaseComObject(shortcut);
   System.Runtime.InteropServices.Marshal.FinalReleaseComObject(shell);
  }
  ReplaceFile(stagedLink,link,saved,undo);
 }
 static string FileVersionInfoFor(string file){
  var info=System.Diagnostics.FileVersionInfo.GetVersionInfo(file);
  return new Version(info.FileMajorPart,info.FileMinorPart,info.FileBuildPart).ToString(3);
 }
 static void CheckBundleInUse() {
  string module=Path.Combine(Bundle,"Contents","x86_64-win","PrimoCSNam.vst3");
  if(!File.Exists(module))return;
  try {using(File.Open(module,FileMode.Open,FileAccess.Read,FileShare.None)){}}
  catch(IOException error){throw new IOException("PrimoCSNam è in uso. Chiudi gli host e riprova.",error);}
 }
 [STAThread] static int Main(string[] args) {
  Application.EnableVisualStyles();
  try {
   if(args.Length>0 && args[0]=="/verify") {VerifyPayload();return 0;}
   using(var mutex=new Mutex(false,@"Global\PrimoAudio.PrimoCSNam.Setup")) {
    bool acquired=false;
    try {try {acquired=mutex.WaitOne(0);} catch(AbandonedMutexException){acquired=true;}
     if(!acquired)throw new IOException("È già in corso un'operazione su PrimoCSNam.");
     return RunOperation(args);
    } finally {if(acquired)mutex.ReleaseMutex();}
   }
  } catch(Exception error) {MessageBox.Show(error.Message,Product,MessageBoxButtons.OK,MessageBoxIcon.Error);return 1;}
 }
 static int RunOperation(string[] args) {

   bool uninstall=args.Length>0 && args[0]=="/uninstall";
   if(uninstall) {
    if(MessageBox.Show("Rimuovere PrimoCSNam? I preset personali, la mappatura SSL e i dati della demo saranno conservati.",Product,MessageBoxButtons.YesNo,MessageBoxIcon.Question)!=DialogResult.Yes)return 0;
   } else if(!Welcome())return 0;
   CheckBundleInUse();
   if(uninstall) {
    // Remove only files owned by this installer.
    foreach(string name in new[]{"Contents/x86_64-win/PrimoCSNam.vst3","Contents/Resources/moduleinfo.json","Licenses/JUCE-LICENSE.md","LEGGIMI.txt","PrimoCSNam-Guida-Italiano.pdf","PrimoCSNam-User-Manual-English.pdf","README-English.txt"}) {
     string file=Path.Combine(Bundle,name);
     if(File.Exists(file))File.Delete(file);
    }
    File.Delete(Path.Combine(AppFolder,Product+".exe"));
    if(File.Exists(Shortcut))File.Delete(Shortcut);
    Registry.LocalMachine.DeleteSubKeyTree(RegistryPath,false);
    MessageBox.Show("PrimoCSNam rimosso. I dati personali sono stati conservati.",Product);
    return 0;
   }
   VerifyPayload();
   string parent=Path.GetDirectoryName(Bundle);
   Directory.CreateDirectory(parent);
   string temp=Path.Combine(parent,".PrimoSetup-"+Guid.NewGuid().ToString("N"));
   string previous=Bundle+".backup-"+Guid.NewGuid().ToString("N");
   Directory.CreateDirectory(temp);
   bool moved=false,installed=false,committed=false,rolledBack=false;
   var undo=new Stack<Action>();
   var savedFiles=new List<string>();
   try {
    using(var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream("payload.zip"))
    using(var archive=new ZipArchive(stream,ZipArchiveMode.Read)) {
     foreach(var entry in archive.Entries) {
      string output=Path.GetFullPath(Path.Combine(temp,entry.FullName));
      if(!output.StartsWith(temp+Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase))throw new Exception("Percorso non valido nel pacchetto.");
      if(entry.Name.Length==0){Directory.CreateDirectory(output);continue;}
      Directory.CreateDirectory(Path.GetDirectoryName(output));
      entry.ExtractToFile(output);
     }
    }
    string staged=Path.Combine(temp,Product+".vst3");
    if(!Directory.Exists(staged))throw new Exception("Plugin assente dal pacchetto.");
    string profile=Path.Combine(temp,"SSL360","PrimoCSNam.user");
    if(!File.Exists(profile))throw new Exception("Mappatura SSL 360 assente dal pacchetto.");
    Directory.CreateDirectory(Path.GetDirectoryName(Bundle));
    if(Directory.Exists(Bundle)){Directory.Move(Bundle,previous);moved=true;}
    Directory.Move(staged,Bundle);installed=true;
    Directory.CreateDirectory(AppFolder);
    InstallStandalone(Path.Combine(temp,"Standalone",Product+".exe"),Path.Combine(AppFolder,Product+".exe"),Shortcut,temp,savedFiles,undo);
    CopyFolder(Path.Combine(temp,"Database"),Path.Combine(AppFolder,"Database"),savedFiles,undo);
    string savedProfile=Path.Combine(AppFolder,"SSL360","PrimoCSNam.user");
    Directory.CreateDirectory(Path.GetDirectoryName(savedProfile));
    ReplaceFile(profile,savedProfile,savedFiles,undo);
    string userProfile=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),"SSLPlugins","SSL360Link","PrimoCSNam.user");
    if(installProfile) {
     Directory.CreateDirectory(Path.GetDirectoryName(userProfile));
     ReplaceFile(profile,userProfile,savedFiles,undo);
    }
    string self=Assembly.GetExecutingAssembly().Location;
    string uninstaller=Path.Combine(AppFolder,"Setup.exe");
    if(!String.Equals(self,uninstaller,StringComparison.OrdinalIgnoreCase))ReplaceFile(self,uninstaller,savedFiles,undo);
    undo.Push(CaptureRegistry());
    using(var key=Registry.LocalMachine.CreateSubKey(RegistryPath)) {
     key.SetValue("DisplayName",Product+" - "+ReadText("edition.txt"));
     key.SetValue("DisplayVersion",Assembly.GetExecutingAssembly().GetName().Version.ToString(3));
     key.SetValue("Publisher","PrimoAudio");
     key.SetValue("UninstallString","\""+uninstaller+"\" /uninstall");
     key.SetValue("InstallLocation",Bundle);
     key.SetValue("NoModify",1);key.SetValue("NoRepair",1);
    }
    committed=true;
   } catch(Exception error) {
    var failures=new List<Exception>();
    while(undo.Count!=0){try{undo.Pop()();}catch(Exception rollbackError){failures.Add(rollbackError);}}
    try {
     if(installed && Directory.Exists(Bundle))Directory.Delete(Bundle,true);
     if(moved && Directory.Exists(previous))Directory.Move(previous,Bundle);
    } catch(Exception rollbackError){failures.Add(rollbackError);}
    rolledBack=failures.Count==0;
    if(!rolledBack)throw new IOException("Ripristino incompleto. Conservare le copie temporanee in "+temp+" e "+previous+".",new AggregateException(error,new AggregateException(failures)));
    throw;
   } finally {
    if(rolledBack){foreach(string file in savedFiles)TryDeleteFile(file);TryDeleteDirectory(temp);}
   }
   bool cleaned=committed;
   foreach(string file in savedFiles)cleaned=TryDeleteFile(file)&&cleaned;
   cleaned=TryDeleteDirectory(previous)&&cleaned;
   cleaned=TryDeleteDirectory(temp)&&cleaned;
   MessageBox.Show("Installazione completata. Apri PrimoCSNam dal menu Start oppure carica il VST3 nel tuo host.\n"+ReadText("edition.txt")+
    (cleaned?"":"\nLa pulizia dei file temporanei è ancora in sospeso."),Product);
   return 0;
 }
 static bool TryDeleteDirectory(string path) {
  try {if(Directory.Exists(path))Directory.Delete(path,true);return true;} catch(IOException){return false;} catch(UnauthorizedAccessException){return false;}
 }
 static bool TryDeleteFile(string path) {
  try {if(File.Exists(path))File.Delete(path);return true;} catch(IOException){return false;} catch(UnauthorizedAccessException){return false;}
 }
 static void ReplaceFile(string source,string destination,List<string> savedFiles,Stack<Action> undo) {
  Directory.CreateDirectory(Path.GetDirectoryName(destination));
  string staging=destination+".primo-new-"+Guid.NewGuid().ToString("N");
  savedFiles.Add(staging);
  File.Copy(source,staging);
  if(File.Exists(destination)) {
   string saved=destination+".primo-old-"+Guid.NewGuid().ToString("N");
   savedFiles.Add(saved);
   undo.Push(()=>{if(File.Exists(saved)){if(File.Exists(destination))File.Replace(saved,destination,null);else File.Move(saved,destination);}});
   File.Replace(staging,destination,saved);
  } else {
   File.Move(staging,destination);
   undo.Push(()=>File.Delete(destination));
  }
 }
 static Action CaptureRegistry() {
  var values=new Dictionary<string,KeyValuePair<object,RegistryValueKind>>(StringComparer.OrdinalIgnoreCase);
  using(var previous=Registry.LocalMachine.OpenSubKey(RegistryPath)) {
   if(previous==null)return ()=>Registry.LocalMachine.DeleteSubKeyTree(RegistryPath,false);
   foreach(string name in previous.GetValueNames())
    values.Add(name,new KeyValuePair<object,RegistryValueKind>(previous.GetValue(name,null,RegistryValueOptions.DoNotExpandEnvironmentNames),previous.GetValueKind(name)));
  }
  return ()=>{
   using(var key=Registry.LocalMachine.CreateSubKey(RegistryPath)) {
    foreach(string name in key.GetValueNames())if(!values.ContainsKey(name))key.DeleteValue(name,false);
    foreach(var entry in values)key.SetValue(entry.Key,entry.Value.Key,entry.Value.Value);
   }
  };
 }

 static bool Welcome() {
  using(var form=new Form()) {
   form.Text="PrimoAudio | Installazione PrimoCSNam";
   form.ClientSize=new Size(680,500);form.FormBorderStyle=FormBorderStyle.FixedDialog;
   form.MaximizeBox=false;form.MinimizeBox=false;form.StartPosition=FormStartPosition.CenterScreen;
   form.BackColor=Color.FromArgb(245,246,248);form.Font=new Font("Segoe UI",10);
   var header=new Panel{Bounds=new Rectangle(0,0,680,110),BackColor=Color.FromArgb(25,30,37)};
   header.Controls.Add(new Label{Text="PRIMOAUDIO",ForeColor=Color.FromArgb(200,164,100),Font=new Font("Segoe UI",10,FontStyle.Bold),Bounds=new Rectangle(28,16,610,24)});
   header.Controls.Add(new Label{Text="PrimoCSNam",ForeColor=Color.White,Font=new Font("Segoe UI",26,FontStyle.Bold),Bounds=new Rectangle(26,42,610,56)});
   form.Controls.Add(header);
   form.Controls.Add(new Label{Text=ReadText("edition.txt"),Font=new Font("Segoe UI",12,FontStyle.Bold),Bounds=new Rectangle(28,128,624,30)});
   form.Controls.Add(new Label{Text="Channel strip VST3 e standalone per Windows x64\n\nInclude plugin, standalone con collegamento nel menu Start, preset e database di riferimento. Full e Demo si sostituiscono sullo stesso computer.\n\nChiudi tutte le DAW e SSL 360 prima di continuare.",Bounds=new Rectangle(28,170,624,132)});
   form.Controls.Add(new Label{Text="Destinazione plugin: "+Bundle+"\nDocumentazione e database: "+AppFolder,ForeColor=Color.FromArgb(75,80,87),Font=new Font("Segoe UI",9),Bounds=new Rectangle(28,310,624,54)});
   var mapping=new CheckBox{Text="Installa la mappatura PrimoCSNam per SSL 360 Link (sostituisce quella attuale)",Checked=false,Bounds=new Rectangle(28,375,624,48)};
   form.Controls.Add(mapping);
   var cancel=new Button{Text="Annulla",DialogResult=DialogResult.Cancel,Bounds=new Rectangle(414,444,105,34)};
   var install=new Button{Text="Installa",DialogResult=DialogResult.OK,Bounds=new Rectangle(531,444,121,34),BackColor=Color.FromArgb(25,30,37),ForeColor=Color.White,FlatStyle=FlatStyle.Flat};
   form.Controls.Add(cancel);form.Controls.Add(install);form.AcceptButton=install;form.CancelButton=cancel;
   bool accepted=form.ShowDialog()==DialogResult.OK;installProfile=mapping.Checked;return accepted;
  }
 }
 static void CopyFolder(string source,string destination,List<string> savedFiles,Stack<Action> undo) {
  Directory.CreateDirectory(destination);
  foreach(string file in Directory.GetFiles(source))ReplaceFile(file,Path.Combine(destination,Path.GetFileName(file)),savedFiles,undo);
  foreach(string folder in Directory.GetDirectories(source))CopyFolder(folder,Path.Combine(destination,Path.GetFileName(folder)),savedFiles,undo);
 }
 internal static void VerifyFileRollback(string workspace) {
  Directory.CreateDirectory(workspace);
  string source=Path.Combine(workspace,"source.txt"),existing=Path.Combine(workspace,"existing.txt"),fresh=Path.Combine(workspace,"new.txt");
  File.WriteAllText(source,"new");File.WriteAllText(existing,"previous");
  var undo=new Stack<Action>();var saved=new List<string>();
  try{
   ReplaceFile(source,existing,saved,undo);
   ReplaceFile(source,fresh,saved,undo);
   if(File.ReadAllText(existing)!="new" || File.ReadAllText(fresh)!="new")throw new IOException("Commit file non riuscito.");
   try{ReplaceFile(source,workspace,saved,undo);throw new InvalidOperationException("Errore atteso assente.");}catch(IOException){}
   while(undo.Count>0)undo.Pop()();
   if(File.ReadAllText(existing)!="previous" || File.Exists(fresh))throw new IOException("Rollback file non riuscito.");
  } finally{foreach(string file in saved)TryDeleteFile(file);}
 }
 static string ReadText(string name) {
  using(var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream(name))
  using(var reader=new StreamReader(stream))return reader.ReadToEnd().Trim();
 }
 static void VerifyPayload() {
  using(var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream("payload.zip"))
  using(var hash=SHA256.Create()) {
   string actual=BitConverter.ToString(hash.ComputeHash(stream)).Replace("-","");
   if(actual!=ReadText("payload.sha256"))throw new Exception("Verifica del pacchetto non riuscita.");
  }
 }
}

