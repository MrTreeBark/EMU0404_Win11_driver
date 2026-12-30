// SPDX-License-Identifier: GPL-3.0-or-later
// Optional Windows Audio never installs USB filters.
using System;
using System.IO;
using System.Text;
using System.Linq;
using System.Reflection;
using System.Security.Cryptography;
using System.Collections.Generic;
using Microsoft.Win32;
using System.Runtime.InteropServices;
sealed partial class Setup {
 static Stream Payload(string name){
  var s=Assembly.GetExecutingAssembly().GetManifestResourceStream(name.Replace('\\','/'));
  Require(s!=null,"Missing embedded resource "+name);
  return s;
 }
 static string TextResource(string name){
  using(var reader=new StreamReader(Payload(name),Encoding.UTF8))return reader.ReadToEnd();
 }
 static void VerifyPayload(string key,string hash){
  using(var input=Payload(key))using(var sha=SHA256.Create())
   Require(BitConverter.ToString(sha.ComputeHash(input)).Replace("-","")==hash,"Corrupt payload "+key);
 }
 static bool BridgeDependency(){
  try{
   var dir=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),"USBip");
   if(!File.Exists(Path.Combine(dir,"usbip.exe"))||
      !File.Exists(Path.Combine(dir,"libusbip.dll")))return false;
   foreach(string service in new[]{"usbip2_ude","usbip2_filter"}){
    using(var k=Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Services\"+service)){
     if(k==null||Convert.ToInt32(k.GetValue("Start",4))>=4)return false;
     string sys=(k.GetValue("ImagePath","") as string)??"";
     if(!sys.EndsWith(@"\"+service+".sys",StringComparison.OrdinalIgnoreCase))return false;
    }
   }
   return true;
  }catch{return false;}
 }
}
