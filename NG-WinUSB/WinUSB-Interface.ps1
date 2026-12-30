# Windows 11 / 0404 USB. Default is read-only. This is not a driver installer.
# See https://learn.microsoft.com/windows-hardware/drivers/usbcon/winusb-installation
[CmdletBinding(SupportsShouldProcess=$true)]
param(
    [ValidateSet('Check','Add','Undo')][string]$Action='Check',
    [string]$InstanceId,
    [string]$ParentId
)
$ErrorActionPreference='Stop'
$guid='{57493c49-feed-4b6e-8ef4-f4c1bda188eb}'
$target='USB\VID_041E&PID_3F04&MI_00'
$nodes=@(Get-PnpDevice -PresentOnly | Where-Object InstanceId -match '^USB\\VID_041E&PID_3F04&MI_00\\[A-Z0-9&_.-]+$')
if(!$nodes.Count -and $Action -eq 'Check'){
    "No 0404 MI_00 present. Reserved GUID $guid. No changes."
    return
}
if($nodes.Count -ne 1){throw 'Exactly one connected E-MU 0404 MI_00 required.'}
$node=$nodes[0]
if($Action -ne 'Check' -and (!$InstanceId -or $node.InstanceId -ne $InstanceId)){throw 'Specify the current, exact MI_00 instance ID.'}
if($Action -ne 'Check'){
    . "$PSScriptRoot\Device.ps1"
    $observed=Get-0404Info
    if(!$ParentId -or $observed.Id -ne $InstanceId -or $observed.Parent -ne $ParentId -or $observed.State -notin 'Ready','MissingGuid'){throw 'Unexpected composite parent or interface'}
}
$props=@{}
Get-PnpDeviceProperty -InstanceId $node.InstanceId -KeyName 'DEVPKEY_Device_DriverInfPath','DEVPKEY_Device_Service','DEVPKEY_Device_ClassGuid','DEVPKEY_Device_HardwareIds','DEVPKEY_Device_ProblemCode' | ForEach-Object {$props[$_.KeyName]=$_.Data}
if ($node.Status -ne 'OK' -or $null -eq $props.DEVPKEY_Device_ProblemCode -or $props.DEVPKEY_Device_ProblemCode -ne 0 -or
    $props.DEVPKEY_Device_HardwareIds -notcontains $target -or $props.DEVPKEY_Device_Service -ne 'WinUSB' -or
    $props.DEVPKEY_Device_DriverInfPath -ne 'winusb.inf' -or
    [guid]$props.DEVPKEY_Device_ClassGuid -ne [guid]'88BAE032-5A81-49f0-BC3D-A4FF138216D6'){
    throw 'Device is not running the expected inbox WinUSB driver. No changes.'
}
foreach($file in 'INF\winusb.inf','System32\drivers\winusb.sys','System32\winusb.dll'){
    $sig=Get-AuthenticodeSignature -LiteralPath (Join-Path $env:SystemRoot $file)
    if($sig.Status -ne 'Valid' -or $sig.SignerCertificate.Subject -notlike 'CN=Microsoft Windows,*'){throw 'Verify Microsoft signatures.'}
}
$subkey="SYSTEM\CurrentControlSet\Enum\$($node.InstanceId)\Device Parameters"
$operation=if($Action -eq 'Add'){'Create only new DeviceInterfaceGUIDs value'}else{'Remove only project DeviceInterfaceGUIDs value'}
$write=$Action -ne 'Check' -and $PSCmdlet.ShouldProcess("HKLM\$subkey",$operation)
$key=[Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($subkey,$write)
if(!$key){throw 'Device Parameters unavailable. No key or permission changes attempted.'}
try {
    $names=@($key.GetValueNames())
    $v=@($key.GetValue('DeviceInterfaceGUIDs'))
    $ours=$names -contains 'DeviceInterfaceGUIDs' -and $key.GetValueKind('DeviceInterfaceGUIDs') -eq 'MultiString' -and $v.Count -eq 1 -and $v[0] -eq $guid
    "MI_00 $($node.InstanceId)"
    "DeviceInterfaceGUID=$($key.GetValue('DeviceInterfaceGUID')) DeviceInterfaceGUIDs=$v"
    if(!$write){return}
    if($Action -eq 'Add'){
        if($ours){'Already configured.';return}
        if($names -contains 'DeviceInterfaceGUID' -or $names -contains 'DeviceInterfaceGUIDs'){throw 'Existing GUID registration. Preserve and inspect it first.'}
        $key.SetValue('DeviceInterfaceGUIDs',[string[]]@($guid),[Microsoft.Win32.RegistryValueKind]::MultiString)
        if($key.GetValueKind('DeviceInterfaceGUIDs') -ne 'MultiString' -or ($key.GetValue('DeviceInterfaceGUIDs') -join ',') -ne $guid){throw 'Readback failed.'}
    } else {
        if(!$ours){throw 'No single project GUID found. Nothing removed.'}
        $key.DeleteValue('DeviceInterfaceGUIDs',$true)
        if($key.GetValueNames() -contains 'DeviceInterfaceGUIDs'){throw 'Undo verification failed.'}
    }
    'Verified. No restart, USB reconnect or audio access performed.'
} finally {$key.Close()}
