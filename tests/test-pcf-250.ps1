#Requires -Version 5.1
# Current-boot test build in artifacts only. No registry changes or benchmark.
[CmdletBinding()]param([switch]$Idle250)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
. "$root\tools\build-helpers.ps1"
$msbuild=Find-NvpwrMSBuild
$tag=Get-Date -Format 'yyyyMMdd-HHmmss-fff'
$dir=Join-Path $root "artifacts\tests\pcf250\$tag"
$null=New-Item -ItemType Directory -Path $dir
foreach($n in 'user_power.cpp','user_power.h','pcf_guard.h'){Copy-Item -LiteralPath "$root\app\$n" -Destination $dir}
Copy-Item -LiteralPath "$PSScriptRoot\pcf-250.cpp" -Destination $dir
# Restrict the isolated test worker to 250 W with the exact driver MAX and idle checks.
$h=[IO.File]::ReadAllText("$root\app\pcf_session.h")
$src=[IO.File]::ReadAllText("$root\app\pcf_session.cpp")
if(!$src.Contains('Guard::Monitor monitor{};')){throw 'Unexpected guard version'}
$src=$src.Replace('Guard::Monitor monitor{};', 'Guard::Monitor monitor{true};')
$src=$src.Replace('const unsigned platform=c->platform;', 'const unsigned platform=c->platform;if(platform)return Rejected;')
if(!$h.Contains('mw<=r.maxMw;') -or !$src.Contains('if(r.reasons&0x60)return Thermal;')){throw 'Unexpected worker version'}
$h=$h.Replace('mw<=r.maxMw;', 'mw<=r.maxMw && mw==250000 && r.maxMw==250000 && r.minMw==5000 && r.temperature<=65 && r.utilization<=15 && r.draw<65000;')
$src=$src.Replace('if(r.reasons&0x60)return Thermal;', 'if(r.temperature>65 || r.utilization>15 || r.draw>=65000)return SampleFault; if(r.reasons&0x60)return Thermal;')
[IO.File]::WriteAllText("$dir\pcf_session.h",$h)
[IO.File]::WriteAllText("$dir\pcf_session.cpp",$src)
$xml=[IO.File]::ReadAllText("$root\cli\NvpwrCtl.vcxproj").Replace('nvpwrctl.cpp"/>','pcf-250.cpp"/><ClCompile Include="user_power.cpp"/>').Replace('NvpwrCtl','PcfTrial250')
[IO.File]::WriteAllText("$dir\PcfTrial250.vcxproj",$xml)
Invoke-NvpwrProject "$dir\PcfTrial250.vcxproj" Release "$dir\build.log"
$exe="$dir\x64\Release\PcfTrial250.exe"
$dir
if(!$Idle250){return}
$g=Get-Content "$root\artifacts\telemetry\guard250-boot-20270101-145339.json" -Raw|ConvertFrom-Json
$boot=(Get-CimInstance Win32_OperatingSystem -Property LastBootUpTime).LastBootUpTime
if($g.Guard -ne 'Registered' -or !$g.RanThisBoot -or $g.Configuration -ne 'Absent' -or
   $g.ThisBootTaskResult -ne 0 -or $g.BootTime.ToUniversalTime() -ne $boot.ToUniversalTime() -or
   $boot.ToString('yyyyMMddHHmmss') -ne '20270101145113'){throw 'Guard/boot mismatch'}
$guard="$root\tools\recover-8e9a-250.ps1"
$read="$root\tools\check-8e9a-250.ps1"
if((Get-FileHash $guard).Hash -ne '6A35E9098D49E5555E516EE733AD1AB7E9A1ADA0AF502F480DD1EEFFED758997' -or
   (Get-FileHash $read).Hash -ne '047573DBF1D30E338FDAC993A40CA069F46E5533601C02F89554F5100D2CA453'){throw 'Preflight scripts changed'}
if((& $guard -Action Check).Configuration -ne 'Absent'){throw 'Persistent override present'}
function Confirm-PcfBaseline([string]$stage){
    $o=& $read
    $o|ConvertTo-Json -Depth 8|Set-Content "$dir\$stage.json" -Encoding utf8
    if(!$o.MaxAllowsTarget -or !$o.Baseline175 -or $o.ImageSha256 -ne 'CDD2C955570A9A81FB18FE66CD264D43BAFBA511BD62875120F1AB80EEE0D5B1'){
        throw "Unexpected image or baseline $stage"
    }
    $o.Rows|Select-Object MaxW,PCFmW,F7mW,AfterW,Util,AvgW|Format-Table
    foreach($row in $o.Rows){if($null -eq $row.Util -or $row.Util -gt 15 -or $row.AvgW -le 0 -or $row.AvgW -ge 65){throw 'Not idle'}}
}
Confirm-PcfBaseline 'before'
if(Get-Process -Name '3DMarkTimeSpy','FurMark*','nvpwr*','TestPowerGui','Prophecy*','PcfTrial250' -ErrorAction SilentlyContinue){throw 'Workload or tuner already active'}
$from=(Get-Date).AddSeconds(-60)
try{
    $p=Start-Process -FilePath $exe -ArgumentList '--idle-250' -WorkingDirectory $dir -WindowStyle Hidden -Verb RunAs -Wait -PassThru
    "Trial exit $($p.ExitCode)"
    if(Test-Path "$dir\trial.csv"){Get-Content "$dir\trial.csv" -Tail 17}
}finally{
    Confirm-PcfBaseline 'after'
}
if($p.ExitCode -ne 0){throw 'Trial incomplete or rejected. Do not auto-retry.'}
$rows=@(Import-Csv "$dir\trial.csv")
$ok=@($rows|Where-Object { $_.state -eq '2' -and $_.enforcedMw -eq '250000' -and $_.rc -eq '0' -and $_.reason -eq '0' })
if($ok.Count -lt 10 -or $rows[-1].state -ne '4' -or $rows[-1].reason -ne '1' -or $rows[-1].enforcedMw -ne '175000'){throw 'Incomplete evidence'}
$bad=@(Get-WinEvent -LogName System -MaxEvents 600 -ErrorAction Stop|Where-Object {$_.TimeCreated -ge $from -and $_.Level -in 1,2,3 -and $_.ProviderName -match 'nvlddmkm|^Display$|WHEA-Logger|DxgKrnl|^disk$|stornvme|storport|ntfs'})
if($bad.Count){throw 'Hardware events recorded. Do not approve.'}
'250 W light-load request and return to 175 W confirmed.'
