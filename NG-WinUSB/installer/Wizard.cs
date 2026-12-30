// SPDX-License-Identifier: GPL-3.0-or-later
using System;
using System.IO;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Runtime.InteropServices;
using Microsoft.Win32;

sealed partial class Setup {
 Window window;
 bool busy,done;
 State state;
 T Find<T>(string name) where T:class{return (T)window.FindName(name);}
 void Inspect(State value){
  state=value;
  bool blocked=state.mode==Mode.Blocked;
  bool maintenance=state.mode==Mode.Maintain;
  bool update=state.mode==Mode.Update;
  Find<TextBlock>("Release").Text=Build.Version.Replace("-beta.","   BETA ");
  Find<TextBlock>("TitleLine").Text=blocked?"Installation nicht möglich":maintenance?"Komponenten verwalten":update?"0404 NG aktualisieren":"Komponenten auswählen";
  Find<TextBlock>("Plan").Text="Das Setup installiert die Software für alle Benutzer. Die USB-Zuordnung mit WinUSB und persönliche Einstellungen bleiben erhalten.";
  Find<TextBlock>("Note").Text=state.reason??"Bitte vor dem Start alle 0404-Anwendungen schließen.";
  Find<TextBlock>("WdmHint").Text=state.dependency?"Audio und MIDI separat im Startmenü starten":"Benötigt separat installiertes usbip-win2";
  Find<CheckBox>("Digital").IsChecked=state.digital;
  Find<CheckBox>("Wdm").IsChecked=state.audio;
  Find<CheckBox>("Wdm").IsEnabled=state.dependency||state.audio;
  Find<Button>("Action").Content=blocked?"Erneut prüfen":maintenance?"Ändern / Reparieren":update?"Aktualisieren":"Installieren";
  Find<Button>("Remove").Visibility=maintenance?Visibility.Visible:Visibility.Collapsed;
  Find<Border>("Options").IsEnabled=!blocked;
 }
 async void Change(bool remove){
  if(busy)return;
  if(done){window.Close();return;}
  if(state.mode==Mode.Blocked){Inspect(Read());return;}
  if(remove&&MessageBox.Show(window,"0404 NG mit allen installierten Komponenten entfernen?","0404 NG",MessageBoxButton.YesNo,MessageBoxImage.Question,MessageBoxResult.No)!=MessageBoxResult.Yes)return;
  bool digital=Find<CheckBox>("Digital").IsChecked==true;
  bool audio=Find<CheckBox>("Wdm").IsChecked==true;
  var note=Find<TextBlock>("Note");
  busy=true;
  var body=(UIElement)window.Content;body.IsEnabled=false;
  note.Text="Windows-Bestätigung und Paketprüfung laufen …";
  try{
   bool reboot=await Task.Run(()=>Apply(state.mode,digital,audio,remove));
   done=true;
   Find<TextBlock>("TitleLine").Text=remove?"0404 NG wurde entfernt":"Einrichtung abgeschlossen";
   Find<TextBlock>("Plan").Text=remove?"Persönliche Einstellungen und USB-Zuordnung bleiben erhalten.":"Das Control Panel befindet sich im Startmenü. Die E-MU benötigt die separate WinUSB-Zuordnung.";
   note.Text=reboot?"Windows benötigt einen Neustart.":(!remove&&audio)?"Windows-Audio und MIDI im Startmenü getrennt starten.":"Du kannst das Fenster schließen.";
   Find<Button>("Remove").Visibility=Find<Button>("Cancel").Visibility=Find<Border>("Options").Visibility=Visibility.Collapsed;
   Find<Button>("Action").Content="Fertig";
  }catch(Exception e){note.Text=e.Message;}
  finally{busy=false;body.IsEnabled=true;}
 }
 void Notices(){
  var text=String.Join("\r\n\r\n",Build.Notices.Select(x=>x+"\r\n\r\n"+TextResource(x)));
  var t=new TextBox{Text=text,IsReadOnly=true,TextWrapping=TextWrapping.Wrap,VerticalScrollBarVisibility=ScrollBarVisibility.Auto,
    Margin=new Thickness(12),Padding=new Thickness(14),FontSize=14};
  new Window{Owner=window,Title="0404 NG · Lizenzen und Einrichtung",Content=t,Width=740,Height=560,WindowStartupLocation=WindowStartupLocation.CenterOwner}.ShowDialog();
 }
 void Open(string preview,Mode mode){
  using(var xml=Payload("Wizard.xaml"))window=(Window)XamlReader.Load(xml);
  window.Closing+=(s,e)=>{if(busy)e.Cancel=true;};
  Find<Button>("Legal").Click+=delegate{Notices();};
  Find<Button>("Action").Click+=delegate{Change(false);};
  Find<Button>("Remove").Click+=delegate{Change(true);};
  Find<Button>("Cancel").Click+=delegate{window.Close();};
  Inspect(preview==null?Read():new State{mode=mode,dependency=mode!=Mode.Install,audio=mode==Mode.Maintain,reason=mode==Mode.Blocked?"Die ASIO-Einträge gehören zu einer anderen Installation. Diese bitte zuerst entfernen.":null});
  if(preview==null){window.ShowDialog();return;}
  var root=(FrameworkElement)window.Content;
  root.Measure(new Size(678,546));root.Arrange(new Rect(0,0,678,546));root.UpdateLayout();
  var canvas=new DrawingVisual();
  using(var d=canvas.RenderOpen()){
   d.DrawRectangle(window.Background,null,new Rect(0,0,678,546));
   d.DrawRectangle(new VisualBrush(root),null,new Rect(28,22,root.ActualWidth,root.ActualHeight));
  }
  var bmp=new RenderTargetBitmap(678,546,96,96,PixelFormats.Pbgra32);
  bmp.Render(canvas);
  var encoder=new PngBitmapEncoder();encoder.Frames.Add(BitmapFrame.Create(bmp));
  using(var f=File.Create(preview))encoder.Save(f);
  Require(root.ActualWidth>500 && root.ActualHeight>400,"Preview layout");
 }
 [STAThread] static int Main(string[] args){
  try{
   if(args.Length==1&&args[0]=="--inspect"){
    State current=Read();
    Console.WriteLine(current.mode+" "+current.reason);
    return current.mode==Mode.Blocked?3:0;
   }
   if(args.Length==1&&args[0]=="--self-test"){Test();return 0;}
   if(args.Length==2&&args[0]=="--preview"){
    foreach(Mode mode in Enum.GetValues(typeof(Mode)))new Setup().Open(args[1]+"-"+mode+".png",mode);
    return 0;
   }
   if(args.Length!=0)return 2;
   new Setup().Open(null,Mode.Install);
   return 0;
  }catch(Exception e){
   if(args.Length==0)MessageBox.Show(e.Message,"0404 NG");
   Console.Error.WriteLine(e);
   return 1;
  }
 }
}
