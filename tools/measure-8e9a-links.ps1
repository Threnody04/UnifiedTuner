#Requires -Version 5.1
# Interleaved, not atomic. No load, tuning or driver changes.
[CmdletBinding()]param([ValidateRange(1,180)][int]$Samples=60,[string]$Csv,[switch]$IncludeGpm)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
if($Csv -and (Test-Path -LiteralPath $Csv)){throw 'Refusing to overwrite CSV'}
$rows=@(foreach($i in 1..$Samples){
    $start=(Get-Date).ToString('o')
    $r=& (Join-Path $PSScriptRoot 'test-8e9a-requests.ps1')
    if($IncludeGpm){
        # Place the GPM interval between independent limit queries.
        $g=& (Join-Path $PSScriptRoot 'test-gpu-gpm.ps1') -IntervalMs 600
        $d=$g.Data
        if(!$d.Supported -or $d.Sample1Code -ne 0 -or $d.Sample2Code -ne 0 -or
           $d.MetricsCode -ne 0 -or $d.EnforcedStatus -ne 0 -or ($d.Metrics.Id -join ',') -ne '1,2,3,10,12'){
            throw 'GPM interval unavailable'
        }
        $reasonStart=(Get-Date).ToString('o')
        $query='temperature.gpu,clocks_event_reasons.sw_power_cap,clocks_event_reasons.hw_power_brake_slowdown,clocks_event_reasons.sw_thermal_slowdown,clocks_event_reasons.hw_thermal_slowdown,power.draw.instant'
        $reason=@(& "$env:SystemRoot\System32\nvidia-smi.exe" "--query-gpu=$query" '--format=csv,noheader,nounits')
        $reasonEnd=(Get-Date).ToString('o')
        if($LASTEXITCODE -or $reason.Count -ne 1){throw 'GPU clock event query failed'}
        $fields=$reason[0] -split ',\s*'
        if($fields.Count -ne 6){throw 'GPU clock event format changed'}
    }
    $p=(& (Join-Path $PSScriptRoot 'test-8e9a-pcf.ps1')).Readings[0]
    if(!$p.SingleValidController -or $p.PCF.Controllers.Count -ne 1 -or $p.AcLine -ne 'Online' -or
        $p.PCF.Mask -ne 1 -or $p.PCF.Controllers[0].Layout -ne 1 -or !$p.PCF.Controllers[0].Valid -or
        $p.PCF.BoostStatus -ne 0 -or $null -eq $p.PCF.DynamicBoost -or
        $r.BoardStatus -ne 0 -or $null -eq $r.BoardF7CandidateMw -or $r.MaxW -notmatch '^[0-9]+(\.[0-9]+)?$' -or
        [decimal]$r.MaxW -ne $p.NvmlMaxW -or $r.BoardRange.MaxMw -ne ($p.NvmlMaxW*1000) -or
        $r.EnforcedW -notmatch '^[0-9]+(\.[0-9]+)?$' -or $null -eq $p.NvmlEnforcedW){
        throw 'Missing or inconsistent sample'
    }
    $c=$p.PCF.Controllers[0]
    $row=[ordered]@{
        Start=$start; BoardEnd=$r.Timestamp; PlatformStart=$p.Start; End=$p.End
        MaxW=$r.MaxW; BeforeW=$r.EnforcedW; F7mW=$r.BoardF7CandidateMw; AfterW=$p.NvmlEnforcedW
        PCFmW=$c.MaxGpuMw; MinmW=$c.MinGpuMw; DefaultmW=$c.DefaultGpuMw; TPPmW=$c.PlatformTargetMw
        Boost=$p.PCF.DynamicBoost; AvgW=$p.NvmlDrawAvgW; Util=$p.GpuUtilPct; F7Status=$r.ClientQueries[0].Status
        Sources=($r.BoardDetails.Sources | ForEach-Object {"$($_.Source)=$($_.Raw)"}) -join '/'
    }
    if($IncludeGpm){
        $row.GpmStart=$g.Start
        $row.GpmEnd=$g.End
        $row.GpmEnforcedMw=$d.EnforcedMw
        $row.EnforcedReadingsAgree=([decimal]$r.EnforcedW -eq $p.NvmlEnforcedW -and [decimal]$r.EnforcedW*1000 -eq $d.EnforcedMw)
        $names='GraphicsPct','SmActivePct','SmOccupancyPct','DramBandwidthPct','Fp32Pct'
        for($j=0;$j -lt 5;$j++){
            $row[$names[$j]]=$d.Metrics[$j].Percent
            $row[$names[$j]+'Status']=$d.Metrics[$j].Status
        }
        $row.ReasonStart=$reasonStart
        $row.ReasonEnd=$reasonEnd
        $row.TemperatureC=$fields[0]
        $row.SoftwarePowerCap=$fields[1]
        $row.HardwarePowerBrake=$fields[2]
        $row.SoftwareThermal=$fields[3]
        $row.HardwareThermal=$fields[4]
        $row.InstantW=$fields[5]
    }
    [pscustomobject]$row
    if(!$IncludeGpm -and $i -lt $Samples){Start-Sleep -Milliseconds 600}
})
if($Csv){$rows|Export-Csv -LiteralPath $Csv -NoTypeInformation -NoClobber -Encoding UTF8}
$rows
