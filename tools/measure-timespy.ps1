#Requires -Version 5.1
# Offline analysis of a completed timespy CSV. Never issue GPU or firmware commands.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Csv,[switch]$Json)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$inv=[Globalization.CultureInfo]::InvariantCulture
function Get-ReadingStats([object[]]$Rows,[string]$Column) {
    $values=@(foreach($r in $Rows) {
        if ($r.$Column -match '^\d+(\.\d+)?$'){ [double]::Parse($r.$Column,$inv) }
    })
    $stats=[ordered]@{Count=$values.Count; Missing=$Rows.Count-$values.Count; Min=$null;Mean=$null;Max=$null}
    if($values.Count){
        $m=$values|Measure-Object -Minimum -Maximum -Average
        $stats.Min=$m.Minimum
        $stats.Mean=[Math]::Round($m.Average,3)
        $stats.Max=$m.Maximum
    }
    [pscustomobject]$stats
}
function Get-ReasonStats([object[]]$Rows,[string]$Reason) {
    $field='clocks_event_reasons.'+$Reason
    $active=@($Rows|Where-Object {$_.$field -eq 'Active'}).Count
    $inactive=@($Rows|Where-Object {$_.$field -eq 'Not Active'}).Count
    [pscustomobject]@{Reason=$Reason; Active=$active; Inactive=$inactive; Missing=$Rows.Count-$active-$inactive}
}
$all=@(Import-Csv -LiteralPath $Csv)
if(!$all.Count){throw 'Empty input'}
$identity=@($all |Group-Object driver_version,name,'pci.bus_id',vbios_version)
if($identity.Count -ne 1){throw 'Device or driver changed during collection'}
$times=@(foreach($r in $all){[datetime]::ParseExact($r.timestamp,'yyyy/MM/dd HH:mm:ss.fff',$inv)})
$gap=0
for($i=1;$i -lt $times.Count;$i++){
    $delta=($times[$i]-$times[$i-1]).TotalSeconds
    if($delta -le 0){throw 'Unordered samples'}
    if($delta -gt $gap){$gap=$delta}
}
$bench=@($all | Where-Object {$_.'timespy.process' -match '(^|\|)3DMarkTimeSpy(\||$)'})
$load=@($bench | Where-Object {$_.'utilization.gpu' -match '^\d+$' -and [int]$_.'utilization.gpu' -ge 90 -and [int]$_.'utilization.gpu' -le 100})
if(!$load.Count){throw 'No Time Spy samples with GPU utilization at least 90%'}
$reasons=@('sw_power_cap','hw_power_brake_slowdown','sw_thermal_slowdown','hw_thermal_slowdown','board_limit','reliability')
$start=[datetime]::ParseExact($load[0].timestamp,'yyyy/MM/dd HH:mm:ss.fff',$inv)
$bins=@($load|Group-Object {[int][math]::Floor((([datetime]::ParseExact($_.timestamp,'yyyy/MM/dd HH:mm:ss.fff',$inv))-$start).TotalSeconds/60)}|Sort-Object {[int]$_.Name})
$report=[pscustomobject]@{
    Csv=(Split-Path $Csv -Leaf);Device=$identity[0].Name
    First=$all[0].timestamp;Last=$all[-1].timestamp;MaxIntervalSeconds=$gap
    Total=$all.Count;TimeSpyRows=$bench.Count;HighLoadRows=$load.Count
    HighLoadFirst=$load[0].timestamp;HighLoadLast=$load[-1].timestamp
    TimeSpyMaxW=Get-ReadingStats $bench 'power.max_limit'
    TimeSpyEnforcedW=Get-ReadingStats $bench 'enforced.power.limit'
    HighLoadEnforcedW=Get-ReadingStats $load 'enforced.power.limit'
    HighLoadAverageW=Get-ReadingStats $load 'power.draw.average'
    HighLoadInstantW=Get-ReadingStats $load 'power.draw.instant'
    HighLoadTemperatureC=Get-ReadingStats $load 'temperature.gpu'
    HighLoadGpuPercent=Get-ReadingStats $load 'utilization.gpu'
    HighLoadClockMHz=Get-ReadingStats $load 'clocks.current.graphics'
    HighLoadEvents=@(foreach($reason in $reasons){Get-ReasonStats $load $reason})
    # Report raw counter ranges only. Do not infer durations from sampled flags.
    TimeSpyCountersUs=@(foreach($reason in $reasons[0..3]){
        [pscustomobject]@{Reason=$reason; Readings=Get-ReadingStats $bench ('clocks_event_reasons_counters.'+$reason)}
    })
    HighLoadByMinute=@(foreach($bin in $bins){
        $rows=$bin.Group
        [pscustomobject]@{
            Minute=([int]$bin.Name+1); HighLoadRows=$rows.Count
            AvgW=(Get-ReadingStats $rows 'power.draw.average').Mean
            TempMaxC=(Get-ReadingStats $rows 'temperature.gpu').Max
            AvgClockMHz=(Get-ReadingStats $rows 'clocks.current.graphics').Mean
            MinEnforcedW=(Get-ReadingStats $rows 'enforced.power.limit').Min
            MaxEnforcedW=(Get-ReadingStats $rows 'enforced.power.limit').Max
            PowerFlagCount=(Get-ReasonStats $rows 'sw_power_cap').Active
        }
    })
}
if($Json){$report|ConvertTo-Json -Depth 6}else{$report}
