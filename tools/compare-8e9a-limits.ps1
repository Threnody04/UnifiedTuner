#Requires -Version 5.1
# No setters, automatic elevation, scheduled tasks, registry writes or restarts.
[CmdletBinding()]
param([string]$Baseline,[string]$Replay,[switch]$Save,[switch]$Json,[switch]$SelfTest)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'

function Get-OmenSigningState {
    if(!('OmenBootPolicy.ReadOnly' -as [type])){
        Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
namespace OmenBootPolicy {
    public static class ReadOnly {
        [StructLayout(LayoutKind.Sequential)]
        struct Integrity {public uint Length,Options;}
        [DllImport("ntdll.dll", ExactSpelling=true)]
        static extern int NtQuerySystemInformation(int kind,ref Integrity result,uint size,out uint actual);
        public static uint Flags() {
            var ci=new Integrity {Length=8};
            uint n;
            int rc=NtQuerySystemInformation(103,ref ci,8,out n);
            if(rc!=0 || n!=8 || ci.Length!=8) throw new InvalidOperationException("Integrity query: "+rc);
            return ci.Options;
        }
    }
}
'@
    }
    $flags=[OmenBootPolicy.ReadOnly]::Flags()
    [pscustomobject]@{ IntegrityEnabled=[bool]($flags -band 1); TestSignedAllowed=[bool]($flags -band 2) }
}

function Get-OmenGpuTag {
    $id=@(& "$env:SystemRoot\System32\nvidia-smi.exe" '--query-gpu=uuid' '--format=csv,noheader')
    if ($LASTEXITCODE -ne 0 -or $id.Count -ne 1 -or $id[0] -notmatch '^GPU-[0-9A-F-]{36}$') {
        throw 'No single NVIDIA GPU identity.'
    }
    $sha=[Security.Cryptography.SHA256]::Create()
    try { [BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($id[0]))).Replace('-','') }
    finally {$sha.Dispose()}
}

