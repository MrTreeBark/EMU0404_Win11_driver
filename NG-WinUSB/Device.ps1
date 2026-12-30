# Windows 11 / E-MU 0404. No registry writes or device opens in discovery.
function Select-0404Target([object[]]$Nodes){
 $units=@($Nodes|Where-Object {$_.InstanceId -match '^USB\\VID_041E&PID_3F04&MI_00\\[^\\]+$'})
 if(!$units.Count){throw 'No 0404 MI_00 present. Check USB enumeration and power.'}
 if($units.Count -ne 1){throw 'More than one 0404 found. Connect only the intended interface.'}
 $units[0]
}
function Get-0404Plan($Info) {
 if(!$Info){return 'Absent'}
 if($Info.Count -gt 1){return 'Ambiguous'}
 $v=@($Info)[0]
 if($v.Id -notmatch '^USB\\VID_041E&PID_3F04&MI_00\\[A-Z0-9&_.-]+$' -or
    $v.Parent -notmatch '^USB\\VID_041E&PID_3F04\\[A-Z0-9&_. -]+$' -or
    $v.ParentService -ne 'usbccgp' -or $v.ParentStatus -ne 'OK' -or
    !$v.HardwareMatch -or $null -eq $v.Problem){return 'Conflict'}
 if($v.Problem -eq 28 -and !$v.Service -and !$v.Inf -and $v.Guid -eq 'None'){return 'Unbound'}
 if($v.Problem -ne 0){return 'DeviceError'}
 if($v.Service -ne 'WinUSB' -or $v.Inf -ne 'winusb.inf' -or $v.Provider -ne 'Microsoft' -or
    $v.Class -ne '88bae032-5a81-49f0-bc3d-a4ff138216d6'){return 'Conflict'}
 if($v.Guid -eq 'None'){return 'MissingGuid'}
 if($v.Guid -ne 'Ours'){return 'Conflict'}
 return 'Ready'
}
function Get-0404Info {
 $nodes=@(Get-PnpDevice -PresentOnly | Where-Object InstanceId -like 'USB\VID_041E&PID_3F04*')
 $child=Select-0404Target $nodes
 $p=@{}
 foreach($v in Get-PnpDeviceProperty -InstanceId $child.InstanceId -KeyName 'DEVPKEY_Device_DriverInfPath','DEVPKEY_Device_Service','DEVPKEY_Device_Parent','DEVPKEY_Device_HardwareIds','DEVPKEY_Device_ProblemCode','DEVPKEY_Device_ClassGuid','DEVPKEY_Device_DriverProvider'){
  $p[$v.KeyName]=$v.Data
 }
 $parent=$p.DEVPKEY_Device_Parent
 $top=@($nodes|Where-Object InstanceId -eq $parent)
 if($top.Count -ne 1){throw 'Missing composite parent'}
 $id=$child.InstanceId
 $path="SYSTEM\CurrentControlSet\Enum\$id\Device Parameters"
 $k=[Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($path)
 $kind='None'
 if($k){
  try{
   $names=$k.GetValueNames()
   if($names -contains 'DeviceInterfaceGUID'){$kind='Conflict'}
   elseif($names -contains 'DeviceInterfaceGUIDs'){
    $kind=if($k.GetValueKind('DeviceInterfaceGUIDs') -eq 'MultiString' -and ($k.GetValue('DeviceInterfaceGUIDs') -join ',') -eq '{57493c49-feed-4b6e-8ef4-f4c1bda188eb}'){'Ours'}else{'Conflict'}
   }
  }finally{$k.Dispose()}
 }
 $info=[pscustomobject]@{
  Id=$id;Parent=$parent;ParentService=$top[0].Service;ParentStatus=$top[0].Status
  HardwareMatch=($p.DEVPKEY_Device_HardwareIds -contains 'USB\VID_041E&PID_3F04&MI_00')
  Problem=$p.DEVPKEY_Device_ProblemCode;Service=$p.DEVPKEY_Device_Service
  Inf=$p.DEVPKEY_Device_DriverInfPath;Provider=$p.DEVPKEY_Device_DriverProvider
  Class=([string]$p.DEVPKEY_Device_ClassGuid).Trim('{}');Guid=$kind
 }
 $info|Add-Member -NotePropertyName State -NotePropertyValue (Get-0404Plan $info)
 return $info
}
function Get-0404Driver {
 $bin="$PSScriptRoot\mi00_driver.exe"
 if((Get-FileHash -LiteralPath $bin).Hash -cne '@MI00_HASH@'){throw 'Unrecognised native helper. Rebuild the package.'}
 return $bin
}
function Assert-0404Ready {
 $bin=Get-0404Driver
 $status=& $bin --status
 if($LASTEXITCODE -or $status -ne 'Ready'){throw 'WinUSB interface is not published'}
 'Ready. Microsoft WinUSB and 0404 interface verified.'
}
