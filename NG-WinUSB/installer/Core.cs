// SPDX-License-Identifier: GPL-3.0-or-later
using System;
using System.IO;
using System.Linq;
using System.Text;
using System.Diagnostics;
using System.Security.Cryptography;
using System.Runtime.InteropServices;
using Microsoft.Win32;

sealed partial class Setup {
 static void Require(bool ok,string detail){if(!ok)throw new InvalidOperationException(detail);}
 [DllImport("msi.dll",CharSet=CharSet.Unicode)]static extern uint MsiEnumRelatedProducts(string family,uint reserved,uint index,StringBuilder code);
 [DllImport("msi.dll",CharSet=CharSet.Unicode)]static extern uint MsiGetProductInfo(string code,string property,StringBuilder value,ref uint length);
 [DllImport("msi.dll",CharSet=CharSet.Unicode)]static extern int MsiQueryFeatureState(string code,string feature);
 enum Mode{Install,Update,Maintain,Blocked}
 static Mode Choose(string current,string code){
  if(current==null)return Mode.Install;
  int order=new Version(current).CompareTo(new Version(Build.PackageVersion));
  return order<0 ? Mode.Update : order>0 || !String.Equals(code,Build.Product,StringComparison.OrdinalIgnoreCase) ? Mode.Blocked : Mode.Maintain;
 }
 sealed class State {
  public Mode mode;
  public bool digital,audio,dependency;
  public string reason;
 }
 static string Installed(out string code){
  var value=new StringBuilder(128);
  uint n=127;
  uint result=MsiEnumRelatedProducts(Build.Family,0,0,value);
  code=null;
  if(result==259)return null;
  Require(result==0,"Windows Installer ist nicht erreichbar.");
  code=value.ToString();
  Require(MsiEnumRelatedProducts(Build.Family,0,1,value)==259,"Mehrere Installationen gefunden. Bitte die installierten Apps prüfen.");
  Require(MsiGetProductInfo(code,"VersionString",value,ref n)==0,"Die installierte Paketversion ist unlesbar.");
  return value.ToString();
 }
 static bool Local(string code,string feature){return code!=null && MsiQueryFeatureState(code,feature)==3;}
 static string Folder(string arch){
  return Path.Combine(Environment.GetFolderPath(arch=="x64"?Environment.SpecialFolder.ProgramFiles:Environment.SpecialFolder.ProgramFilesX86),"0404 NG");
 }
 static void CheckOwnership(string code,bool digital,bool audio){
  foreach(string[] row in Build.Files){
   bool wanted=row[1]=="Core" || (row[1]=="Digital"?digital:audio);
   bool owned=Local(code,row[1]);
   if(!owned&&!wanted)continue;
   string dir=Folder(row[0]),path=Path.Combine(dir,row[2]);
   if(Directory.Exists(dir))Require((File.GetAttributes(dir)&FileAttributes.ReparsePoint)==0,"Umgeleitetes Installationsverzeichnis.");
   if(!owned)Require(!File.Exists(path),"Datei einer anderen Installation gefunden. Bitte zuerst separat entfernen.");
   if(row[3].Length==0)continue;
   foreach(var hive in new[]{RegistryHive.LocalMachine,RegistryHive.CurrentUser})
   using(var db=RegistryKey.OpenBaseKey(hive,row[0]=="x64"?RegistryView.Registry64:RegistryView.Registry32)){
    bool ours=owned&&hive==RegistryHive.LocalMachine;
    using(var cls=db.OpenSubKey(@"SOFTWARE\Classes\CLSID\"+row[3]))
    using(var dll=db.OpenSubKey(@"SOFTWARE\Classes\CLSID\"+row[3]+@"\InprocServer32"))
    using(var asio=db.OpenSubKey(@"SOFTWARE\ASIO\"+row[4])){
     string reason="Die ASIO-Einträge gehören zu einer anderen Installation. Diese bitte zuerst entfernen.";
     if(cls!=null)Require(ours && (dll==null || String.Equals(dll.GetValue("") as string,path,StringComparison.OrdinalIgnoreCase)),reason);
     if(asio!=null)Require(ours && String.Equals(asio.GetValue("CLSID") as string,row[3],StringComparison.OrdinalIgnoreCase),reason);
    }
   }
  }
 }
 static State Read(){
  string code;
  var current=Installed(out code);
  var state=new State{mode=Choose(current,code),digital=Local(code,"Digital"),audio=Local(code,"WindowsAudio"),dependency=BridgeDependency()};
  if(state.mode==Mode.Blocked)state.reason="Ein neueres oder anderes Paket ist bereits installiert.";
  else try{CheckOwnership(code,state.digital,state.audio);}
  catch(Exception e){state.mode=Mode.Blocked;state.reason=e.Message;}
  return state;
 }
 static string Features(bool digital,bool audio){return "Core"+(digital?",Digital":"")+(audio?",WindowsAudio":"");}
 static void Test(){
  Require(Choose(null,null)==Mode.Install&&Choose("0.0.0",null)==Mode.Update&&Choose(Build.PackageVersion,Build.Product)==Mode.Maintain&&
          Choose(Build.PackageVersion,"other")==Mode.Blocked&&Choose("255.255.65535",null)==Mode.Blocked,"Version comparison");
  foreach(bool d in new[]{true,false})foreach(bool a in new[]{true,false}){
   var f=Features(d,a).Split(',');
   Require(f.Contains("Core")&&f.Contains("Digital")==d&&f.Contains("WindowsAudio")==a,"Selection");
  }
  foreach(var doc in Build.Notices)Require(TextResource(doc).Length>200,"License "+doc);
  VerifyPayload("package.msi",Build.Digest);
 }
 static bool Apply(Mode expected,bool digital,bool audio,bool remove){
  string code;
  string current=Installed(out code);
  Require(Choose(current,code)==expected,"Die Installation hat sich geändert. Bitte erneut prüfen.");
  Require(!remove||expected==Mode.Maintain,"Das installierte Paket wird benötigt.");
  CheckOwnership(code,digital,audio);
  if(!remove&&audio)Require(BridgeDependency(),"Für Windows-Audio wird usbip-win2 benötigt.");
  if(code!=null)foreach(string proc in new[]{"emu_windows","emu0404_hub","EMU0404Panel","emu0404_calibrate"})
   Require(Process.GetProcessesByName(proc).Length==0,"Bitte alle 0404-Anwendungen, Windows-Audio und MIDI beenden.");
  Test();
  var temp=Path.Combine(Path.GetTempPath(),"0404-"+Guid.NewGuid().ToString("N")+".msi");
  try{
   string command="/x "+Build.Product;
   if(!remove){
    using(var output=new FileStream(temp,FileMode.CreateNew,FileAccess.Write,FileShare.None))
    using(var src=Payload("package.msi"))src.CopyTo(output);
    command="/i \""+temp+"\" ADDLOCAL="+Features(digital,audio);
    if(expected==Mode.Maintain){
     var drop=Features(!digital,!audio).Split(',').Skip(1).ToArray();
     command+=" REINSTALLMODE=vomus REINSTALL="+String.Join(",",Features(digital,audio).Split(',').Where(x=>Local(code,x)));
     if(drop.Length>0)command+=" REMOVE="+String.Join(",",drop);
    }
   }
   using(var locked=remove?null:File.Open(temp,FileMode.Open,FileAccess.Read,FileShare.Read)){
    if(locked!=null)using(var sha=SHA256.Create())
     Require(BitConverter.ToString(sha.ComputeHash(locked)).Replace("-","")==Build.Digest,"Paketprüfung fehlgeschlagen.");
    var info=new ProcessStartInfo(Path.Combine(Environment.SystemDirectory,"msiexec.exe"),command+" /passive /norestart"){
     UseShellExecute=true,Verb="runas",WorkingDirectory=Environment.SystemDirectory};
    using(var p=Process.Start(info)){
     p.WaitForExit();
     Require(p.ExitCode==0||p.ExitCode==3010,p.ExitCode==1602?"Vorgang abgebrochen.":"Windows Installer meldet Fehler "+p.ExitCode+".");
     var after=Installed(out code);
     Require(remove?after==null:Choose(after,code)==Mode.Maintain && Local(code,"Core") && Local(code,"Digital")==digital && Local(code,"WindowsAudio")==audio,"Bitte die installierten Komponenten prüfen.");
     return p.ExitCode==3010;
    }
   }
  }finally{if(!remove&&File.Exists(temp))File.Delete(temp);}
 }
}
