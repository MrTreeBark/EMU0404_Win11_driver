#requires -Version 7.0
# Bind only the selected composite function. Never use a hardware-wide update.
[CmdletBinding(SupportsShouldProcess=$true)]
param([ValidateSet('Plan','Bind','Finish','Undo')][string]$Action='Plan',
      [string]$InstanceId,[string]$ParentId)
$ErrorActionPreference='Stop'
if(![Environment]::Is64BitProcess){throw 'Use x64 PowerShell'}
. "$PSScriptRoot\Device.ps1"
$info=Get-0404Info
if($Action -eq 'Plan'){
 "0404 USB / MI_00 / $($info.State) / code $($info.Problem)"
 if($info.State -eq 'Ready'){Assert-0404Ready}
 if($info.State -notin 'Ready','MissingGuid','Unbound'){throw 'Check device. No automatic changes.'}
 return
}
function Confirm-0404Selection {
 $v=Get-0404Info
 if($v.Id -ne $InstanceId -or $v.Parent -ne $ParentId -or $v.State -notin 'Unbound','Ready','MissingGuid'){
  throw 'Device or driver changed. Rescan before proceeding.'
 }
 return $v
}
function Invoke-0404Driver([string]$operation){
 $d=Get-0404Driver
 $null=Confirm-0404Selection
 & $d $operation $InstanceId $ParentId
 if($LASTEXITCODE -eq 3010){throw 'Windows requires a restart. Keep the receipt and run the plan again after restart.'}
 if($LASTEXITCODE){throw "MI_00 step failed $LASTEXITCODE"}
}
$v=Confirm-0404Selection
$receipt="SOFTWARE\EMU0404NG\Bindings\$($ParentId.Split('\')[-1])"
$db=[Microsoft.Win32.Registry]::LocalMachine
function Read-0404Receipt {
 $k=$db.OpenSubKey($receipt)
 if(!$k){return}
 try{
  $old=$k.GetValue('receipt')|ConvertFrom-Json
  if($k.ValueCount -ne 1 -or $k.SubKeyCount -or $old.Parent -ne $ParentId -or $old.Id -ne $InstanceId -or $old.Before -notin 'Unbound','MissingGuid'){throw 'Unknown or conflicting receipt'}
  return $old
 }finally{$k.Dispose()}
}
$prior=Read-0404Receipt
if($Action -eq 'Undo' -and !$prior){throw 'No binding change recorded. Existing binding preserved.'}
if(($Action -eq 'Bind' -and $v.State -ne 'Unbound') -or ($Action -eq 'Finish' -and $v.State -ne 'MissingGuid')){throw 'Wrong initial state'}
if(!$PSCmdlet.ShouldProcess('0404 USB / MI_00',$Action)){return}
if(!([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){throw 'UAC required'}
if(Get-Process 'emu0404_hub','EMU0404Panel','emu0404_calibrate' -ErrorAction SilentlyContinue){throw 'Stop E-MU streams first'}
if($Action -eq 'Undo'){
 if($v.State -eq 'Ready'){
  & "$PSScriptRoot\WinUSB-Interface.ps1" Undo -InstanceId $InstanceId -ParentId $ParentId
  $v=Confirm-0404Selection
 }
 if($prior.Before -eq 'Unbound' -and $v.State -eq 'MissingGuid'){
  Invoke-0404Driver '--unbind'
 }elseif($prior.Before -eq 'MissingGuid' -and $v.State -eq 'MissingGuid'){
  & "$env:SystemRoot\System32\pnputil.exe" /restart-device $InstanceId
  if($LASTEXITCODE){throw 'Verify MI_00 restart before continuing'}
 }
 if((Confirm-0404Selection).State -ne $prior.Before){throw 'Restoration pending. Keep the receipt.'}
 $null=Read-0404Receipt
 $db.DeleteSubKey($receipt,$true)
 'Verified. Original MI_00 state restored.'
 return
}
if($Action -eq 'Bind'){
 if($prior -and $prior.Before -ne 'Unbound'){throw 'Conflicting original state'}
 Invoke-0404Driver '--plan'
}
if(!$prior){
 $k=$db.CreateSubKey($receipt)
 try{
  if($k.ValueCount -or $k.SubKeyCount){throw 'Existing record'}
  $record=@{Parent=$ParentId;Id=$InstanceId;Before=$v.State}|ConvertTo-Json -Compress
  $k.SetValue('receipt',$record,'String');$k.Flush()
 }finally{$k.Dispose()}
 if(!(Read-0404Receipt)){throw 'Missing receipt'}
}
if($Action -eq 'Bind'){Invoke-0404Driver '--bind'}
if((Confirm-0404Selection).State -ne 'MissingGuid'){throw 'Unexpected interface state'}
& "$PSScriptRoot\WinUSB-Interface.ps1" Add -InstanceId $InstanceId -ParentId $ParentId
if((Confirm-0404Selection).State -ne 'Ready'){throw 'Registration failed'}
& "$env:SystemRoot\System32\pnputil.exe" /restart-device $InstanceId
if($LASTEXITCODE){throw 'Check MI_00 restart'}
if((Confirm-0404Selection).State -ne 'Ready'){throw 'Check service after restart'}
Assert-0404Ready
