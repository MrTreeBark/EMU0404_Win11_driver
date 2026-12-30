# SPDX-License-Identifier: GPL-3.0-or-later
# Build an embedded-cabinet MSI using only the Windows SDK runtime.
$upgrade='{81E38B86-440E-4279-8EF3-8ACC7AC3B53D}'
function Get-StableGuid([string]$id){
 $hash=[Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes("0404ng/$upgrade/$id"))
 return [Guid]::new([byte[]]$hash[0..15]).ToString('B').ToUpperInvariant()
}
$product=Get-StableGuid "product/$version"
$msi="$Work\package.msi"
$tables="$Work\idt"
[void][IO.Directory]::CreateDirectory($tables)
$schema=@{}
$records=@{}
function New-Table([string]$name,[string]$keys,[string]$fields){
 $cols=$fields.Split(' ')
 $schema[$name]=$cols
 $records[$name]=[Collections.Generic.List[string]]::new()
 $records[$name].Add((($cols|ForEach-Object {$_.Split(':')[0]}) -join "`t"))
 $records[$name].Add((($cols|ForEach-Object {$_.Split(':')[1]}) -join "`t"))
 $records[$name].Add("$name`t"+$keys.Replace(' ',"`t"))
}
function Add-Row([string]$table){
 if($args.Count -ne $schema[$table].Count){throw "Field count $table $args"}
 $records[$table].Add(($args -join "`t"))
}
New-Table Property Property 'Property:s72 Value:l0'
New-Table Directory Directory 'Directory:s72 Directory_Parent:S72 DefaultDir:l255'
New-Table Feature Feature 'Feature:s38 Feature_Parent:S38 Title:L64 Description:L255 Display:I2 Level:i2 Directory_:S72 Attributes:i2'
New-Table Component Component 'Component:s72 ComponentId:S38 Directory_:s72 Attributes:i2 Condition:S255 KeyPath:S72'
New-Table FeatureComponents 'Feature_ Component_' 'Feature_:s38 Component_:s72'
New-Table File File 'File:s72 Component_:s72 FileName:l255 FileSize:i4 Version:S72 Language:S20 Attributes:I2 Sequence:i2'
New-Table Media DiskId 'DiskId:i2 LastSequence:i2 DiskPrompt:L64 Cabinet:S255 VolumeLabel:S32 Source:S72'
New-Table Registry Registry 'Registry:s72 Root:i2 Key:l255 Name:L255 Value:L0 Component_:s72'
New-Table Shortcut Shortcut 'Shortcut:s72 Directory_:s72 Name:l128 Component_:s72 Target:s72 Arguments:S255 Description:L255 Hotkey:I2 Icon_:S72 IconIndex:I2 ShowCmd:I2 WkDir:S72'
New-Table Upgrade 'UpgradeCode VersionMin VersionMax Language Attributes' 'UpgradeCode:s38 VersionMin:S20 VersionMax:S20 Language:S255 Attributes:i4 Remove:S255 ActionProperty:s72'
New-Table LaunchCondition Condition 'Condition:s255 Description:l255'
# AppSearch queries this table even for raw registry searches. No rows:
# a matching Signature row would turn a registry lookup into a file search.
New-Table Signature Signature 'Signature:s72 FileName:s255 MinVersion:S20 MaxVersion:S20 MinSize:I4 MaxSize:I4 MinDate:I4 MaxDate:I4 Languages:S255'
New-Table RegLocator Signature_ 'Signature_:s72 Root:i2 Key:s255 Name:S255 Type:I2'
New-Table AppSearch 'Property Signature_' 'Property:s72 Signature_:s72'
New-Table InstallExecuteSequence Action 'Action:s72 Condition:S255 Sequence:I2'
New-Table InstallUISequence Action 'Action:s72 Condition:S255 Sequence:I2'
$properties=[ordered]@{ProductCode=$product;UpgradeCode=$upgrade;ProductVersion=$msiVersion;ProductName="E-MU 0404 NG $version";Manufacturer='0404 NG Community';ProductLanguage='1033';ALLUSERS='1';INSTALLLEVEL='1';ARPNOMODIFY='1';ARPNOREPAIR='1';SecureCustomProperties='RELATED;BLOCKED';MSIRESTARTMANAGERCONTROL='Disable'}
foreach($pair in $properties.GetEnumerator()){Add-Row Property $pair.Key $pair.Value}
Add-Row Upgrade $upgrade '' $msiVersion '' 0 '' RELATED
Add-Row Upgrade $upgrade $msiVersion '' '' 258 '' BLOCKED
Add-Row LaunchCondition 'Installed OR NOT BLOCKED' 'A newer or equivalent version is already installed.'
Add-Row LaunchCondition 'Installed OR (VersionNT64 AND NOT Arm64)' 'This package requires 64-bit Windows on x64.'
Add-Row Directory TARGETDIR '' SourceDir
Add-Row Directory ProgramFiles64Folder TARGETDIR .
Add-Row Directory ProgramFilesFolder TARGETDIR .
Add-Row Directory ProgramMenuFolder TARGETDIR .
Add-Row Directory Native ProgramFiles64Folder '0404NG|0404 NG'
Add-Row Directory Client ProgramFilesFolder '0404NG|0404 NG'
Add-Row Feature Core '' 'ASIO and Control Panel' '' 1 1 '' 16
Add-Row Feature Digital '' 'ASIO 4x4 (experimental)' '' 2 2 '' 0
Add-Row Feature WindowsAudio '' 'Windows Audio and MIDI' '' 3 2 '' 0
$i=0
$ddf=@('.OPTION EXPLICIT','.Set CabinetNameTemplate=payload.cab','.Set DiskDirectoryTemplate=.','.Set CompressionType=MSZIP','.Set Cabinet=on','.Set Compress=on','.Set MaxDiskSize=0','.Set MaxCabinetSize=0','.Set MaxDiskFileCount=0')
foreach($asset in $assets){
 $i++
 $x64=$asset.arch -eq 'x64'
 $dir=if($x64){'Native'}else{'Client'}
 $flags=if($x64){256}else{0}
 $component="C_$($asset.arch)_$($asset.id)"
 $key="F_$($asset.arch)_$($asset.id)"
 $info=Get-Item -LiteralPath $asset.path
 $v=if($info.Name -eq 'emu_windows.exe'){''}else{$fileVersion}
 if($v -and $info.VersionInfo.FileVersion -ne $v){throw "Version $($info.Name)"}
 Add-Row Component $component (Get-StableGuid $component) $dir $flags '' $key
 Add-Row FeatureComponents $asset.feature $component
 Add-Row File $key $component ("NG{0:000}.{1}|{2}" -f $i,$info.Extension.TrimStart('.'),$info.Name) $info.Length $v '' 512 $i
 # Keep the cabinet control file ASCII even under a non-ASCII source path.
 Copy-Item -LiteralPath $asset.path -Destination "$tables\$key" -Force
 $ddf+=$key+' '+$key
 if($asset.cls){
  $cls='SOFTWARE\Classes\CLSID\'+$asset.cls
  $asio='SOFTWARE\ASIO\'+$asset.title
  Add-Row Registry "class$i" 2 $cls '' $asset.title $component
  Add-Row Registry "dll$i" 2 "$cls\InprocServer32" '' "[#$key]" $component
  Add-Row Registry "thread$i" 2 "$cls\InprocServer32" ThreadingModel Apartment $component
  Add-Row Registry "name$i" 2 $asio CLSID $asset.cls $component
  Add-Row Registry "desc$i" 2 $asio Description $asset.title $component
  $kind=if($x64){18}else{2}
  foreach($label in 'Class','ASIO'){
   $ref="$label$i"
   $prop="CONFLICT_$($ref.ToUpperInvariant())"
   if($label -eq 'Class'){Add-Row RegLocator $ref 2 "$cls\InprocServer32" '' $kind}
   else{Add-Row RegLocator $ref 2 $asio CLSID $kind}
   Add-Row AppSearch $prop $ref
   Add-Row LaunchCondition "Installed OR RELATED OR NOT $prop" 'Another ASIO installation owns this driver. Remove it with its own installer first.'
  }
 }
 if($asset.id -eq 'Panel'){
  Add-Row Shortcut Panel ProgramMenuFolder 'NGCTRL|0404 NG Control Panel' $component "[#$key]" '' '' '' '' '' 1 Native
 }
 if($asset.id -eq 'Bridge'){
  Add-Row Shortcut MidiOn ProgramMenuFolder 'NGMIDI|0404 NG MIDI - Start' $component "[#$key]" '--midi' '' '' '' '' 1 Native
  Add-Row Shortcut MidiOff ProgramMenuFolder 'NGMIDIO|0404 NG MIDI - Stop' $component "[#$key]" '--stop-midi' '' '' '' '' 1 Native
  Add-Row Shortcut AudioOn ProgramMenuFolder 'NGSTART|0404 NG Windows Audio - Start' $component "[#$key]" '--background' '' '' '' '' 1 Native
  Add-Row Shortcut AudioOff ProgramMenuFolder 'NGSTOP|0404 NG Windows Audio - Stop' $component "[#$key]" '--stop' '' '' '' '' 1 Native
 }
}
Add-Row Media 1 $i '' '#payload.cab' '' ''
$sequence='FindRelatedProducts:25 AppSearch:50 LaunchConditions:100 ValidateProductID:700 CostInitialize:800 FileCost:900 CostFinalize:1000'
foreach($x in ($sequence.Split(' '))){
 $act,$pos=$x.Split(':')
 foreach($t in 'InstallExecuteSequence','InstallUISequence'){Add-Row $t $act '' $pos}
}
Add-Row InstallUISequence ExecuteAction '' 1300
foreach($x in 'InstallValidate:1400 InstallInitialize:1500 RemoveExistingProducts:1510 ProcessComponents:1600 UnpublishFeatures:1800 RemoveRegistryValues:2600 RemoveShortcuts:3200 RemoveFiles:3500 RemoveFolders:3600 CreateFolders:3700 InstallFiles:4000 CreateShortcuts:4500 WriteRegistryValues:5000 RegisterUser:6000 RegisterProduct:6100 PublishFeatures:6300 PublishProduct:6400 InstallFinalize:6600'.Split(' ')){
 $act,$pos=$x.Split(':')
 Add-Row InstallExecuteSequence $act '' $pos
}
function Invoke-MsiObject($obj,$method,[object[]]$parameters,[string]$kind='InvokeMethod'){
 $obj.GetType().InvokeMember($method,$kind,$null,$obj,$parameters)
}
Push-Location $tables
try{
 $ddf|Set-Content -Encoding ascii payload.ddf
 & "$env:windir\System32\makecab.exe" /F payload.ddf |Out-Null
 if($LASTEXITCODE){throw 'Cabinet build failed'}
 $engine=New-Object -ComObject WindowsInstaller.Installer
 $db=Invoke-MsiObject $engine OpenDatabase @($msi,3)
 foreach($name in $schema.Keys){
  $records[$name]|Set-Content -Encoding ascii "$name.idt"
  try{Invoke-MsiObject $db Import @($tables,"$name.idt")}catch{throw "$name $_"}
 }
 $view=Invoke-MsiObject $db OpenView @('INSERT INTO `_Streams` (`Name`, `Data`) VALUES (?, ?)')
 $rec=Invoke-MsiObject $engine CreateRecord @(2)
 Invoke-MsiObject $rec StringData @(1,'payload.cab') SetProperty
 Invoke-MsiObject $rec SetStream @(2,"$tables\payload.cab")
 Invoke-MsiObject $view Execute @($rec)
 Invoke-MsiObject $view Close @()
 $sum=Invoke-MsiObject $db SummaryInformation @(10) GetProperty
 foreach($entry in (@{1=1252;2='Installation Database';3='0404 NG';4='0404 NG Community';7='x64;1033';9=[Guid]::NewGuid().ToString('B').ToUpperInvariant();14=500;15=2;18='0404 NG Builder'}).GetEnumerator()){
  Invoke-MsiObject $sum Property @($entry.Key,$entry.Value) SetProperty
 }
 Invoke-MsiObject $sum Persist @()
 Invoke-MsiObject $db Commit @()
}finally{
 foreach($var in 'sum','view','rec','db','engine'){
  $obj=Get-Variable -Name $var -ValueOnly -ErrorAction SilentlyContinue
  if($obj -and [Runtime.InteropServices.Marshal]::IsComObject($obj)){[void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($obj)}
 }
 Pop-Location
}
