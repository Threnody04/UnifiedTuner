#Requires -Version 5.1
param([switch]$Replay)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
. "$root\tools\build-helpers.ps1"
$msbuild=Find-NvpwrMSBuild
$dir=Join-Path $root 'artifacts\tests\pcf-guard'
$null=New-Item -ItemType Directory -Force -Path $dir
Copy-Item -LiteralPath "$root\app\pcf_guard.h","$PSScriptRoot\pcf-guard.cpp" -Destination $dir -Force
$project="$dir\PcfGuardTest.vcxproj"
$template=[IO.File]::ReadAllText("$root\cli\NvpwrCtl.vcxproj")
[IO.File]::WriteAllText($project,$template.Replace('nvpwrctl.cpp','pcf-guard.cpp').Replace('NvpwrCtl','PcfGuardTest'))
Invoke-NvpwrProject $project Release "$dir\build.log"
& "$dir\x64\Release\PcfGuardTest.exe" | Tee-Object -FilePath "$dir\guard.log"
if ($LASTEXITCODE) {throw 'PCF guard test failed'}
if(!$Replay){return}
# Compare the same System record IDs before and after suppression. Ignore only
# the time cutoff for replay. Classify independently using rendered device names.
$src=[IO.File]::ReadAllText("$dir\pcf_guard.h")
$query=[regex]::Match($src,'(?s)<QueryList>.*?</QueryList>').Value
if(!$query.Contains(' and TimeCreated[timediff(@SystemTime)&lt;=60000]')){throw 'Unexpected time clause'}
$events=@(Get-WinEvent -FilterHashtable @{LogName='System';ProviderName='Microsoft-Windows-WHEA-Logger';Id=17} -MaxEvents 300)
$lo=$events[-1].RecordId
$hi=$events[0].RecordId
$query=$query.Replace(' and TimeCreated[timediff(@SystemTime)&lt;=60000]'," and EventRecordID&gt;=$lo and EventRecordID&lt;=$hi")
$all=[regex]::Replace($query,'(?s)<Suppress .*?</Suppress>','')
$raw=@(Get-WinEvent -FilterXml $all)
$remaining=@(Get-WinEvent -FilterXml $query)
$kept=@{}
foreach($row in $remaining){$kept[$row.RecordId]=$true}
$dropped=0;$nvidia=0
foreach($row in $raw){
    $data=@{}
    foreach($v in ([xml]$row.ToXml()).Event.EventData.Data){if($v.Name){$data[$v.Name]=$v.InnerText}}
    $nvme=$row.ProviderName -eq 'Microsoft-Windows-WHEA-Logger' -and $row.Id -eq 17 -and $row.Level -eq 3 -and
        $row.Version -eq 1 -and $data.PrimaryDeviceName -eq 'PCI\VEN_15B7&DEV_5050&SUBSYS_505015B7&REV_00' -and
        !$data.SecondaryDeviceName -and $data.Bus -eq '0x1' -and $data.Device -eq '0x0' -and $data.Function -eq '0x0'
    if($kept.ContainsKey($row.RecordId) -eq $nvme){throw "Unexpected classification at $($row.RecordId)"}
    if($nvme){$dropped++}
    if($data.PrimaryDeviceName -like 'PCI\VEN_10DE*'){$nvidia++}
}
if(!$dropped -or !$nvidia -or $remaining.Count+$dropped -ne $raw.Count){throw 'Insufficient replay coverage'}
"Replay $lo-$hi total=$($raw.Count) excludedNVMe=$dropped retainedNVIDIA=$nvidia retainedTotal=$($remaining.Count) PASS" | Tee-Object -FilePath "$dir\replay.log"