function Get-OmenSummary($Report) {
    if ($Report.Schema -ne 1 -or $Report.Readings.Count -lt 3 -or $Report.GpuTag -notmatch '^[0-9A-F]{64}$') {
        throw 'Expected a complete v1 report.'
    }
    $first=$Report.Readings[0]
    if ($first.Board -ne '8E9A' -or $first.Device -ne '0x2C5810DE' -or $first.Subsystem -ne '0x8E9A103C' -or
        $first.Driver -ne '621.47' -or $first.BIOS -ne 'F.06' -or $first.Vbios -ne '98.03.84.00.26' -or
        $first.RomSha256 -ne 'E14EE054DCA417B46F5152A46FDEF10CA1EAAFBE7CDA1E4CDCCF8BC780CADA02') {throw 'Unknown device or ROM'}
    $max=$null
    $lowest=$null
    $highest=$null
    $allEnforced=$true
    $consistent=$true
    $previous=$null
    $startTime=$null
    foreach($row in $Report.Readings) {
        $instant=[DateTimeOffset]$row.Timestamp
        if ($null -ne $previous -and $instant -le $previous){throw 'Duplicate or unordered timestamps'}
        if ($null -eq $previous){$startTime=$instant}
        $previous=$instant
        foreach($key in 'Board','BIOS','Device','Subsystem','Driver','Vbios','RomSha256'){
            if($row.$key -ne $first.$key){throw "Identity changed: $key"}
        }
        if($null -eq $row.BoardRange -or $row.BoardRangeStatus -ne 0 -or
            $row.BoardRange.MaxMw -notmatch '^[0-9]{1,7}$' -or
            $row.MaxW -notmatch '^[0-9]+(\.[0-9]+)?$' -or [decimal]$row.BoardRange.MaxMw -le 0 -or
            [decimal]$row.BoardRange.MaxMw -gt 1000000 -or [decimal]$row.BoardRange.MaxMw -ne ([decimal]$row.MaxW*1000)){
            $consistent=$false
            continue
        }
        if($null -eq $max){$max=[decimal]$row.BoardRange.MaxMw}
        if($max -ne [decimal]$row.BoardRange.MaxMw){$consistent=$false}
        if($row.EnforcedW -notmatch '^[0-9]+(\.[0-9]+)?$'){$allEnforced=$false;continue}
        $mw=[decimal]::Parse([string]$row.EnforcedW,[cultureinfo]::InvariantCulture)*1000
        if($mw -le 0 -or $mw -gt $row.BoardRange.MaxMw){$allEnforced=$false;continue}
        if($null -eq $lowest -or $mw -lt $lowest){$lowest=$mw}
        if($null -eq $highest -or $mw -gt $highest){$highest=$mw}
    }
    # The PCF reader also queried nvidia-smi. Check that extra observation, not the PCF cap, here.
    if ($null -ne $Report.Platform) {
        $p=$Report.Platform
        if([DateTimeOffset]$p.Start -lt $startTime -or [DateTimeOffset]$p.End -lt [DateTimeOffset]$p.Start -or
           [DateTimeOffset]$p.End -gt $previous){throw 'Platform snapshot outside sample interval'}
        if($p.NvmlMaxW -notmatch '^[0-9]+(\.[0-9]+)?$' -or $max -ne [decimal]::Round(([decimal]$p.NvmlMaxW*1000),0)){$consistent=$false}
        if($p.NvmlEnforcedW -notmatch '^[0-9]+(\.[0-9]+)?$'){$allEnforced=$false}
        else {
            $mw=[decimal]::Round(([decimal]$p.NvmlEnforcedW*1000),0)
            if($mw -le 0 -or $mw -gt $max){$allEnforced=$false}
            if($mw -lt $lowest){$lowest=$mw}
            if($mw -gt $highest){$highest=$mw}
        }
    }
    if(!$consistent){$max=$null}
    if(!$allEnforced -or !$consistent){$lowest=$null;$highest=$null}
    $secure=$Report.SecureBootFlag
    $test=$Report.Signing.TestSignedAllowed
    $ci=$Report.Signing.IntegrityEnabled
    $pcfMax=$null
    if($null -ne $Report.Platform -and $Report.Platform.AcLine -eq 'Online' -and
        $Report.Platform.SingleValidController -eq $true -and $Report.Platform.PCF.Controllers.Count -eq 1){
        $pc=$Report.Platform.PCF.Controllers[0]
        if($pc.Status -eq 0 -and $pc.Valid -eq $true){$pcfMax=$pc.MaxGpuMw}
    }
    [pscustomobject]@{
        FirstSampleUtc=$startTime.UtcDateTime.ToString('o'); LastSampleUtc=$previous.UtcDateTime.ToString('o')
        StableMaxMw=$max; EnforcedMinMw=$lowest; EnforcedMaxMw=$highest; PcfMaxMw=$pcfMax
        SecureBootFlag=$secure; TestSignedAllowed=$test; IntegrityEnabled=$ci
        RequestedBootFlagsObserved=($secure -eq 1 -and $test -is [bool] -and !$test -and $ci -is [bool] -and $ci)
    }
}

# Report each observed ceiling independently. A gap is not a proposed increase.
function Get-GpuGap200($Low,$High) {
    if($null -eq $Low -or $null -eq $High -or $Low -le 0 -or $High -lt $Low -or $High -gt 1000000){return $null}
    [pscustomobject]@{
        MinW=$Low/1000;MaxW=$High/1000
        GapAtHighestW=(200000-$High)/1000;GapAtLowestW=(200000-$Low)/1000
        EveryReadingAt200=($Low -eq 200000 -and $High -eq 200000)
    }
}

