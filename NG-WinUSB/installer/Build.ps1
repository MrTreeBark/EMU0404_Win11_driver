#requires -Version 7.2
# SPDX-License-Identifier: GPL-3.0-or-later
[CmdletBinding()]
param([string]$Go='go.exe',[switch]$PackageOnly,[switch]$NativeOnly)
$ErrorActionPreference='Stop'
$env:CGO_ENABLED='0'
$env:GOPROXY='off'
$env:GOTOOLCHAIN='local'
$n=Split-Path $PSScriptRoot
. "$PSScriptRoot\Version.ps1"
$work="$n\build\release"
$dist="$n\artifacts\release\$version"
$framework="$env:windir\Microsoft.NET\Framework64\v4.0.30319"
$src="$n\windows\emu-uac1"
$wpf=@("/reference:$framework\WPF\PresentationFramework.dll","/reference:$framework\WPF\PresentationCore.dll","/reference:$framework\WPF\WindowsBase.dll",'/reference:System.Xaml.dll')
function Assert-Tool([string]$tool){if($LASTEXITCODE){throw "$tool failed ($LASTEXITCODE)"}}
if(!(Test-Path -LiteralPath $work)){[void][IO.Directory]::CreateDirectory($work)}
$x="$work\x64\Release"
$y="$work\Win32\Release"
if(!$PackageOnly){
 [IO.File]::WriteAllText("$work\Version.cs","[assembly:System.Reflection.AssemblyVersion(""$fileVersion"")] [assembly:System.Reflection.AssemblyFileVersion(""$fileVersion"")]")
 foreach($arch in 'x64','Win32'){
  $b="$work\$arch"
  cmake -S $PSScriptRoot -B $b -A $arch -G 'Visual Studio 17 2022'
  Assert-Tool configure
  cmake --build $b --config Release --parallel 2
  Assert-Tool build
  ctest --test-dir $b -C Release --output-on-failure --timeout 30 | Tee-Object "$work\test-$arch.txt"
  Assert-Tool ctest
 }
 # Cross-bitness handoff on an isolated test namespace and fake USB pipes.
 foreach($pair in @(@($x,$y),@($y,$x))){
  $token=[Guid]::NewGuid().ToString("N")
  $owner=Start-Process -FilePath "$($pair[0])\midi_test.exe" -ArgumentList '--owner',$token -WindowStyle Hidden -PassThru
  & "$($pair[1])\midi_test.exe" --client $token
  if(!$owner.WaitForExit(8000) -or $owner.ExitCode -ne 0 -or $LASTEXITCODE){throw 'Cross-architecture MIDI IPC failed'}
  'PASS MIDI cross-architecture'
 }
 $panel="$x\EMU0404Panel.exe"
 & "$framework\csc.exe" /nologo /target:winexe /platform:x64 /optimize+ /utf8output /codepage:65001 /warnaserror+ "/out:$panel" "/resource:$n\mixer\Window.xaml,Window.xaml" @wpf "$work\Version.cs" "$n\mixer\Panel.cs"
 Assert-Tool panel
 foreach($mode in 'preview','preview-usb','preview-digital'){
  & $panel "--$mode" "$work\$mode.png" | Out-String
  Assert-Tool "panel $mode"
 }
 & $Go version
 Assert-Tool Go
 & $Go -C $src test -count=1 -p 2 ./... | Tee-Object "$work\go-test.txt"
 Assert-Tool 'go test'
 $beforeTest=$env:EMU_MIDI_FIXTURE
 try{
  $env:EMU_MIDI_FIXTURE=$x
  & $Go -C $src test -timeout 30s -count=1 -run '^TestMIDINativeFixture$' -v ./cmd/bridge | Tee-Object "$work\go-midi-native.txt"
  Assert-Tool 'MIDI native boundary'
 }finally{$env:EMU_MIDI_FIXTURE=$beforeTest}
 & $Go -C $src vet ./...
 Assert-Tool 'go vet'
 & $Go -C $src build -p 2 -trimpath -buildvcs=false -ldflags '-H=windowsgui' -o "$x\emu_windows.exe" ./cmd/bridge
 Assert-Tool 'go build'
 & $Go -C $src list -deps ./cmd/bridge | Set-Content "$work\go-deps.txt"
 Assert-Tool 'go list'
 & "$PSScriptRoot\TestDevice.ps1"|Tee-Object "$work\test-device.txt"
}
if(!$NativeOnly){& "$PSScriptRoot\Package.ps1" -Work $work -Dist $dist}
