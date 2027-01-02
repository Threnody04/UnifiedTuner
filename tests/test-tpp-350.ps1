#Requires -Version 5.1
# Isolated 8E9A F.06 test. Default and -Check are read-only. No GUI or driver install.
[CmdletBinding()]
param([switch]$Check,[switch]$Idle350,[switch]$Rehearse)
$ErrorActionPreference='Stop'
if(($Idle350 -and ($Check -or $Rehearse)) -or ($Check -and $Rehearse)){throw 'Select one mode'}
if(![Environment]::Is64BitProcess){throw 'Use 64-bit PowerShell.'}
$root=Split-Path $PSScriptRoot
. "$root\tools\build-helpers.ps1"
$msbuild=Find-NvpwrMSBuild
$dir=Join-Path $root ('artifacts\tests\tpp350\'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
$null=New-Item -ItemType Directory -Path $dir
foreach($file in 'user_power.cpp','user_power.h','pcf_guard.h','pcf_session.h','pcf_session.cpp'){
    Copy-Item -LiteralPath "$root\app\$file" -Destination $dir
}
Copy-Item -LiteralPath "$PSScriptRoot\tpp-350.cpp" -Destination $dir
$xml=[IO.File]::ReadAllText("$root\cli\NvpwrCtl.vcxproj").Replace('nvpwrctl.cpp"/>','tpp-350.cpp"/><ClCompile Include="user_power.cpp"/>').Replace('NvpwrCtl','TppCheck350')
if($Idle350 -or $Rehearse){$xml=$xml.Replace('/utf-8 ','/utf-8 /DENABLE_TPP_TRIAL ')}
[IO.File]::WriteAllText("$dir\TppCheck350.vcxproj",$xml)
$dir
Invoke-NvpwrProject "$dir\TppCheck350.vcxproj" Release "$dir\build.log"
$exe="$dir\x64\Release\TppCheck350.exe"
& $exe --self-test
if($LASTEXITCODE){throw 'Packet or policy test failed'}
'Isolated packet, idle gate and mismatch checks PASS'
if($Rehearse -or $Idle350){
    & $exe --rehearse
    if($LASTEXITCODE){throw "Read-only monitor rehearsal failed: $LASTEXITCODE"}
    'Monitor started and timeout reached without binding a setter. PASS'
}
if(!$Check -and !$Idle350){return}
function Read-PlatformState([string]$name){
    $samples=@(& "$root\tools\measure-8e9a-links.ps1" -Samples 3)
    $csv=@{}
    if($PSVersionTable.PSVersion.Major -lt 6){$csv.NoTypeInformation=$true}
    $samples|Export-Csv -LiteralPath "$dir\$name.csv" -Encoding utf8 -NoClobber @csv
    $samples|Select-Object TPPmW,PCFmW,F7mW,BeforeW,AfterW,MaxW,Util,AvgW|Format-Table
    if(!$Idle350){return}
    if($samples.Count -ne 3){throw 'Incomplete observations'}
    foreach($s in $samples){
        if($s.TPPmW -ne 315000 -or $s.DefaultmW -ne 150000 -or $s.MinmW -ne 145000 -or
           $s.PCFmW -ne 175000 -or $s.F7mW -ne 175000 -or !$s.Boost -or
           [decimal]$s.BeforeW -ne 175 -or [decimal]$s.AfterW -ne 175 -or [decimal]$s.MaxW -ne 175){
            throw "Unexpected $name policy. Stop and inspect readings."
        }
        if($name -eq 'before' -and ($null -eq $s.Util -or $s.Util -gt 15 -or $s.AvgW -le 0 -or $s.AvgW -ge 65)){
            throw 'Active load. No request made.'
        }
    }
}
if($Idle350){
    $baseline=& "$root\tools\check-8e9a-250.ps1"
    if(!$baseline.Baseline175 -or $baseline.LoadedMaxW -ne 175 -or
       $baseline.ImageSha256 -ne '4C689B6C1AC8B5A669B7EFD087C893E12DDEF30FBED07465E7D6DD86D581E9D4'){
        throw 'Expected factory 175 W image and limits. No request made.'
    }
}
Read-PlatformState 'before'
Push-Location -LiteralPath $dir
try{
    & $exe --check
    $rc=$LASTEXITCODE
    if(Test-Path -LiteralPath check.csv){Get-Content -LiteralPath check.csv}
    "Read-only gate result=$rc (0 ready, 7 blocked)"
    if(!$Idle350){if($rc -notin 0,7){throw 'Read-only probe failed'};return}
    if($rc){throw 'Baseline or idle checks failed. No request made.'}
    if(Get-Process -Name 'UnifiedTuner','Nvpwr*','PcfTrial*','Prophecy*','3DMarkTimeSpy*','FurMark*','MSIAfterburner' -ErrorAction SilentlyContinue){
        throw 'Tuner or workload still running. No request made.'
    }
    $battery=@(Get-CimInstance -Namespace root\wmi -ClassName BatteryStatus)
    if($battery.Count -ne 1 -or !$battery[0].PowerOnline -or $battery[0].Discharging){throw 'Check AC and battery'}
    try{
        $proc=Start-Process -FilePath $exe -ArgumentList '--idle-350' -WorkingDirectory $dir -Verb RunAs -WindowStyle Hidden -Wait -PassThru
        if(Test-Path -LiteralPath trial.csv){Get-Content -LiteralPath trial.csv}
        if(Test-Path -LiteralPath result.txt){Get-Content -LiteralPath result.txt}
        "Test exit=$($proc.ExitCode)"
    }finally{Read-PlatformState 'after'}
    if($proc.ExitCode -ne 0){throw 'Trial incomplete. Do not auto-retry.'}
    'Transient PCF target readback and recovery verified. No load capacity claim.'
}finally{Pop-Location}