# This reports observations only. It never authorizes a write or infers ownership.
function Get-Omen200Evidence($Report,$Summary) {
    $p=$Report.Platform
    $samples=@($Report.Readings)
    $f7=$null
    $context=$false
    $f7Range=$null
    $sourceContext=$true
    $values=@(foreach($r in $samples){
        if(!$r.PSObject.Properties['BoardDetails'] -or $r.BoardStatus -ne 0 -or
           $null -eq $r.BoardDetails -or !$r.BoardDetails.PSObject.Properties['Sources'] -and
           !($r.BoardDetails -is [Collections.IDictionary] -and $r.BoardDetails.Contains('Sources'))){$sourceContext=$false;continue}
        $rows=@($r.BoardDetails.Sources)
        $f=@($rows | Where-Object Source -eq '0xF7')
        $others=@($rows | Where-Object Source -ne '0xF7')
        if($others.Count -ne 2 -or (($others.Source | Sort-Object) -join ',') -ne '0xFC,0xFE' -or
           @($others | Where-Object {$_.Raw -ne [uint32]::MaxValue}).Count){$sourceContext=$false}
        if(!$r.PSObject.Properties['BoardRange'] -or $null -eq $r.BoardRange -or
            $r.BoardRange.MinMw -ne 5000 -or $r.BoardRange.DefaultMw -ne 95000){$sourceContext=$false}
        $q=@($r.ClientQueries | Where-Object Source -eq '0xF7')
        if($q.Count -ne 1 -or ($q[0].Status -ne -104 -and
            ($q[0].Status -ne 0 -or !$q[0].LayoutMatches -or $q[0].CandidateMw -ne $r.BoardF7CandidateMw))){
            $sourceContext=$false
        }
        if($r.BoardDetails.EntryCount -eq $rows.Count -and ($r.BoardDetails.Mask -band 4) -and
            ($r.BoardDetails.SupportedMask -band 4) -and $r.BoardDetails.Version -eq 0x106e0 -and $r.BoardDetails.F7Count -eq 1 -and
            $f.Count -eq 1 -and $null -ne $r.BoardF7CandidateMw -and
            $r.BoardF7CandidateMw -eq $f[0].Raw -and $r.BoardF7CandidateMw -eq $f[0].CandidateMw){
            $r.BoardF7CandidateMw
        }
    })
    if($values.Count -gt 0 -and $values.Count -eq $samples.Count){
        $limits=$values | Measure-Object -Minimum -Maximum
        $f7Range=Get-GpuGap200 $limits.Minimum $limits.Maximum
        if($limits.Minimum -eq $limits.Maximum -and $null -ne $f7Range){$f7=$values[0]}
    }
    if($null -ne $Summary.PcfMaxMw){
        $c=$p.PCF.Controllers[0]
        $context=($p.PCF.Mask -eq 1 -and $c.Index -eq 0 -and $c.Layout -eq 1 -and
            $p.PCF.BoostStatus -eq 0 -and $p.PCF.DynamicBoost -eq $true -and
            $c.PlatformTargetMw -eq 315000 -and $c.MinGpuMw -eq 145000 -and $c.DefaultGpuMw -eq 150000)
    }
    $state='IncompleteOrUnstable'
    if($null -ne $f7 -and $null -ne $Summary.StableMaxMw -and $null -ne $Summary.PcfMaxMw -and
        $null -ne $Summary.EnforcedMinMw -and $Summary.EnforcedMinMw -eq $Summary.EnforcedMaxMw){
        $state=if(!$context -or !$sourceContext){'OtherFieldsChanged'}
            elseif($Summary.StableMaxMw -lt 200000){'MaxBelow200'}
            elseif($Summary.StableMaxMw -ne 200000){'UnexpectedMax'}
            elseif($Summary.PcfMaxMw -ne 200000 -and $f7 -ne 200000){'NeitherAt200'}
            elseif($Summary.PcfMaxMw -ne 200000){'F7OnlyAt200'}
            elseif($f7 -ne 200000){'PcfOnlyAt200'}
            elseif($Summary.EnforcedMinMw -ne 200000){'BothAt200EnforcedBelow'}
            else{'LimitsAt200DrawUnverified'}
    }
    [pscustomobject]@{
        GpuOnly=[pscustomobject]@{
            DriverAndBoardMax=Get-GpuGap200 $Summary.StableMaxMw $Summary.StableMaxMw
            PcfGpuMax=Get-GpuGap200 $Summary.PcfMaxMw $Summary.PcfMaxMw
            BoardF7Candidate=$f7Range
            Enforced=Get-GpuGap200 $Summary.EnforcedMinMw $Summary.EnforcedMaxMw
        }
        TargetW=200;State=$state;BoardF7StableMw=$f7;PcfSingleSampleMw=$Summary.PcfMaxMw
        PlatformCompanionsMatch=$context;OtherSourcesMatch=$sourceContext
        SustainedDrawVerified=$false
    }
}

