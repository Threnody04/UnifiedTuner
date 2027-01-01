# Windows PowerShell 5.1 / PowerShell 7. NVIDIA queries only, no workload or setters.
[CmdletBinding()]
param(
    [ValidateRange(1,3600)][int]$Samples = 60,
    [ValidateRange(0,31)][int]$Gpu = 0
)
$ErrorActionPreference = 'Stop'
$smi = Join-Path $env:SystemRoot 'System32\nvidia-smi.exe'
if (-not (Test-Path -LiteralPath $smi -PathType Leaf)) { throw "Missing $smi" }
$dir = if ((Split-Path $PSScriptRoot -Leaf) -eq 'tools' -and (Test-Path -LiteralPath "$PSScriptRoot\..\app\pcf_session.h")) {
    Join-Path $PSScriptRoot '..\artifacts\telemetry'
} else {
    Join-Path $PSScriptRoot 'telemetry'
}
$null = New-Item -ItemType Directory -Path $dir -Force
$path = Join-Path $dir ("gpu{0}-{1}-{2}.csv" -f $Gpu, (Get-Date -Format 'yyyyMMdd-HHmmss-fff'), $PID)
$reasons = @('sw_power_cap','hw_power_brake_slowdown','sw_thermal_slowdown','hw_thermal_slowdown')
$fields = @(
    'timestamp','driver_version','name','pci.bus_id','vbios_version',
    'power.draw.average','power.draw.instant','power.limit','enforced.power.limit','power.max_limit',
    'utilization.gpu','temperature.gpu','clocks.current.graphics',
    'clocks_event_reasons.board_limit','clocks_event_reasons.reliability'
)
$fields += @($reasons | ForEach-Object { "clocks_event_reasons.$_" })
$fields += @($reasons | ForEach-Object { "clocks_event_reasons_counters.$_" })
$query = '--query-gpu=' + ($fields -join ',')
$csv = @{ LiteralPath = $path; Encoding = 'UTF8' }
if ($PSVersionTable.PSVersion.Major -lt 6) { $csv.NoTypeInformation = $true }
$timer = [Diagnostics.Stopwatch]::StartNew()
Write-Host "GPU $Gpu | $Samples samples | $path"
for ($i = 0; $i -lt $Samples; $i++) {
    $start = $timer.ElapsedMilliseconds
    $row = @(& $smi "-i=$Gpu" $query '--format=csv,noheader,nounits')
    if ($LASTEXITCODE -ne 0 -or $row.Count -ne 1) { throw "NVIDIA query failed at sample $i. $row" }
    $values = $row[0] -split ',\s*'
    if ($values.Count -ne $fields.Count) { throw "Unexpected NVIDIA CSV at sample $i. $row" }
    $sample = [ordered]@{}
    for ($k = 0; $k -lt $fields.Count; $k++) { $sample[$fields[$k]] = $values[$k] }
    [pscustomobject]$sample | Export-Csv @csv -NoClobber:($i -eq 0) -Append:($i -gt 0)
    $delay = 1000 - ($timer.ElapsedMilliseconds - $start)
    if ($delay -gt 0 -and $i + 1 -lt $Samples) { Start-Sleep -Milliseconds $delay }
}
Get-Item -LiteralPath $path
