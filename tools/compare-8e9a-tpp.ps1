#Requires -Version 5.1
# Read-only. Offline correlation of one OMEN BG log and two project snapshots.
# Only structured TPP fields and times leave the parser. No hardware access.
[CmdletBinding()]
param([string]$HpLog,[string]$Before,[string]$After,[switch]$Json,[switch]$SelfTest)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'

function Read-ProfileEvents([string[]]$Lines) {
    $lineNo=0
    foreach($line in $Lines){
        $lineNo++
        if($line -notmatch '^(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d\.\d{1,7} [+-]\d\d:\d\d) \[INF\] \[PID: (\d+)\] \[TID: (\d+)\] (.+)$'){continue}
        $time=[datetimeoffset]::Parse($Matches[1],[cultureinfo]::InvariantCulture)
        $processId=$Matches[2];$threadId=$Matches[3];$body=$Matches[4]
        $kind=$null;$v=$null;$extra=$null
        if($body -match '^DefaultConcurrentTdpNoCache = (\d+)$'){$kind='Default';$v=[int]$Matches[1]}
        elseif($body -match '^PowerContext\(\), TppMinValue=(\d+), TppMaxValue=(\d+)$'){
            $kind='Range';$v=[int]$Matches[1];$extra=[int]$Matches[2]
        }
        elseif($body -match '^Entry::RestoreStorageSettings - PerformanceModeTppMode = (True|False), PerformanceModeTppOffset = (\d+)(,|$)'){
            $kind='PerformanceOffset';$v=[int]$Matches[2];$extra=[bool]::Parse($Matches[1])
        }
        elseif($body -match '^Entry::BroadcastCurrentMode - mode=(L\d+), basicMode=(\w+)$'){
            $kind='Broadcast';$v=$Matches[1];$extra=$Matches[2]
        }
        elseif($body -match '^AdaptivePowerControlV1::SetConcurrentTdp - value=(\d+)$'){$kind='Request';$v=[int]$Matches[1]}
        elseif($body -match '^\[ExecuteBiosWmiCommandThruDriver\] inputData=255,255,255,(\d+),$'){$kind='ConcurrentInput';$v=[int]$Matches[1]}
        elseif($body -match '^NvidiaBackgroundModel::OnAPTBG_DeviceChangeEventHandler - Display Adapters Change (True|False) NVGPU True$'){
            $kind='DisplayChange';$v=[bool]::Parse($Matches[1])
        }
        if($kind){
            [pscustomobject]@{Time=$time;Line=$lineNo;Kind=$kind;Value=$v;Extra=$extra;Process=$processId;Thread=$threadId}
        }
    }
}
function Test-HpRequest($Events){
    foreach($key in 'Default','Range','PerformanceOffset','Broadcast','Request','ConcurrentInput'){
        $set=@($Events | Where-Object Kind -eq $key)
        if($set.Count -ne 1){return $false}
    }
    $d=$Events | Where-Object Kind -eq Default
    $r=$Events | Where-Object Kind -eq Range
    $o=$Events | Where-Object Kind -eq PerformanceOffset
    $m=$Events | Where-Object Kind -eq Broadcast
    $q=$Events | Where-Object Kind -eq Request
    $next=@($Events | Where-Object {$_.Kind -eq 'ConcurrentInput' -and $_.Line -eq ($q.Line+1) -and
        $_.Thread -eq $q.Thread -and $_.Process -eq $q.Process -and $_.Value -eq $q.Value -and
        $_.Time -ge $q.Time -and $_.Time -le $q.Time.AddSeconds(1)})
    if($next.Count -ne 1 -or $m.Extra -ne 'Performance' -or !$o.Extra){return $false}
    foreach($e in $d,$r,$o,$m){if($e.Process -ne $q.Process -or $e.Time -gt $q.Time){return $false}}
    return ($r.Value -eq $d.Value -and $r.Extra -eq $q.Value -and $o.Value -gt 0 -and
        $d.Value+$o.Value -eq $q.Value -and $q.Value -lt 255)
}
function Read-LimitPoint($Path){
    $rep=Get-Content -LiteralPath $Path -Raw | ConvertFrom-Json
    $p=$rep.Platform
    if($rep.Schema -ne 1 -or !$rep.BootUtc -or $rep.GpuTag -notmatch '^[A-F0-9]{64}$' -or
        $rep.Readings.Count -lt 3 -or $null -eq $p -or $p.AcLine -ne 'Online' -or
        $p.SingleValidController -ne $true -or $p.PCF.Mask -ne 1 -or $p.PCF.Controllers.Count -ne 1 -or
        $p.PCF.BoostStatus -ne 0 -or $p.PCF.DynamicBoost -ne $true){throw 'Missing or changed PCF context'}
    $c=$p.PCF.Controllers[0]
    if($c.Index -ne 0 -or $c.Layout -ne 1 -or $c.Status -ne 0 -or !$c.Valid -or
       $c.MinGpuMw -ne 145000 -or $c.DefaultGpuMw -ne 150000 -or $c.MaxGpuMw -ne 175000 -or
       $c.PlatformTargetMw -lt 1000 -or $c.PlatformTargetMw -gt 1000000){throw 'Unexpected controller or GPU budget'}
    foreach($r in $rep.Readings){
        if($r.Board -ne '8E9A' -or $r.BIOS -ne 'F.06' -or $r.Driver -ne '621.47' -or
            $r.Device -ne '0x2C5810DE' -or $r.Subsystem -ne '0x8E9A103C' -or $r.Vbios -ne '98.03.84.00.26' -or
            $r.BoardRangeStatus -ne 0 -or $r.BoardRange.MaxMw -ne ($p.NvmlMaxW*1000) -or
            [decimal]$r.MaxW -ne $p.NvmlMaxW){throw 'GPU or MAX mismatch'}
    }
    if([datetimeoffset]$p.Start -lt [datetimeoffset]$rep.Readings[0].Timestamp -or
        [datetimeoffset]$p.End -lt [datetimeoffset]$p.Start -or
        [datetimeoffset]$p.End -gt [datetimeoffset]$rep.Readings[-1].Timestamp){throw 'Invalid PCF interval'}
    [pscustomobject]@{Tag=$rep.GpuTag;Boot=[datetimeoffset]$rep.BootUtc;Start=[datetimeoffset]$p.Start
        End=[datetimeoffset]$p.End;TppMw=$c.PlatformTargetMw;DefaultMw=$c.DefaultGpuMw;MaxW=$p.NvmlMaxW}
}
if($SelfTest){
    $inputLines=@('DefaultConcurrentTdpNoCache = 60','PowerContext(), TppMinValue=60, TppMaxValue=165',
        'Entry::RestoreStorageSettings - PerformanceModeTppMode = True, PerformanceModeTppOffset = 105',
        'Entry::BroadcastCurrentMode - mode=L7, basicMode=Performance',
        'AdaptivePowerControlV1::SetConcurrentTdp - value=165','[ExecuteBiosWmiCommandThruDriver] inputData=255,255,255,165,')
    $lines=@($inputLines|ForEach-Object {"2027-01-01 02:43:59.0000000 +08:00 [INF] [PID: 3] [TID: 5] $_"})
    $events=@(Read-ProfileEvents $lines)
    if(!(Test-HpRequest $events)){throw 'Missed matched request'}
    if(Test-HpRequest ($events+$events[0])){throw 'Accepted ambiguous defaults'}
    foreach($ix in 0..5){
        $bad=$lines.Clone()
        $bad[$ix]=$bad[$ix].Replace('PID: 3','PID: 4')
        if(Test-HpRequest @(Read-ProfileEvents $bad)){throw 'Mixed process accepted'}
    }
    $inputs=@(Read-ProfileEvents (@($lines[5]) + @('unrelated')))
    if($inputs.Count -ne 1 -or $inputs[0].Kind -ne 'ConcurrentInput'){throw 'Standalone input missed'}
    $other=$lines[5].Replace('165,','60,')
    if(Test-HpRequest @(Read-ProfileEvents ($lines+@($other)))){throw 'Conflicting WMI input accepted'}
    $events[2].Extra=$false
    if(Test-HpRequest $events){throw 'Offset disabled'}
    $events[2].Extra=$true
    $events[5].Value=60
    if(Test-HpRequest $events){throw 'Wrong input'}
    'Offline HP TPP parser tests passed.'
    return
}
if(!$HpLog -or !$Before -or !$After){throw 'Specify -HpLog, -Before and -After. See docs/8E9A-TPP.zh-CN.md.'}
$a=Read-LimitPoint $Before
$b=Read-LimitPoint $After
if($a.Tag -ne $b.Tag -or $a.Boot -ne $b.Boot -or $a.Boot -gt $a.Start -or $b.Start -le $a.End -or
    $a.MaxW -ne $b.MaxW){throw 'Unmatched GPU, boot, time order or MAX'}
