#Requires -Version 5.1
# Read-only on 8E9A F.06. Package + GPU is an estimate, not AC input power.
[CmdletBinding()]
param([ValidateRange(1,300)][int]$Samples=12,[switch]$Json,[switch]$SelfTest)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
function Get-PackageW($a,$b){
    if(!$a -or !$b -or $null -eq $a.Energy -or $null -eq $b.Energy){return}
    $elapsed=([decimal]$b.Timestamp_Sys100NS-[decimal]$a.Timestamp_Sys100NS)/1e7
    $delta=[decimal]$b.Energy-[decimal]$a.Energy
    $base=[decimal]$b.Power_Base-[decimal]$a.Power_Base
    if($elapsed -lt 0.65 -or $elapsed -gt 1.8 -or $delta -le 0 -or $base -le 0){return}
    # EMI pWh over elapsed seconds, cross-check against the PERF_AVERAGE_BULK ratio in mW.
    $watts=[double]$delta*3.6e-9/$elapsed
    $counter=[double]$delta/$base/1000
    if($watts -gt 400 -or [math]::Abs($watts-$counter) -gt 0.10*$counter){return}
    [math]::Round($watts,2)
}
function Get-PackageSample {
    try {
        $s=@(Get-CimInstance -ClassName Win32_PerfRawData_PowerMeterCounter_EnergyMeter -Filter "Name='RAPL_Package0_PKG'" -ErrorAction Stop)
        if($s.Count -eq 1){return $s[0]}
    } catch {return}
}
function Convert-Field([string]$text) {
    if ($text -match '^\d+(\.\d+)?$'){[double]::Parse($text,[cultureinfo]::InvariantCulture)}
}
function Convert-Flag([string]$text){
    if($text -eq 'Active'){return $true}
    if($text -eq 'Not Active'){return $false}
}
if($SelfTest){
    $a=@{Energy=100;Timestamp_Sys100NS=1;Power_Base=100}
    $b=@{Energy=12500000100;Timestamp_Sys100NS=10000001;Power_Base=277878}
    if((Get-PackageW $a $b) -ne 45 -or $null -ne (Get-PackageW $b $a)){throw 'Energy conversion failed'}
    $b.Power_Base=200
    if($null -ne (Get-PackageW $a $b) -or $null -ne (Convert-Field 'N/A') -or $null -ne (Convert-Flag 'N/A') -or
      (Convert-Flag 'Not Active') -ne $false -or (Convert-Flag 'Active') -ne $true){throw 'Invalid meter or event handling'}
    'Platform telemetry self-test PASS'
    return
}
# Reuse the machine/driver check and the query-only NVAPI bindings.
$probe=& "$PSScriptRoot\test-8e9a-pcf.ps1" -Samples 1
if(!$probe.Readings[0].SingleValidController){throw 'No unique PCF controller'}
$smi="$env:SystemRoot\System32\nvidia-smi.exe"
$query='power.draw.average,enforced.power.limit,utilization.gpu,temperature.gpu,clocks_event_reasons.sw_power_cap,clocks_event_reasons.hw_power_brake_slowdown,clocks_event_reasons.hw_thermal_slowdown,clocks_event_reasons.sw_thermal_slowdown'
$clock=[Diagnostics.Stopwatch]::StartNew()
$prev=Get-PackageSample
$next=$clock.ElapsedMilliseconds+1000
$rows=@(for($i=0;$i -lt $Samples;$i++){
    $delay=$next-$clock.ElapsedMilliseconds
    if($delay -gt 0){Start-Sleep -Milliseconds $delay}
    $start=$clock.ElapsedMilliseconds
    $next=$start+1000
    $now=Get-PackageSample
    $cpu=Get-PackageW $prev $now
    $prev=$now
    $time=[datetimeoffset]::Now
    $data=@(& $smi "--query-gpu=$query" '--format=csv,noheader,nounits')
    if($LASTEXITCODE -or $data.Count -ne 1){throw 'GPU query failed or multiple GPUs'}
    $fields=$data[0] -split ',\s*'
    if($fields.Count -ne 8){throw 'Unexpected GPU response'}
    $pcf=[NvpwrPcf.Reader]::Read()
    if($pcf.Controllers.Count -ne 1 -or !$pcf.Controllers[0].Valid){throw 'Invalid PCF response'}
    $c=$pcf.Controllers[0]
    $gpu=Convert-Field $fields[0]
    $ms=$clock.ElapsedMilliseconds-$start
    $sum=if($null -ne $cpu -and $null -ne $gpu -and $ms -lt 500){[math]::Round($cpu+$gpu,2)}
    [pscustomobject]@{
        Time=$time.ToString('o');ReadMs=$ms;AC=[NvpwrPcf.Reader]::PowerLine()
        PlatformTargetW=$c.PlatformTargetMw/1000;GpuDefaultW=$c.DefaultGpuMw/1000
        PcfMaxW=$c.MaxGpuMw/1000;EnforcedW=Convert-Field $fields[1]
        CpuPackageW=$cpu;GpuW=$gpu;EstimatedSumW=$sum
        UtilPct=Convert-Field $fields[2];TempC=Convert-Field $fields[3]
        PowerCap=Convert-Flag $fields[4];PowerBrake=Convert-Flag $fields[5]
        HwThermal=Convert-Flag $fields[6];SwThermal=Convert-Flag $fields[7]
    }
})
if($Json){ConvertTo-Json -InputObject $rows -Depth 3}else{$rows}
