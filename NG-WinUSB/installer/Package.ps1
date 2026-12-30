#requires -Version 7.0
# SPDX-License-Identifier: GPL-3.0-or-later
param([Parameter(Mandatory)][string]$Work,[Parameter(Mandatory)][string]$Dist)
$ErrorActionPreference='Stop'
$n=Split-Path $PSScriptRoot
$framework="$env:windir\Microsoft.NET\Framework64\v4.0.30319"
$wpf=@("/reference:$framework\WPF\PresentationFramework.dll","/reference:$framework\WPF\PresentationCore.dll","/reference:$framework\WPF\WindowsBase.dll",'/reference:System.Xaml.dll','/reference:Microsoft.CSharp.dll')
. "$PSScriptRoot\Version.ps1"
$assets=@()
$inputs=[ordered]@{}
function New-Asset($arch,$id,$file,$feature='Core',$cls='',$title=''){
 $platform=if($arch -eq 'x64'){'x64'}else{'Win32'}
 $path="$Work\$platform\Release\$file"
 $inputs["$arch\$file"]=(Get-FileHash -LiteralPath $path).Hash
 [pscustomobject]@{arch=$arch;id=$id;path=$path;feature=$feature;cls=$cls;title=$title}
}
foreach($arch in 'x64','x86'){
 $assets+=New-Asset $arch Mix emu0404_winusb_asio.dll Core '{1d785239-8901-46cf-8fa9-c736c12c4b2f}' 'E-MU 0404 NG WinUSB'
 $assets+=New-Asset $arch Studio emu0404_studio.dll Core '{8a32eab5-a54a-45c0-8d42-4d6a76e3689b}' 'E-MU 0404 Studio'
 $assets+=New-Asset $arch Digital emu0404_digital.dll Digital '{2901e3ba-4ec1-49f7-bff7-c85756be8fa9}' 'E-MU 0404 Digital'
}
$assets+=New-Asset x64 Hub emu0404_hub.exe
$assets+=New-Asset x64 Calibrate emu0404_calibrate.exe
$assets+=New-Asset x64 Panel EMU0404Panel.exe
$assets+=New-Asset x64 Link asio_link.dll WindowsAudio
$assets+=New-Asset x64 Bridge emu_windows.exe WindowsAudio
. "$PSScriptRoot\Database.ps1"
. "$PSScriptRoot\TestPackage.ps1"
$resources=@("/resource:$msi,package.msi")
$lines=@("static class Build { internal const string Version=""$version"", Product=""$product"", Family=""$upgrade"", PackageVersion=""$msiVersion"", Digest=""$((Get-FileHash $msi).Hash)"";")
$lines+='internal static readonly string[][] Files = new string[][] {'
foreach($asset in $assets){
 $lines+='new string[]{"'+($asset.arch,$asset.feature,(Split-Path -Leaf $asset.path),$asset.cls,$asset.title -join '","')+'"},'
}
$docs=@('NOTICE.txt','licenses/GPL-3.0.txt','licenses/Virtual-Cables.txt','licenses/Go.txt','licenses/Go-PATENTS.txt','licenses/Go-x-net.txt','licenses/Go-x-net-PATENTS.txt')
$lines+='}; internal static readonly string[] Notices = new string[]{"'+($docs -join '","')+'"};}'
$lines|Set-Content "$Work\Payload.cs" -Encoding ascii
foreach($doc in ($docs+@('Wizard.xaml'))){$resources+="/resource:$PSScriptRoot\$doc,$doc"}
if(Test-Path -LiteralPath $Dist){
 $allowed=$docs+@("EMU0404-Setup-$version.exe","README.md","SHA256SUMS","payload.json","USB/Device.ps1","USB/Set-MI00.ps1","USB/Start-0404.ps1","USB/WinUSB-Interface.ps1","USB/mi00_driver.exe")
 foreach($file in Get-ChildItem -LiteralPath $Dist -Recurse -File -Force){
  if([IO.Path]::GetRelativePath($Dist,$file.FullName).Replace('\','/') -notin $allowed){
   throw 'Use an empty release directory. Unrelated or older files will not be packaged.'
  }
 }
}
New-Item -ItemType Directory -Force -Path $Dist,"$Dist\USB","$Dist\licenses"|Out-Null
$tool="$Dist\EMU0404-Setup-$version.exe"
& "$framework\csc.exe" /nologo /target:winexe /platform:x64 /optimize+ /utf8output /codepage:65001 /warnaserror+ "/out:$tool" @wpf @resources "$PSScriptRoot\Core.cs" "$PSScriptRoot\Integration.cs" "$PSScriptRoot\Wizard.cs" "$Work\Payload.cs" "$Work\Version.cs"
if($LASTEXITCODE){throw 'Installer compilation failed'}
& $tool --self-test |Out-String
if($LASTEXITCODE){throw 'Setup policy or integrity test failed'}
& $tool --preview "$Work\Setup" |Out-String
if($LASTEXITCODE){throw 'Wizard preview failed'}
'PASS setup integrity, component combinations, version policy, UI previews'

foreach($doc in $docs){Copy-Item -LiteralPath "$PSScriptRoot\$doc" -Destination "$Dist\$doc" -Force}
$native="$Work\x64\Release\mi00_driver.exe"
Copy-Item -LiteralPath $native -Destination "$Dist\USB" -Force
foreach($script in 'Set-MI00.ps1','Start-0404.ps1','WinUSB-Interface.ps1'){Copy-Item -LiteralPath "$n\$script" -Destination "$Dist\USB" -Force}
$def=Get-Content -Raw -LiteralPath "$n\Device.ps1"
$def.Replace('@MI00_HASH@',(Get-FileHash -LiteralPath $native).Hash) | Set-Content "$Dist\USB\Device.ps1" -Encoding utf8
if(Test-Path "$PSScriptRoot\README.md"){Copy-Item "$PSScriptRoot\README.md" "$Dist\README.md" -Force}
$inputs|ConvertTo-Json|Set-Content "$Dist\payload.json"
$hashes=foreach($item in Get-ChildItem -LiteralPath $Dist -Recurse -File | Where-Object Name -ne 'SHA256SUMS'|Sort-Object FullName){
 (Get-FileHash -LiteralPath $item.FullName).Hash+'  '+[IO.Path]::GetRelativePath($Dist,$item.FullName).Replace('\','/')
}
$hashes|Set-Content "$Dist\SHA256SUMS" -Encoding ascii
"Setup created $tool"
