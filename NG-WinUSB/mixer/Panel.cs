// SPDX-License-Identifier: GPL-3.0-or-later
using System;
using System.IO;
using System.Reflection;
using System.Threading;
using System.Threading.Tasks;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Markup;
using System.Windows.Automation;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using Microsoft.Win32;
using System.Windows.Controls.Primitives;
internal sealed class Desk {
 const string key=@"Software\EMU0404NG\Panel";
 const int studio=0x8421, defaults=studio|(1<<18);
 readonly int[] masks={studio,0x2184,0x0211,0x21A5};
 readonly string[] labels={"Einzelspuren","Backing","Gitarre","Mix"};
 readonly string[] sources={"Eingang A","Eingang B","Backing L","Backing R"};
 readonly int[] rates={44100,48000,88200,96000,176400,192000};
 readonly Button[] pads=new Button[16],presets=new Button[4],mutes=new Button[4],hw=new Button[14];
 readonly Slider[] faders=new Slider[4];
 readonly TextBlock[] gain=new TextBlock[4],db=new TextBlock[4],over=new TextBlock[4],usbDb=new TextBlock[4];
 readonly Border[] bars=new Border[4],usbBars=new Border[4];
 readonly Border[] sums=new Border[4];
 readonly bool[] muted=new bool[4];
 // The 28 px thumb travels over 156 px. All meters use its centre as reference.
 const int bottomDb=-60,topDb=24;
 const double travel=156,thumbHalf=14;
 const int fullScale=8388608;
 readonly int[,] peaks=new int[8,4];
 int cursor,previousPid,previousTap;
 readonly Window window;
 readonly CheckBox comp,scope;
 readonly DispatcherTimer timer=new DispatcherTimer();
 readonly Button[][] choices=new Button[2][];
 int[] saved={defaults,0,0,0,0};
 int mask,rate,buffer,lastMode=-9,miss,serial=-1;
 bool loading,querying;
 [DllImport("emu0404_winusb_asio.dll",ExactSpelling=true)]
 static extern int EmuPanelState(int action,[Out]int[] data,int count);
 [DllImport("emu0404_winusb_asio.dll",ExactSpelling=true)]
 static extern int EmuMixNotify();
 [DllImport("kernel32.dll")] static extern bool SetDefaultDllDirectories(uint paths);
 [DllImport("user32.dll")] static extern bool SetProcessDPIAware();
 T At<T>(string id) where T:class{return (T)window.FindName(id);}
 static Brush Ink(string v){var b=(Brush)new BrushConverter().ConvertFromString(v);b.Freeze();return b;}
 static readonly Brush dim=Ink("#B1BECD"),teal=Ink("#6CE3C5"),pale=Ink("#354252"),dark=Ink("#11212A"),blue=Ink("#88BDFC"),amber=Ink("#F8AF66"),red=Ink("#FF777B"),off=Ink("#101820");
 static TextBlock Text(string text,Brush color){
  return new TextBlock{Text=text,Foreground=color,VerticalAlignment=VerticalAlignment.Center,HorizontalAlignment=HorizontalAlignment.Center,FontSize=13};
 }
 void Cell(Grid grid,UIElement child,int row,int col){
  Grid.SetRow(child,row);Grid.SetColumn(child,col);grid.Children.Add(child);
 }
 void Mark(Button b,bool on,Brush color){
  b.Background=on?color:pale;b.Foreground=on?dark:Brushes.White;
 }
 static double HeightAt(double dbValue){
  return travel*(Math.Min(topDb,Math.Max(bottomDb,dbValue))-bottomDb)/(topDb-bottomDb);
 }
 static double Y(double dbValue){return thumbHalf+travel-HeightAt(dbValue);}
 static void Place(Canvas canvas,FrameworkElement element,double x,double y){
  Canvas.SetLeft(element,x);Canvas.SetTop(element,y);canvas.Children.Add(element);
 }
 static TextBlock Label(string value,Brush color,double width,double size){
  var t=Text(value,color);t.FontFamily=new FontFamily("Consolas");t.FontSize=size;
  t.TextAlignment=TextAlignment.Center;t.Width=width;t.Height=16;return t;
 }
 static void Scale(Canvas canvas,bool bus,Brush accent){
  foreach(int step in new[]{24,12,0,-10,-20,-30,-40,-50,-60}){
   double y=Y(step);
   Brush tint=step==0?accent:dim;
   var label=Label(step>0?"+"+step:step.ToString(),tint,30,12);
   if(step==0)label.FontWeight=FontWeights.Bold;
   Place(canvas,label,bus?0:45,y-8);
   Brush tick=step==0?accent:pale;
   if(!bus)Place(canvas,new Border{Width=34,Height=1,Background=tick},8,y);
   if(bus||step<=0)Place(canvas,new Border{Width=bus?82:36,Height=1,Background=tick},bus?28:78,y);
  }
 }
 static Border Bar(Canvas canvas,double x,double width,bool bus,Brush color){
  var fill=new Border{Height=0,Background=color,VerticalAlignment=VerticalAlignment.Bottom};
  double max=bus?topDb:0;
  Place(canvas,new Border{Width=width,Height=HeightAt(max),Background=off,Child=fill},x,Y(max));
  // Only the floating-point mix can have peaks above 0 dBFS.
  if(bus)Place(canvas,new Border{Width=width,Height=HeightAt(max)-HeightAt(0),Background=Ink("#2AFF777B")},x,Y(max));
  for(int step=bottomDb+5;step<max;step+=5){
   Place(canvas,new Border{Width=width,Height=1,Background=step==0?amber:Ink("#70101820")},x,Y(step));
  }
  return fill;
 }
 void Strip(int n){
  Brush color=n<2?teal:blue;
  var buses=At<Canvas>("Sums");
  if(n==0)Scale(buses,true,amber);
  sums[n]=Bar(buses,34+20*n,12,true,amber);
  Place(buses,Label((n+1).ToString(),dim,20,12),30+20*n,172);
  var col=new StackPanel();
  col.Children.Add(new Border{Background=color,Height=3,CornerRadius=new CornerRadius(2)});
  var title=Text(sources[n],Brushes.White);title.Margin=new Thickness(0,6,0,0);
  title.FontSize=16;title.Height=23;title.FontWeight=FontWeights.SemiBold;col.Children.Add(title);
  gain[n]=Label("0,0 dB",color,118,14);gain[n].Height=19;gain[n].Margin=new Thickness(0,2,0,0);col.Children.Add(gain[n]);
  var canvas=new Canvas{Height=184,Width=120,HorizontalAlignment=HorizontalAlignment.Center};
  Scale(canvas,false,color);
  var f=new Slider{Orientation=Orientation.Vertical,Minimum=bottomDb,Maximum=topDb,Value=0,SmallChange=.1,LargeChange=1,Height=184,Width=38,Style=(Style)window.Resources["fader"]};
  f.ToolTip="Verstärkung in dB · Doppelklick für 0 dB";
  AutomationProperties.SetName(f,"Pegel "+sources[n]);
  f.ValueChanged+=delegate{if(!loading)Update();};
  f.PreviewMouseDoubleClick+=delegate(object sender,System.Windows.Input.MouseButtonEventArgs e){f.Value=0;e.Handled=true;};
  faders[n]=f;Place(canvas,f,6,0);
  Place(canvas,Label("Peak",dim,42,12),75,9);
  Place(canvas,Label("dBFS",dim,42,12),75,24);
  bars[n]=Bar(canvas,88,16,false,color);
  col.Children.Add(canvas);
  var footer=new DockPanel{Margin=new Thickness(9,8,9,0)};
  mutes[n]=new Button{Content="M",Width=37,ToolTip="Stummschalten",Padding=new Thickness(3)};
  mutes[n].Click+=delegate{muted[n]=!muted[n];Update();};footer.Children.Add(mutes[n]);
  db[n]=Label("—",dim,60,14);db[n].Height=20;db[n].ToolTip="Spitzenpegel vor dem Fader in dBFS";
  footer.Children.Add(db[n]);col.Children.Add(footer);
  At<Panel>("Strips").Children.Add(new Border{Background=Ink("#19212B"),Child=col,Margin=new Thickness(4,0,4,0),CornerRadius=new CornerRadius(5)});
  var sm=new StackPanel{Margin=new Thickness(5,0,5,0)};
  usbDb[n]=Text("",dim);usbDb[n].FontFamily=new FontFamily("Consolas");usbDb[n].FontSize=12;
  usbBars[n]=new Border{Background=color,Width=0,HorizontalAlignment=HorizontalAlignment.Left};
  sm.Children.Add(usbDb[n]);sm.Children.Add(new Border{Background=off,Height=5,Child=usbBars[n],Margin=new Thickness(0,5,0,0)});
  At<Panel>("Usb").Children.Add(sm);
 }
 void Group(string name,int first,params string[] items){
  bool device=first>=2;
  var row=new DockPanel{Height=device?34:37};
  var title=Text(name,dim);title.Width=84;title.TextAlignment=TextAlignment.Left;
  row.Children.Add(title);
  var group=new UniformGrid{Rows=1};row.Children.Add(group);
  if(!device)choices[first]=new Button[items.Length];
  for(int k=0;k<items.Length;k++){
   int code=first+k,j=k;
   var b=new Button{Content=items[k],Margin=new Thickness(2,3,2,3),Padding=new Thickness(1,2,1,2),FontSize=13};
   if(device){hw[code]=b;b.IsEnabled=false;b.Click+=delegate{Poll(code>=12?code+1:code);};}
   else{choices[first][j]=b;b.Click+=delegate{if(first==0)rate=j;else buffer=j;Update();};}
   group.Children.Add(b);
  }
  At<Panel>(device?"Hardware":"Audio").Children.Add(row);
 }
 Desk(){
  using(var xml=Assembly.GetExecutingAssembly().GetManifestResourceStream("Window.xaml"))window=(Window)XamlReader.Load(xml);
  window.MaxHeight=SystemParameters.WorkArea.Height;
  window.MaxWidth=SystemParameters.WorkArea.Width;
  loading=true;
  Group("Soft Limiter",2,"Aus","Ein");Group("Digital Out",4,"S/PDIF","AES Pro");Group("Taktquelle",6,"Intern","Extern");
  Group("Gerät · kHz",8,"44,1","48","88,2","96","176,4","192");
  Group("Studio · kHz",0,"44,1","48","88,2","96","176,4","192");Group("Puffer",1,"128","256","512","1024");
  scope=At<CheckBox>("Scope");scope.Click+=delegate{Update();};
  comp=At<CheckBox>("Comp");comp.Click+=delegate{Update();};
  MakeDigitalMeters();
  var grid=At<Grid>("Matrix");
  for(int i=0;i<5;i++){
   grid.ColumnDefinitions.Add(new ColumnDefinition{Width=i==4?new GridLength(120):new GridLength(1,GridUnitType.Star)});
   if(i<4)grid.RowDefinitions.Add(new RowDefinition());
  }
  for(int i=0;i<4;i++){
   int u=i;Strip(u);
   var button=new Button{Content=labels[i],Margin=new Thickness(3,0,3,0)};
   button.Click+=delegate{mask=masks[u];Update();};
   presets[i]=button;At<Panel>("Presets").Children.Add(button);
   over[i]=Text("—",dim);over[i].FontFamily=new FontFamily("Consolas");Cell(grid,over[i],i,4);
   for(int j=0;j<4;j++){
    int k=i*4+j;
    var b=new Button{Margin=new Thickness(3),Padding=new Thickness(0),FontSize=13,Content="ASIO "+(i+1)};
    b.ToolTip=sources[j]+" → ASIO "+(i+1);
    b.Click+=delegate{mask^=1<<k;Update();};
    pads[k]=b;Cell(grid,b,i,j);
   }
  }
  At<Button>("Save").Click+=delegate{
   try{
    int[] wanted=Values();
    int[] mix=(int[])wanted.Clone();mix[0]=(mix[0]&0x33ffff)|(1<<18);
    byte[] data=new byte[20];Buffer.BlockCopy(mix,0,data,0,20);
    using(var k=Registry.CurrentUser.CreateSubKey(key)){
     k.SetValue("StudioRate",rate,RegistryValueKind.DWord);
     k.SetValue("SettingsV6",data,RegistryValueKind.Binary);
     if(!System.Linq.Enumerable.SequenceEqual(data,(byte[])k.GetValue("SettingsV6")))throw new IOException();
    }
    saved=wanted;Update();int clients=EmuMixNotify();
    Msg(clients>0?"Mix übernommen · ASIO-Vorgaben beim nächsten Öffnen":"Gespeichert · aktiv beim nächsten Öffnen");
   }catch(Exception){Msg("Einstellungen konnten nicht übernommen werden");}
  };
  At<Button>("Undo").Click+=delegate{Apply(saved);};
  At<Button>("ResetClip").Click+=delegate{Array.Clear(peaks,0,peaks.Length);Poll(12);};
  At<Button>("Refresh").Click+=delegate{Poll(1);};
  using(var k=Registry.CurrentUser.OpenSubKey(key)){
   object v=k==null?null:k.GetValue("SettingsV5");
   if(v is int && (int)v>=0 && (int)v<0x400000)saved[0]=(int)v;
   var data=k==null?null:k.GetValue("SettingsV6") as byte[];
   if(data!=null&&data.Length==20&&BitConverter.ToUInt32(data,0)<0x400000)Buffer.BlockCopy(data,0,saved,0,20);
  }
  using(var k=Registry.CurrentUser.OpenSubKey(key)){
   object r=k==null?null:k.GetValue("StudioRate");
   if(r is int && (int)r>=0 && (int)r<6)saved[0]=(saved[0]&0x33ffff)|RateCode((int)r);
  }
  At<Button>("Calibrate").Click+=delegate{Calibrate();};
  At<Button>("Diagnostics").Click+=delegate{Report();};
  Apply(saved);
  timer.Interval=TimeSpan.FromMilliseconds(55);
  timer.Tick+=delegate{Poll(0);};
  window.Loaded+=delegate{Poll(1);timer.Start();};
  window.Closed+=delegate{timer.Stop();};
 }
 static int RateCode(int i){return ((i&3)<<18)|((i&4)<<20);}
 static string LoopKey(int hz,int block){return "Loop64_"+hz+"_"+block;}
 static int Measurement(int hz,int block){
  using(var k=Registry.CurrentUser.OpenSubKey(key)){
   object v=k==null?null:k.GetValue(LoopKey(hz,block));
   if(v is int && (int)v>=2*block && (int)v<=hz/4)return (int)v;
  }
  return 0;
 }
 [DllImport("emu0404_winusb_asio.dll",ExactSpelling=true)]
 static extern int EmuHealth([Out]int[] data,int count);
 [DllImport("emu0404_winusb_asio.dll",ExactSpelling=true)]
 static extern int EmuMidiState([Out]uint[] data,int count);
 readonly uint[] midi=new uint[3];
 string midiDetails="";
 void ShowMidi(int state){
  var badge=At<TextBlock>("Midi");
  badge.Text=state==2?"MIDI aktiv":state==1?"MIDI wartet":state==0?"MIDI aus":"MIDI ?";
  badge.Foreground=state==2&&midi[2]==0?teal:state==0?dim:amber;
  midiDetails=state>0?String.Format("USB-MIDI   ·   Eingang {0}   ·   Ausgang {1}   ·   Überläufe {2}",midi[0],midi[1],midi[2]):"";
  badge.ToolTip=state>0?midiDetails:"Bei installierter Windows-Brücke im Startmenü unter 0404 NG MIDI starten.";
 }
 readonly int[] counters=new int[20];
 int polls;
 string Summary(){
  string[] why={"Keine","Lücke im Eingang","USB-Prozess neu verbunden","Wiedergabepuffer voll","Zeitüberschreitung","USB-Übertragung","Gerät belegt","USB-Paket verpasst","Taktfeedback","Verbindung unterbrochen"};
  int[] c=counters;
  string message="Aktive Verbindungen\n";
  int used=0;
  for(int j=0;j<6;j++){
   int kind=c[8+j];if(kind<1||kind>4)continue;
   message+="  "+(kind==1?"Windows":kind==2?"Mix":kind==4?"Digital":"Studio")+"   ·   "+c[14+j]+" Samples\n";used++;
  }
  if(used==0)message+="  Keine\n";
  message+="\nEingangslücken    "+c[1]+"\nFehlende Samples (bekannt)    "+c[0]+
   "\nWiederverbindungen    "+c[2]+"\nWiedergabeüberläufe    "+c[3]+
   "\nUSB-Verluste    "+c[5]+"\nFehler    "+c[4];
  int reason=c[6];
  if(reason>0&&reason<why.Length){
   uint delta=unchecked((uint)(Environment.TickCount-c[7]));
   message+="\n\n"+DateTime.Now.AddMilliseconds(-1.0*delta).ToString("HH:mm:ss")+"   ·   "+why[reason];
  }
  if(midiDetails.Length!=0)message+="\n\n"+midiDetails;
  return message;
 }
 void Report(){
  string report=Summary();
  if(MessageBox.Show(window,report+"\n\nBericht als Text speichern?","E-MU 0404 · Diagnose",MessageBoxButton.YesNo,MessageBoxImage.Information,MessageBoxResult.No)==MessageBoxResult.Yes){
   var dialog=new SaveFileDialog{Filter="Text (*.txt)|*.txt",FileName="EMU0404-Diagnose.txt"};
   if(dialog.ShowDialog(window)==true)try{File.WriteAllText(dialog.FileName,report);}catch(IOException){Msg("Speichern fehlgeschlagen");}catch(UnauthorizedAccessException){Msg("Kein Schreibzugriff");}
  }
 }
 static int RunTest(int hz,int frames){
  var si=new System.Diagnostics.ProcessStartInfo(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"emu0404_calibrate.exe"),
    "--loop-L-A "+hz+" "+frames){UseShellExecute=false,RedirectStandardOutput=true,CreateNoWindow=true};
  using(var child=System.Diagnostics.Process.Start(si)){
   string output=child.StandardOutput.ReadToEnd();
   child.WaitForExit();if(child.ExitCode!=0)return 0;
   var found=System.Text.RegularExpressions.Regex.Match(output,@"MEASURED "+hz+" "+frames+@" (\d+) ");
   if(found.Success)return int.Parse(found.Groups[1].Value);
  }
  return 0;
 }
 async void Calibrate(){
  int hz=rates[rate],block=128<<buffer;
  string ask="Main Out L mit Eingang A verbinden.\nDirect Monitor und Phantomspannung aus, Gain niedrig, Lautsprecher leise. Andere Streams stoppen.\n\nVier leise Messimpulse bei "+hz+" Hz und "+block+" Samples ausgeben und den Messwert speichern?";
  if(MessageBox.Show(window,ask,"Kabelmessung",MessageBoxButton.OKCancel,MessageBoxImage.Question,MessageBoxResult.Cancel)!=MessageBoxResult.OK)return;
  window.IsEnabled=false;Msg("Messung läuft …");
  try{
   int total=await Task.Run(delegate{return RunTest(hz,block);});
   if(total>=2*block&&total<=hz/4){
    using(var k=Registry.CurrentUser.CreateSubKey(key))k.SetValue(LoopKey(hz,block),total,RegistryValueKind.DWord);
    Update();Msg("Messung gespeichert · Keine zusätzliche Korrektur in der DAW verwenden");
   }else Msg("Kein stabiler Rücklauf · Kabel, Pegel und Gerätebelegung prüfen");
  }catch(Exception){Msg("Messung fehlgeschlagen");}
  finally{window.IsEnabled=true;}
 }
 void Msg(string msg){At<TextBlock>("Feedback").Text=msg;}
 int[] Values(){
  int[] data=new int[5];
  data[0]=mask|(buffer<<16)|RateCode(rate)|(comp.IsChecked==true?1<<20:0)|(scope.IsChecked==true?1<<21:0);
  for(int i=0;i<4;i++)data[i+1]=(muted[i]?-2000:0)+(int)Math.Round(faders[i].Value*10);
  return data;
 }
 void Apply(int[] x){
  loading=true;int v=x[0];mask=v&65535;buffer=(v>>16)&3;rate=((v>>18)&3)+((v&0x400000)!=0?4:0);
  scope.IsChecked=(v&(1<<21))!=0;comp.IsChecked=(v&(1<<20))!=0;
  for(int i=0;i<4;i++){
   muted[i]=x[i+1]<-600;
   var db10=x[i+1]+(muted[i]?2000:0);
   faders[i].Value=db10>=-600&&db10<=240?db10/10.0:0;
  }
  loading=false;Update();
 }
 void Update(){
  bool shared=true;
  int measured=Measurement(rates[rate],128<<buffer);
  bool calibrated=measured>0;
  for(int j=0;j<6;j++)Mark(choices[0][j],rate==j,blue);
  for(int i=0;i<16;i++){
   bool selected=((shared?mask:0x21)&(1<<i))!=0;
   var b=pads[i];b.IsEnabled=shared;Mark(b,selected,(i%4)<2?teal:blue);
   AutomationProperties.SetName(b,b.ToolTip.ToString()+(selected?" aktiv":" aus"));
  }
  for(int i=0;i<4;i++){
   Mark(presets[i],shared&&mask==masks[i],amber);
   Mark(mutes[i],muted[i],red);
   Mark(choices[1][i],buffer==i,blue);
   faders[i].IsEnabled=shared;mutes[i].IsEnabled=shared;
   gain[i].Text=muted[i]?"MUTE":faders[i].Value.ToString("+0.0;-0.0;0.0")+" dB";
   gain[i].Foreground=muted[i]?red:(i<2?teal:blue);
  }
  At<TextBlock>("Hint").Text="Mix   ·   48 kHz     /     A und B analog     /     L und R Backing";
  At<TextBlock>("Timing").Text=String.Format("{0:0.00} ms je Puffer",1000.0*(128<<buffer)/rates[rate]);
  comp.IsEnabled=true;
  At<TextBlock>("CompHint").Text=calibrated?String.Format("Hin und zurück    {0} Samples   ·   {1:0.00} ms",measured,measured*1000.0/rates[rate]):"Für diesen Puffer liegt keine Messung vor.";
  bool changed=!System.Linq.Enumerable.SequenceEqual(Values(),saved);
  At<Button>("Undo").IsEnabled=At<Button>("Save").IsEnabled=changed;
  Msg(changed?"Ungespeicherte Änderungen":rate==1?"Studio   ·   A / B     /     Mehrclient":"Studio   ·   A / B     /     Exklusiv");
 }
 static double Decibels(int raw){return raw<=0?double.NegativeInfinity:20*Math.Log10((double)raw/fullScale);}
 static string Level(int raw){
  return raw<=0?"−∞":Decibels(raw).ToString("+0.0;-0.0;0.0");
 }
 // The label and bar always describe the same measured peak (four UI polls).
 int Peak(int channel,int raw){
  peaks[channel,cursor]=raw;
  for(int j=0;j<4;j++)raw=Math.Max(raw,peaks[channel,j]);
  return raw;
 }
 static Brush Tint(int raw,int i){
  return raw>=fullScale-1?red:raw>=5939500?amber:i<2?teal:blue;
 }
 readonly Border[] directBars=new Border[8];
 readonly TextBlock[] directLevels=new TextBlock[8];
 void MakeDigitalMeters(){
  var host=At<StackPanel>("DigitalMeters");
  string[] names={"1   Analog A","2   Analog B","3   S/PDIF L","4   S/PDIF R","1   Main L","2   Main R","3   S/PDIF L","4   S/PDIF R"};
  for(int n=0;n<8;n++){
   if(n%4==0){
    var scale=new Canvas{Height=38,Margin=new Thickness(0,n==0?0:14,0,0)};
    Place(scale,Label(n==0?"Eingänge":"Ausgänge",Brushes.White,110,15),0,6);
    foreach(int tick in new[]{-60,-48,-36,-24,-12,-6,0})
     Place(scale,Label(tick.ToString(),dim,34,12),128+(tick+60)*7,9);
    Place(scale,Label("dBFS",dim,58,12),582,9);
    host.Children.Add(scale);
   }
   var c=new Canvas{Height=45};
   Place(c,Label(names[n],Brushes.White,116,14),0,10);
   Place(c,new Border{Background=off,Width=420,Height=13,CornerRadius=new CornerRadius(2)},145,13);
   directBars[n]=new Border{Width=0,Height=13};
   Place(c,directBars[n],145,13);
   for(int tick=0;tick<60;tick+=6)Place(c,new Border{Background=Ink("#80202B36"),Height=13,Width=1},145+tick*7,13);
   directLevels[n]=Label("—",dim,65,14);Place(c,directLevels[n],579,10);
   host.Children.Add(c);
  }
 }
 void ShowDirect(bool active,int[] v){
  Visibility on=active?Visibility.Visible:Visibility.Collapsed;
  Visibility offView=active?Visibility.Collapsed:Visibility.Visible;
  At<Border>("MixView").Visibility=At<StackPanel>("MixPrefs").Visibility=offView;
  At<Border>("DigitalView").Visibility=At<TextBlock>("DirectInfo").Visibility=on;
  At<StackPanel>("Audio").Visibility=At<TextBlock>("Timing").Visibility=offView;
  At<TextBlock>("Feedback").Visibility=offView;
  At<TextBlock>("DirectStatus").Visibility=on;
  if(!active)return;
  int[] indices={3,4,27,28,5,6,29,30};
  for(int n=0;n<8;n++){
   int raw=v[indices[n]];
   directLevels[n].Text=Level(raw);
   directBars[n].Width=7*Math.Max(0,Math.Min(60,60+Decibels(raw)));
   directLevels[n].Foreground=directBars[n].Background=Tint(raw,n%4);
  }
 }
 void ShowState(int mode,int[] v){
  bool live=mode==2,connected=mode>0;
  if(live&&lastMode==2&&serial==v[2]){
   if(++miss>10){mode=0;connected=live=false;}
  }else miss=0;
  serial=v[2];lastMode=mode;
  ShowDirect(live && v.Length>=31 && v[26]==4,v);
  var status=At<TextBlock>("Status");
  status.Text=connected?String.Format("{0}   ·   {1:N0} Hz   ·   {2}",live?"Aktiv":"Bereit",v[0],v[9]==1?"Extern":v[9]==0?"Intern":"Takt ?"):
    mode==-4?"Änderung nur im Leerlauf":mode==-2?"Änderung nicht bestätigt":"Leerlauf oder getrennt";
  status.Foreground=connected?teal:amber;
  At<TextBlock>("Firmware").Text=connected&&v[14]>0?"Firmware "+(v[14]/100)+"."+(v[14]%100).ToString("00"):"WinUSB";
  At<TextBlock>("Digital").Text="Digital In   "+(!connected||v[11]<0?"—":v[11]==0?"Kein Signal":v[11]+" Hz")+
    (!connected?"":(v[12]==1?"   LOCK":v[12]==0?"   FREE":"   —")+(v[13]==1?"   SRC":""));
  var details=At<Button>("Diagnostics");
  details.Foreground=(counters[6]>0?amber:Brushes.White);
  details.ToolTip=counters[6]>0?"Ereignis erkannt · Aufnahme prüfen":"Verbindungen und Ereignisse";
  At<TextBlock>("Health").Text=live?"Streams "+v[8]+"    USB-Verluste "+v[7]:"USB 2.0    /    "+(connected?"Kein Stream":"Auslesen zum Prüfen");
  for(int i=2;i<14;i++){
   bool selected=i<4?v[1]==i-2:i<6?v[10]==(i==4?1:3):i<8?v[9]==i-6:v[0]==rates[i-8];
   Mark(hw[i],connected&&selected,amber);
   hw[i].IsEnabled=connected&&(selected||(i<4?(v[1]==0||v[1]==1):i<6?(v[10]==1||v[10]==3):
      !live&&(i==6?v[9]==1:i==7?v[9]==0&&v[11]==v[0]:v[9]==0)));
   hw[i].IsHitTestVisible=hw[i].Focusable=!selected;
  }
  At<TextBlock>("LockHint").Text=live?"Takt und Rate nur im Leerlauf ändern.":connected?"Geräteeinstellungen wirken sofort.":"";
  bool tap=live&&v[24]!=0;
  if(!tap||previousTap!=v[24]||previousPid!=v[25])Array.Clear(peaks,0,peaks.Length);
  previousTap=tap?v[24]:0;previousPid=tap?v[25]:0;
  var badge=At<TextBlock>("SumState");
  badge.Text=tap?"Aktiv":"Inaktiv";
  badge.Foreground=tap?amber:dim;
  At<Canvas>("Sums").Opacity=tap?1:.55;
  At<Button>("ResetClip").IsEnabled=tap&&v[23]!=0;
  At<TextBlock>("SourceStatus").Text=tap?"Eingang vor Fader   ·   Summe nach Fader":"Aufnahmemix inaktiv";
  string[] names={"A","B","L","R"};
  for(int i=0;i<4;i++){
   int raw=tap?Peak(i,v[15+i]):0;
   bars[i].Height=HeightAt(Decibels(Math.Min(raw,fullScale)));bars[i].Background=Tint(raw,i);
   db[i].Text=tap?Level(raw):"—";db[i].Foreground=raw>0?Tint(raw,i):dim;
   bool clipped=tap&&(v[23]&(1<<i))!=0;
   int sum=tap?Peak(i+4,v[19+i]):0;
   sums[i].Height=HeightAt(Decibels(sum));sums[i].Background=clipped?red:amber;
   over[i].Text=tap?(clipped?"OVER ":"")+Level(sum):"—";over[i].Foreground=clipped?red:sum>0?amber:dim;
   int usb=live?v[i+3]:0;
   usbDb[i].Text=names[i]+" "+(live?Level(usb):"—");usbBars[i].Width=68*HeightAt(Decibels(usb))/HeightAt(0);
   usbBars[i].Background=Tint(usb,i);
  }
  cursor=(cursor+1)%4;
 }
 async void Poll(int action){
  if(querying)return;
  querying=true;var a=new int[31];
  try{
   if((polls++%8)==0){EmuHealth(counters,counters.Length);ShowMidi(EmuMidiState(midi,midi.Length));}
   int mode=action==0?EmuPanelState(0,a,a.Length):await Task.Run(delegate{return EmuPanelState(action,a,a.Length);});
   if(mode==0 && action==0){
    if(lastMode==2){ShowState(0,a);return;}
    if(polls%16!=0)return;
    int presence=await Task.Run(delegate{return EmuPanelState(15,a,a.Length);});
    if(presence!=3){
     ShowState(0,a);
     At<TextBlock>("Status").Text="Getrennt oder nicht bereit";
     return;
    }
    if(lastMode==1)return;
    // Read the hardware once on a transition, never on a steady idle poll.
    mode=await Task.Run(delegate{return EmuPanelState(1,a,a.Length);});
   }
   ShowState(mode,a);
   if(action>=2&&action!=12)Msg(mode>0?"Geräteeinstellung bestätigt":"Änderung nicht bestätigt · erneut auslesen");
  }catch(Exception){timer.Stop();ShowState(-1,a);At<TextBlock>("Status").Text="Treiber nicht verfügbar";}
  finally{querying=false;}
 }
 void Test(string output,bool usbOnly,bool digital){
  for(int q=0;q<6;q++){
   int word=studio|RateCode(q)|(3<<16)|(1<<21);
   Apply(new int[]{word,0,0,0,0});
   if(Values()[0]!=word||rate!=q||buffer!=3||!pads[0].IsEnabled)throw new Exception("Rate");
  }
  foreach(int m in masks){
   Apply(new int[]{m|(1<<18),0,0,0,0});
   if(Values()[0]!=(m|(1<<18)))throw new Exception("Preset");
  }
  Apply(new int[]{0x2f8421,0,0,0,0});
  if(!comp.IsEnabled||!pads[0].IsEnabled||!At<Button>("Undo").IsEnabled)throw new Exception("Guard");
  Apply(new int[]{defaults,0,0,0,0});
  if(!comp.IsEnabled||!pads[0].IsEnabled)throw new Exception("Studio");
  pads[0].RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
  if(mask!=0x8420)throw new Exception("Toggle");
  faders[0].Value=-9.5;if(Values()[1]!=-95)throw new Exception("Trim");
  mutes[0].RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
  if(Values()[1]!=-2095)throw new Exception("Mute");
  const int minus20=838861;
  saved=new int[]{0x400b7,-200,-60,-25,-25};Apply(saved);
  int[] v={48000,1,1,minus20,6800,3000000,2333000,0,2,0,1,0,0,0,804,minus20,0,fullScale,2333000,minus20,2*fullScale,0,0,2,2,101};
  ShowState(2,v);
  var root=At<Grid>("Root");var size=new Size(1088,684);
  root.Measure(size);root.Arrange(new Rect(size));root.UpdateLayout();
  var track=(Track)faders[0].Template.FindName("PART_Track",faders[0]);
  double centre=track.Thumb.TranslatePoint(new Point(0,track.Thumb.ActualHeight/2),root).Y;
  if(Math.Abs(centre-bars[0].TranslatePoint(new Point(),root).Y)>1.1||
     Math.Abs(centre-sums[0].TranslatePoint(new Point(),root).Y)>1.1||
     Math.Abs(bars[0].Height-156.0*40/84)>.01||db[0].Text!=(-20.0).ToString("0.0"))
     throw new Exception("Fader and source / sum peaks at -20");
  if(db[1].Text!="−∞"||bars[1].Height!=0||bars[2].Height!=HeightAt(0)||
     Math.Abs(sums[1].Height-HeightAt(6.0206))>.01||!over[1].Text.StartsWith("OVER +6")||
     !At<Button>("ResetClip").IsEnabled)throw new Exception("Silence / full scale / float headroom");
  v[15]=0;
  for(int j=0;j<4;j++){
   v[2]++;ShowState(2,v);
   if((bars[0].Height>0)!=(j<3)||db[0].Text!=Level(j<3?minus20:0))throw new Exception("Peak hold");
  }
  v[25]++;v[20]=0;v[23]=0;ShowState(2,v);
  if(sums[1].Height!=0||over[1].Text!="−∞")throw new Exception("Peak from previous app");
  v[24]=0;ShowState(2,v);
  if(bars[2].Height!=0||sums[0].Height!=0||db[2].Text!="—"||over[0].Text!="—"||
     usbBars[2].Width==0||At<TextBlock>("SumState").Text!="Inaktiv"||At<Button>("ResetClip").IsEnabled)
     throw new Exception("USB only");
  ShowState(0,v);
  if(usbBars[2].Width!=0||!usbDb[2].Text.EndsWith("—"))throw new Exception("Disconnected");
  saved=new int[]{0x40095,0,-60,-25,-25};Apply(saved);
  ShowState(2,new[]{48000,1,10,minus20,6800,3000000,2333000,0,usbOnly?1:2,0,1,0,0,0,804,minus20,6850,3000000,2333000,2900000,2200000,0,0,0,usbOnly?0:2,102});
  root.UpdateLayout();
  midi[0]=25;midi[1]=38;
  ShowMidi(2);
  if(!Summary().Contains("Ausgang 38") || At<TextBlock>("Midi").Text!="MIDI aktiv")throw new Exception("MIDI counters");
  if(usbOnly)ShowMidi(0);
  if(digital){
   ShowState(2,new[]{96000,0,15,minus20,0,1234567,2000000,0,1,0,1,96000,1,0,804,0,0,0,0,0,0,0,0,0,0,0,4,4200000,3800000,minus20,minus20});
   root.UpdateLayout();
   if(Math.Abs(directBars[0].Width-280)>0.01 || directBars[1].Width!=0 || directLevels[6].Text!=Level(minus20) ||
      directLevels[2].Text!=Level(4200000) || directLevels[4].Text!=Level(1234567) || At<Border>("MixView").Visibility!=Visibility.Collapsed)throw new Exception("Digital meters");
  }
  var render=new RenderTargetBitmap(1088,684,96,96,PixelFormats.Pbgra32);
  render.Render(root);var png=new PngBitmapEncoder();png.Frames.Add(BitmapFrame.Create(render));
  using(var f=File.Create(output))png.Save(f);
 }
 [STAThread] static int Main(string[] args){
  SetProcessDPIAware();SetDefaultDllDirectories(0xA00);
  try{
   if(args.Length==2&&(args[0]=="--preview"||args[0]=="--preview-usb"||args[0]=="--preview-digital")){
    new Desk().Test(args[1],args[0]=="--preview-usb",args[0]=="--preview-digital");return 0;
   }
   if(args.Length==1&&args[0]=="--probe"){
    var a=new int[31];int mode=EmuPanelState(1,a,a.Length);
    Console.WriteLine("mode={0} rate={1} limiter={2} ticks={3} loss={4} streams={5} clock={6} format={7} digital={8} lock={9} src={10} firmware={11} target={12} over={13}",mode,a[0],a[1],a[2],a[7],a[8],a[9],a[10],a[11],a[12],a[13],a[14],a[24],a[23]);return mode>0?0:1;
   }
   bool first;
   using(var mutex=new Mutex(true,@"Local\EMU0404NG.Panel."+System.Security.Principal.WindowsIdentity.GetCurrent().User.Value,out first)){
    if(!first){foreach(var p in System.Diagnostics.Process.GetProcessesByName("EMU0404Panel"))
     if(p.MainWindowHandle!=IntPtr.Zero){ShowWindow(p.MainWindowHandle,9);SetForegroundWindow(p.MainWindowHandle);}return 0;}
    var app=new Application();var desk=new Desk();return app.Run(desk.window);
   }
  }catch(Exception e){
   if(args.Length>0)Console.Error.WriteLine(e);
   else MessageBox.Show(e.Message,"E-MU 0404",MessageBoxButton.OK,MessageBoxImage.Error);
   return 1;
  }
 }
 [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr window);
 [DllImport("user32.dll")] static extern bool ShowWindow(IntPtr window,int mode);
}
