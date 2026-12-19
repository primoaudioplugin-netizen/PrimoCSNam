using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;

class VerifySetup {
 [STAThread] static int Main(string[] args){
  try {
   var assembly=Assembly.LoadFile(Path.GetFullPath(args[0]));
   var setup=assembly.GetType("Setup",true);
   setup.GetMethod("VerifyPayload",BindingFlags.NonPublic|BindingFlags.Static).Invoke(null,null);
   string root=Path.GetFullPath(args[2]);
   Directory.CreateDirectory(root);
   string target=Path.Combine(root,"App","PrimoCSNam.exe");
   string link=Path.Combine(root,"Start","PrimoCSNam.lnk");
   var undo=new Stack<Action>();
   var saved=new List<string>();
   setup.GetMethod("InstallStandalone",BindingFlags.NonPublic|BindingFlags.Static)
        .Invoke(null,new object[]{Path.GetFullPath(args[1]),target,link,root,saved,undo});
   var shellType=Type.GetTypeFromProgID("WScript.Shell",true);
   var shell=Activator.CreateInstance(shellType);
   var shortcut=shellType.InvokeMember("CreateShortcut",BindingFlags.InvokeMethod,null,shell,new object[]{link});
   string resolved=(string)shortcut.GetType().InvokeMember("TargetPath",BindingFlags.GetProperty,null,shortcut,null);
   if(!File.Exists(target)||!File.Exists(link)||!String.Equals(resolved,target,StringComparison.OrdinalIgnoreCase))throw new Exception("Destinazione collegamento errata.");
   while(undo.Count>0)undo.Pop()();
   if(File.Exists(target)||File.Exists(link))throw new Exception("Rollback incompleto.");
   Console.WriteLine("PASS payload, copia dello standalone, destinazione del collegamento Start e rollback in cartelle isolate.");
   return 0;
  }catch(Exception error){Console.Error.WriteLine(error);return 1;}
 }
}