function Compare-OmenReadings($Before,$After) {
    $old=Get-OmenSummary $Before
    $new=Get-OmenSummary $After
    if ($Before.GpuTag -ne $After.GpuTag) {throw 'Different physical GPU'}
    if ([DateTimeOffset]$new.FirstSampleUtc -le [DateTimeOffset]$old.LastSampleUtc){throw 'Reports overlap or comparison order reversed'}
    $reboot=$null
    if($Before.BootUtc -and $After.BootUtc){
        $a=[DateTimeOffset]$Before.BootUtc
        $b=[DateTimeOffset]$After.BootUtc
        if($b -lt $a){throw 'The baseline is from a later boot.'}
        $reboot=($b -gt $a)
    }
    $state='Inconclusive'
    if ($null -ne $old.StableMaxMw -and $null -ne $new.StableMaxMw) {
        if($new.StableMaxMw -eq $old.StableMaxMw){$state='MaxUnchanged'}
        elseif($new.StableMaxMw -lt $old.StableMaxMw){$state='MaxLower'}
        else{$state='MaxHigher'}
    }
    $higher=$null
    if($null -ne $old.StableMaxMw -and $null -ne $new.EnforcedMinMw){$higher=$new.EnforcedMinMw -gt $old.StableMaxMw}
    [pscustomobject]@{
        State=$state; LaterBootObserved=$reboot; AllEnforcedAbovePriorMax=$higher
        Before=$old; After=$new; SustainedDrawVerified=$false
    }
}

