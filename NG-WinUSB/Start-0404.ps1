#requires -Version 7.0
[CmdletBinding()]
param([ValidateSet('Plan','Apply','Read','Undo')][string]$Mode='Plan')
$ErrorActionPreference='Stop'
. "$PSScriptRoot\Device.ps1"
$script="$PSScriptRoot\Set-MI00.ps1"
if($Mode -eq 'Plan'){& $script -Action Plan;return}
$target=Get-0404Info
if($target.State -notin 'Unbound','MissingGuid','Ready'){throw "No change allowed for $($target.State)"}
if($Mode -eq 'Undo'){$action='Undo'}
elseif($target.State -eq 'Ready'){Assert-0404Ready;return}
elseif($Mode -eq 'Read'){throw "Not ready. $($target.State)"}
elseif($target.State -eq 'Unbound'){$action='Bind'}else{$action='Finish'}
& $script -Action $action -InstanceId $target.Id -ParentId $target.Parent -WhatIf
$q='-NoLogo -NoProfile -NonInteractive -File "'+$script+'" -Action '+$action+' -InstanceId "'+$target.Id+'" -ParentId "'+$target.Parent+'"'
$proc=Start-Process -FilePath "$PSHOME\pwsh.exe" -Verb RunAs -ArgumentList $q -WindowStyle Hidden -WorkingDirectory $PSScriptRoot -Wait -PassThru
if($proc.ExitCode){throw 'MI_00 step incomplete. Repeat Plan and check the recorded binding before continuing.'}
if($Mode -ne 'Undo'){Assert-0404Ready}else{'Verified. Original state restored.'}
