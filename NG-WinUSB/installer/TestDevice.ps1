# Account for absence, multiple devices, a renamed port, driver conflicts and foreign GUIDs.
$ErrorActionPreference='Stop'
. "$PSScriptRoot\..\Device.ps1"
$base=@{
 Id='USB\VID_041E&PID_3F04&MI_00\9&NEWPORT&0&0000'
 Parent='USB\VID_041E&PID_3F04\EXAMPLE'
 ParentService='usbccgp';ParentStatus='OK';HardwareMatch=$true
 Problem=0;Service='WinUSB';Inf='winusb.inf';Provider='Microsoft'
 Class='88BAE032-5A81-49F0-BC3D-A4FF138216D6';Guid='Ours'
}
function Assert-Discovery($result,$inputDevice){
 $actual=Get-0404Plan $inputDevice
 if($actual -ne $result){throw "Expected $result received $actual"}
 "PASS $result"
}
Assert-Discovery Absent $null
Assert-Discovery Ambiguous @([pscustomobject]$base,[pscustomobject]$base)
Assert-Discovery Ready ([pscustomobject]$base)
foreach($data in @(@{Guid='Conflict'},@{HardwareMatch=$false},@{ParentStatus='Error'},@{ParentService='Other'},@{Inf='oem42.inf'},@{Provider='Other'},@{Id=$base.Id.Replace('MI_00','MI_01')},@{Parent=$base.Parent.Replace('3F04','3F02')},@{Problem=$null})){
 $v=$base.Clone();foreach($k in $data.Keys){$v[$k]=$data[$k]}
 Assert-Discovery Conflict ([pscustomobject]$v)
}
$v=$base.Clone();$v.Problem=43;Assert-Discovery DeviceError ([pscustomobject]$v)
$v=$base.Clone();$v.Guid='None';Assert-Discovery MissingGuid ([pscustomobject]$v)
$v.Problem=28;$v.Service=$null;$v.Inf=$null;Assert-Discovery Unbound ([pscustomobject]$v)
$node=[pscustomobject]@{InstanceId=$base.Id}
try{Select-0404Target @($node,$node);throw 'duplicate accepted'}catch{if($_.Exception.Message -notlike 'More than one*'){throw}}
'PASS duplicate refused'