if($SelfTest){
    # No live GPU calls, even for tests run on machines without NVIDIA software.
    $identity=@{Board='8E9A';Device='0x2C5810DE';Subsystem='0x8E9A103C';Driver='621.47';BIOS='F.06'
        Vbios='98.03.84.00.26';RomSha256='E14EE054DCA417B46F5152A46FDEF10CA1EAAFBE7CDA1E4CDCCF8BC780CADA02'}
    $base=[pscustomobject]@{
        Schema=1; GpuTag=('A'*64); SecureBootFlag=0; BootUtc='2027-01-01T00:00:00Z'; Platform=$null
        Signing=[pscustomobject]@{TestSignedAllowed=$false;IntegrityEnabled=$true}
        Readings=@(foreach($i in 1..3){[pscustomobject]($identity+@{
            Timestamp="2027-01-01T00:00:0${i}Z"
            MaxW='175.00';EnforcedW='175.00';BoardRangeStatus=0;BoardRange=@{MaxMw=175000}
        })})
    }
    $other=$base | ConvertTo-Json -Depth 6 | ConvertFrom-Json
    foreach($x in $other.Readings){$x.Timestamp=([DateTimeOffset]$x.Timestamp).AddDays(1).ToString('o')}
    $r=Compare-OmenReadings $base $other
    if($r.State -ne 'MaxUnchanged' -or $r.LaterBootObserved -or $r.After.RequestedBootFlagsObserved){throw 'Unchanged'}
    $other.BootUtc='2027-01-02T00:00:00Z'
    $other.SecureBootFlag=1
    foreach($x in $other.Readings){$x.MaxW='180.00';$x.BoardRange.MaxMw=180000}
    $r=Compare-OmenReadings $base $other
    if($r.State -ne 'MaxHigher' -or !$r.LaterBootObserved -or $r.AllEnforcedAbovePriorMax -or !$r.After.RequestedBootFlagsObserved -or $r.SustainedDrawVerified){throw 'Maximum only'}
    $other.Platform=[pscustomobject]@{Start='2027-01-02T00:00:02Z';End='2027-01-02T00:00:02.5Z'
        NvmlMaxW=180;NvmlEnforcedW=150;AcLine='Online';SingleValidController=$false}
    foreach($x in $other.Readings){$x.EnforcedW='180.00'}
    $r=Compare-OmenReadings $base $other
    if($r.AllEnforcedAbovePriorMax -or $r.After.EnforcedMinMw -ne 150000){throw 'Transient drop missed'}
    $other.Platform.NvmlEnforcedW=[double]161.69
    if((Compare-OmenReadings $base $other).After.EnforcedMinMw -ne 161690){throw 'Power conversion precision'}
    $other.Platform.NvmlEnforcedW=180
    $other.Readings[1].EnforcedW='161.69'
    if((Compare-OmenReadings $base $other).After.EnforcedMinMw -ne 161690){throw 'SMI conversion precision'}
    $other.Readings[1].EnforcedW='180.00'
    $other.Platform.NvmlMaxW=175
    if((Compare-OmenReadings $base $other).State -ne 'Inconclusive'){throw 'Transient max conflict missed'}
    $other.Platform=$null
    $other.Signing.TestSignedAllowed=$null
    $other.Readings[0].EnforcedW='N/A'
    $r=Compare-OmenReadings $base $other
    if($null -ne $r.AllEnforcedAbovePriorMax -or $r.After.RequestedBootFlagsObserved){throw 'Unknown values'}
    $other.Readings[1].MaxW='175.00'
    if((Compare-OmenReadings $base $other).State -ne 'Inconclusive'){throw 'Conflicting limits'}
    $last=$other.Readings[2].Timestamp
    $other.Readings[2].Timestamp=$other.Readings[1].Timestamp
    try{ $null=Compare-OmenReadings $base $other; throw 'Duplicate samples accepted' }
    catch{ if($_.Exception.Message -ne 'Duplicate or unordered timestamps'){throw} }
    $other.Readings[2].Timestamp=$last
    $other.GpuTag='B'*64
    try{ $null=Compare-OmenReadings $base $other; throw 'GPU mismatch accepted' }
    catch{ if($_.Exception.Message -ne 'Different physical GPU'){throw} }
    $obs=[pscustomobject]@{Platform=[pscustomobject]@{PCF=@{Mask=1;BoostStatus=0;DynamicBoost=$true
        Controllers=@(@{Index=0;Layout=1;MinGpuMw=145000;DefaultGpuMw=150000;PlatformTargetMw=315000})}}
        Readings=@(foreach($i in 1..3){[pscustomobject]@{BoardStatus=0;BoardF7CandidateMw=175000
            BoardRange=@{MinMw=5000;DefaultMw=95000}
            ClientQueries=@([pscustomobject]@{Source='0xF7';Status=-104;LayoutMatches=$false;CandidateMw=$null})
            BoardDetails=@{Version=0x106e0;F7Count=1;Mask=4;SupportedMask=4;EntryCount=3;Sources=@(
                [pscustomobject]@{Source='0xFC';Raw=[uint32]::MaxValue}
                [pscustomobject]@{Source='0xF7';Raw=175000;CandidateMw=175000}
                [pscustomobject]@{Source='0xFE';Raw=[uint32]::MaxValue}
            )}}})}
    $sum=@{PcfMaxMw=175000;StableMaxMw=180000;EnforcedMinMw=175000;EnforcedMaxMw=175000}
    foreach($case in @(
        @(180,175,175,175,'MaxBelow200'),@(200,175,175,175,'NeitherAt200'),
        @(200,200,175,175,'PcfOnlyAt200'),@(200,175,200,175,'F7OnlyAt200'),
        @(200,200,200,175,'BothAt200EnforcedBelow'),@(200,200,200,200,'LimitsAt200DrawUnverified'))){
        $sum.StableMaxMw=$case[0]*1000
        $sum.PcfMaxMw=$case[1]*1000
        $sum.EnforcedMinMw=$sum.EnforcedMaxMw=$case[3]*1000
        foreach($r in $obs.Readings){$r.BoardF7CandidateMw=$r.BoardDetails.Sources[1].Raw=$r.BoardDetails.Sources[1].CandidateMw=$case[2]*1000}
        $ev=Get-Omen200Evidence $obs $sum
        if($ev.State -ne $case[4] -or $ev.SustainedDrawVerified){throw "Unexpected evidence: $($ev.State)"}
    }
    $one=$obs.Readings[0]
    $one.BoardDetails.SupportedMask=0
    if((Get-Omen200Evidence $obs $sum).State -ne 'IncompleteOrUnstable'){throw 'Unsupported mask accepted'}
    $one.BoardDetails.SupportedMask=4
    $one.BoardDetails.EntryCount=4
    if((Get-Omen200Evidence $obs $sum).State -ne 'IncompleteOrUnstable'){throw 'Wrong count accepted'}
    $one.BoardDetails.EntryCount=3
    $one.BoardRange.DefaultMw=155000
    if((Get-Omen200Evidence $obs $sum).State -ne 'OtherFieldsChanged'){throw 'Board default drift missed'}
    $one.BoardRange.DefaultMw=95000
    $one.ClientQueries[0].Status=0
    $one.ClientQueries[0].LayoutMatches=$true
    $one.ClientQueries[0].CandidateMw=175000
    if((Get-Omen200Evidence $obs $sum).State -ne 'OtherFieldsChanged'){throw 'Client conflict missed'}
    $one.ClientQueries[0].Status=-104
    $obs.Platform.PCF.Controllers[0].PlatformTargetMw=320000
    if((Get-Omen200Evidence $obs $sum).State -ne 'OtherFieldsChanged'){throw 'TPP drift missed'}
    $var=$obs.Readings[1]
    $var.BoardF7CandidateMw=$var.BoardDetails.Sources[1].Raw=$var.BoardDetails.Sources[1].CandidateMw=164785
    $sum.StableMaxMw=180000
    $sum.PcfMaxMw=175000
    $sum.EnforcedMinMw=161690
    $sum.EnforcedMaxMw=175000
    $ev=Get-Omen200Evidence $obs $sum
    if($ev.State -ne 'IncompleteOrUnstable' -or $ev.PlatformCompanionsMatch -or
        $ev.GpuOnly.DriverAndBoardMax.GapAtHighestW -ne 20 -or $ev.GpuOnly.PcfGpuMax.GapAtHighestW -ne 25 -or
        $ev.GpuOnly.BoardF7Candidate.MinW -ne 164.785 -or $ev.GpuOnly.BoardF7Candidate.EveryReadingAt200 -or
        $ev.GpuOnly.Enforced.GapAtLowestW -ne 38.31){throw 'GPU-only ranges lost or misclassified'}
    $obs.Readings[1].BoardF7CandidateMw=$null
    if($null -ne (Get-Omen200Evidence $obs $sum).GpuOnly.BoardF7Candidate){throw 'Partial F7 range accepted'}
    if((Get-Omen200Evidence $obs $sum).State -ne 'IncompleteOrUnstable'){throw 'Missing F7 accepted'}
    'Offline power comparison tests passed.'
    return
}

