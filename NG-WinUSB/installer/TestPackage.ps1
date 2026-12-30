# SPDX-License-Identifier: GPL-3.0-or-later
# Read-only Windows Installer audit. Never open an installation session.
function Assert-Package([bool]$ok,[string]$why){if(!$ok){throw "MSI audit failed: $why"}}
if(-not ('PackageAudit0404' -as [type])){
 Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class PackageAudit0404 {
 [DllImport("msi.dll", CharSet=CharSet.Unicode)] public static extern uint MsiVerifyPackage(string path);
 [DllImport("msi.dll", CharSet=CharSet.Unicode)] public static extern uint MsiOpenDatabase(string name, IntPtr mode, out uint data);
 [DllImport("msi.dll", CharSet=CharSet.Unicode)] public static extern uint MsiDatabaseOpenView(uint data,string sql,out uint view);
 [DllImport("msi.dll")] public static extern uint MsiViewExecute(uint view,uint args);
 [DllImport("msi.dll")] public static extern uint MsiViewFetch(uint view,out uint record);
 [DllImport("msi.dll")] public static extern uint MsiRecordReadStream(uint record,uint field,byte[] buffer,ref uint size);
 [DllImport("msi.dll")] public static extern uint MsiCloseHandle(uint handle);
}
"@
}
Assert-Package ([PackageAudit0404]::MsiVerifyPackage($msi) -eq 0) 'Windows Installer rejected the database'
$stage="$Work\audit"
[void][IO.Directory]::CreateDirectory($stage)
[uint32]$database=0
[uint32]$query=0
[uint32]$record=0
try{
 Assert-Package ([PackageAudit0404]::MsiOpenDatabase($msi,[IntPtr]::Zero,[ref]$database) -eq 0) 'Open read only'
 Assert-Package ([PackageAudit0404]::MsiDatabaseOpenView($database,"SELECT Data FROM _Streams WHERE Name='payload.cab'",[ref]$query) -eq 0) 'Cabinet query'
 Assert-Package ([PackageAudit0404]::MsiViewExecute($query,0) -eq 0) 'Stream query'
 Assert-Package ([PackageAudit0404]::MsiViewFetch($query,[ref]$record) -eq 0) 'Cabinet not found'
 $stream=[IO.File]::Create("$stage\embedded.cab")
 try{
  [byte[]]$buffer=[byte[]]::new(65536)
  do{
   [uint32]$bytes=$buffer.Length
   Assert-Package ([PackageAudit0404]::MsiRecordReadStream($record,1,$buffer,[ref]$bytes) -eq 0) 'Cannot read embedded stream'
   $stream.Write($buffer,0,$bytes)
  }while($bytes -gt 0)
 }finally{$stream.Dispose()}
}finally{
 foreach($handle in $record,$query,$database){if($handle){[void][PackageAudit0404]::MsiCloseHandle($handle)}}
}
Assert-Package ((Get-FileHash "$stage\embedded.cab").Hash -eq (Get-FileHash "$tables\payload.cab").Hash) 'Cabinet digest'
& "$env:windir\System32\expand.exe" "$stage\embedded.cab" '-F:*' $stage |Out-Null
if($LASTEXITCODE){throw 'Cabinet extraction failed'}
foreach($asset in $assets){
 $file="F_$($asset.arch)_$($asset.id)"
 Assert-Package ((Get-FileHash "$stage\$file").Hash -eq (Get-FileHash $asset.path).Hash) "Digest of $file"
}
$engine=New-Object -ComObject WindowsInstaller.Installer
$db=Invoke-MsiObject $engine OpenDatabase @($msi,0)
try{
 $sum=Invoke-MsiObject $db SummaryInformation @(0) GetProperty
 Assert-Package ((Invoke-MsiObject $sum Property @(7) GetProperty) -eq 'x64;1033') 'Architecture'
 $view=Invoke-MsiObject $db OpenView @('SELECT Directory, Directory_Parent, DefaultDir FROM Directory')
 Invoke-MsiObject $view Execute @()
 Invoke-MsiObject $view Close @()
 [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($view)
 # Validate the AppSearch query independently of the schema generator.
 $view=Invoke-MsiObject $db OpenView @('SELECT FileName, MinVersion, MaxVersion, MinSize, MaxSize, MinDate, MaxDate, Languages FROM Signature')
 Invoke-MsiObject $view Execute @()
 Assert-Package ($null -eq (Invoke-MsiObject $view Fetch @())) 'Raw registry searches require an empty Signature table'
 Invoke-MsiObject $view Close @()
 [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($view)
 foreach($name in $schema.Keys){
  $view=Invoke-MsiObject $db OpenView @("SELECT * FROM $name")
  Invoke-MsiObject $view Execute @()
  $rows=[Collections.Generic.List[string]]::new()
  while($rec=Invoke-MsiObject $view Fetch @()){
   $cells=for($k=1;$k -le $schema[$name].Count;$k++){[string](Invoke-MsiObject $rec StringData @($k) GetProperty)}
   $rows.Add(($cells -join "`t"))
   [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($rec)
  }
  Invoke-MsiObject $view Close @()
  [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($view)
  $expected=@($records[$name]|Select-Object -Skip 3)
  Assert-Package (!(Compare-Object @($expected) @($rows) -CaseSensitive)) "Table $name"
 }
}finally{
 foreach($obj in $sum,$db,$engine){if($obj){[void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($obj)}}
}
"PASS Windows Installer package, $($schema.Count) tables, embedded cabinet, $($assets.Count) binaries"
