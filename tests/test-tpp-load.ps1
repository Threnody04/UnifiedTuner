#Requires -Version 5.1
[CmdletBinding()]
param([switch]$Baseline,[switch]$Trial)
$ErrorActionPreference='Stop'
if($Baseline -and $Trial){throw 'Choose one stage'}
$root=Split-Path $PSScriptRoot
. "$root\tools\build-helpers.ps1"
$msbuild=Find-NvpwrMSBuild
$dir=Join-Path $root ('artifacts\tests\tpp-load\'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
$null=New-Item -ItemType Directory -Path $dir
foreach($file in 'user_power.cpp','user_power.h','pcf_guard.h','pcf_session.h','pcf_session.cpp'){
    Copy-Item -LiteralPath "$root\app\$file" -Destination $dir
}
Copy-Item -LiteralPath "$PSScriptRoot\tpp-350.cpp","$PSScriptRoot\tpp-load.cpp" -Destination $dir
$xml=[IO.File]::ReadAllText("$root\cli\NvpwrCtl.vcxproj").Replace('nvpwrctl.cpp"/>','tpp-load.cpp"/><ClCompile Include="user_power.cpp"/>').Replace('NvpwrCtl','TppLoad').Replace('/utf-8 ','/utf-8 /DENABLE_TPP_TRIAL ')
[IO.File]::WriteAllText("$dir\TppLoad.vcxproj",$xml)
$dir
Invoke-NvpwrProject "$dir\TppLoad.vcxproj" Release "$dir\build.log"
$exe="$dir\x64\Release\TppLoad.exe"
& $exe --self-test
if($LASTEXITCODE){throw 'Policy checks failed'}
if(!$Baseline -and !$Trial){return}
$gate=& "$root\tools\check-8e9a-250.ps1"
if(!$gate.Baseline175 -or $gate.LoadedMaxW -ne 175 -or
    $gate.ImageSha256 -ne '4C689B6C1AC8B5A669B7EFD087C893E12DDEF30FBED07465E7D6DD86D581E9D4'){
    throw 'Stock baseline required'
}
$conflicts=@(Get-Process -Name 'UnifiedTuner','Nvpwr*','PcfTrial*','Prophecy*','3DMarkTimeSpy*','FurMark*','MSIAfterburner','blender' -ErrorAction SilentlyContinue)
if($conflicts.Count){throw "Other tuner or workload: $($conflicts.ProcessName -join ', ')"}
$b=@(Get-CimInstance -Namespace root\wmi -ClassName BatteryStatus)
if($b.Count -ne 1 -or !$b[0].PowerOnline -or $b[0].Discharging){throw 'Check battery'}
$goal=if($Trial){350}else{315}
Push-Location -LiteralPath $dir
try{
    & $exe --check
    if($LASTEXITCODE){throw "Read-only preflight blocked ($LASTEXITCODE)"}
    if($Trial){
        & $exe --rehearse
        if($LASTEXITCODE){throw 'Backup rehearsal failed'}
        $p=Start-Process -FilePath $exe -WorkingDirectory $dir -ArgumentList '--load-350' -Verb RunAs -WindowStyle Hidden -Wait -PassThru
        $rc=$p.ExitCode
    }else{
        & $exe --load-315
        $rc=$LASTEXITCODE
    }
    if(Test-Path "load$goal.txt"){Get-Content "load$goal.txt"}
    if(Test-Path "load$goal.csv"){Get-Content "load$goal.csv" -Tail 8}
    if($rc){throw "Load comparison incomplete ($rc). Inspect readings."}
}finally{
    Pop-Location
    $after=@(& "$root\tools\measure-8e9a-links.ps1" -Samples 3)
    $csv=@{};if($PSVersionTable.PSVersion.Major -lt 6){$csv.NoTypeInformation=$true}
    $after|Export-Csv "$dir\after.csv" -Encoding utf8 @csv
    $after|Select-Object TPPmW,PCFmW,F7mW,AfterW,MaxW,Util,AvgW|Format-Table
    if($after.Count -ne 3 -or @($after|Where-Object {$_.TPPmW -ne 315000 -or $_.PCFmW -ne 175000 -or $_.F7mW -ne 175000 -or [decimal]$_.AfterW -ne 175}).Count){throw 'Baseline unconfirmed'}
}