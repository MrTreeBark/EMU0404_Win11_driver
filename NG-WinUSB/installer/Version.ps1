# SPDX-License-Identifier: GPL-3.0-or-later
$version=(Get-Content -Raw -LiteralPath "$PSScriptRoot\..\..\VERSION").Trim()
if($version -cnotmatch '^(0|[1-9]\d{0,2})\.(0|[1-9]\d{0,2})\.(0|[1-9]\d{0,2})(?:-beta\.([1-9]\d?))?$'){throw "Invalid release version $version"}
$major,$minor,$patch=([int]$Matches[1]),([int]$Matches[2]),([int]$Matches[3])
$serial=if($Matches[4]){[int]$Matches[4]}else{99}
if($major -gt 255 -or $minor -gt 255 -or $patch -gt 654 -or ($Matches[4] -and $serial -gt 98)){throw 'Version not representable in MSI'}
$msiVersion="$major.$minor.$($patch*100+$serial)"
$fileVersion="$major.$minor.$patch.$serial"