$prior=$null
if($Baseline){
    $prior=Get-Content -LiteralPath $Baseline -Raw | ConvertFrom-Json
    $null=Get-OmenSummary $prior
}
if($PSBoundParameters.ContainsKey('Replay')){
    if([string]::IsNullOrWhiteSpace($Replay)){throw 'Replay path required.'}
    if($Save){throw 'Replay does not save or change reports.'}
    $report=Get-Content -LiteralPath $Replay -Raw | ConvertFrom-Json
    $warnings=$report.Warnings
}else{
$tag=Get-OmenGpuTag
$signing=[pscustomobject]@{TestSignedAllowed=$null; IntegrityEnabled=$null}
$secureBoot=$null
$boot=$null
$platform=$null
$warnings=@()
try { $signing=Get-OmenSigningState } catch { $warnings+='Integrity state unavailable' }
try { $secureBoot=Get-ItemPropertyValue 'HKLM:\SYSTEM\CurrentControlSet\Control\SecureBoot\State' UEFISecureBootEnabled } catch {$warnings+='Secure Boot state unavailable'}
try { $boot=(Get-CimInstance Win32_OperatingSystem -Property LastBootUpTime).LastBootUpTime.ToUniversalTime().ToString('o') } catch {$warnings+='Boot time unavailable'}
$readings=@(foreach($i in 1..3) {
    if($i -gt 1){Start-Sleep -Seconds 1}
    & (Join-Path $PSScriptRoot 'test-8e9a-requests.ps1') -CompareRom
    if($i -eq 2) {
        try { $platform=(& (Join-Path $PSScriptRoot 'test-8e9a-pcf.ps1')).Readings[0] }
        catch { $warnings+='PCF unavailable' }
    }
})
if($tag -ne (Get-OmenGpuTag)){throw 'GPU changed during collection'}
$report=[pscustomobject]@{
    Schema=1; GpuTag=$tag; BootUtc=$boot; Signing=$signing; SecureBootFlag=$secureBoot
    Readings=$readings; Platform=$platform; Warnings=$warnings
}
}
$summary=Get-OmenSummary $report
$diff=$null
if($null -ne $prior){$diff=Compare-OmenReadings $prior $report}
$path=$null
if($Save){
    $dir=Join-Path $PSScriptRoot '..\artifacts\telemetry'
    $null=[IO.Directory]::CreateDirectory($dir)
    $path=[IO.Path]::GetFullPath((Join-Path $dir ("limits-8e9a-{0}-{1}.json" -f (Get-Date -Format 'yyyyMMdd-HHmmss-fff'),$PID)))
    $report | ConvertTo-Json -Depth 10 | Out-File -LiteralPath $path -Encoding utf8 -NoClobber
}
$output=[pscustomobject]@{File=$path;Summary=$summary;Evidence200=Get-Omen200Evidence $report $summary;Comparison=$diff;Warnings=$warnings;Report=$report}
if($Json){$output|ConvertTo-Json -Depth 12}else{$output}