$lines=Get-Content -LiteralPath $HpLog -Encoding UTF8
$times=@(foreach($line in $lines){
    if($line -match '^(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d\.\d{1,7} [+-]\d\d:\d\d) '){$Matches[1]}
})
if(!$times.Count){throw 'Missing log timestamps'}
$first=[datetimeoffset]::Parse($times[0],[cultureinfo]::InvariantCulture)
$last=[datetimeoffset]::Parse($times[-1],[cultureinfo]::InvariantCulture)
$events=@(Read-ProfileEvents $lines | Where-Object {$_.Time -ge $a.Boot -and $_.Time -le $b.End})
$early=@($events | Where-Object {$_.Time -lt $a.Start})
$match=Test-HpRequest $early
$delta=$a.TppMw-$b.TppMw
$fits=$null
if($match){
    $d=$early | Where-Object Kind -eq Default
    $o=$early | Where-Object Kind -eq PerformanceOffset
    $q=$early | Where-Object Kind -eq Request
    $fits=($a.TppMw -eq $a.DefaultMw+1000*$q.Value -and $b.TppMw -eq $b.DefaultMw+1000*$d.Value -and
        $delta -eq 1000*$o.Value)
}
$report=[pscustomobject]@{
    LogFirst=$first.ToString('o');LogLast=$last.ToString('o')
    LogSpansSnapshots=($first -le $a.Start -and $last -ge $b.End)
    BeforeTime=$a.Start.ToString('o');AfterTime=$b.Start.ToString('o')
    BeforeTppW=$a.TppMw/1000;AfterTppW=$b.TppMw/1000;DropW=$delta/1000
    PcfGpuDefaultW=$a.DefaultMw/1000;PcfGpuMaxW=175;DriverMaxW=$a.MaxW
    HpRequestSequenceMatched=$match;NumericModelFits=$fits
    LaterRequestsInThisLog=@($events|Where-Object {$_.Time -ge $a.Start -and $_.Kind -eq 'Request'}).Count
    LaterConcurrentInputsInThisLog=@($events|Where-Object {$_.Time -ge $a.Start -and $_.Kind -eq 'ConcurrentInput'}).Count
    LaterModeBroadcastsInThisLog=@($events|Where-Object {$_.Time -ge $a.Start -and $_.Kind -eq 'Broadcast'}).Count
    CausalityVerified=$false
    HpEvents=@($events | Select-Object @{n='Time';e={$_.Time.ToString('o')}},Line,Kind,Value,Extra)
}
if($Json){$report|ConvertTo-Json -Depth 5}else{$report}
