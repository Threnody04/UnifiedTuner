#Requires -Version 5.1
# Run only in a fresh x64 Windows PowerShell process. No restart or runtime power setter.
[CmdletBinding(SupportsShouldProcess=$true)]
param([ValidateSet('Check','Stage200')][string]$Action='Check')
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if($PSVersionTable.PSEdition -ne 'Desktop' -or ![Environment]::Is64BitProcess){throw 'Use x64 Windows PowerShell 5.1'}
$principal=[Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
if(!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){throw 'Administrator task verification required'}
$base=Split-Path $PSScriptRoot
$folder=Join-Path $base 'artifacts\telemetry'
$guard=Join-Path $base 'artifacts\8E9A-Recovery-v2\tools\recover-8e9a-200.ps1'
$older=Join-Path $PSScriptRoot 'trial-8e9a-180.ps1'
$statePath='SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}\0002'
$target='romOverride00'
$expected180='00-00-00-00-00-36-7B-05-00-04-20-BF-02-00'
$expected200='00-00-00-00-00-36-7B-05-00-04-40-0D-03-00'
$baseline='artifacts\telemetry\before-200-active180-20270101-125939.json'
$files=@{
    'tools\trial-8e9a-180.ps1'='5EB6C4D896CDEE023A694D9D5E529830E9FA97A0E6A5F583C3F09090D3EEFD9A'
    'tools\test-8e9a-loaded-max.ps1'='B07C8CF2F416F46DB9569525EAEB0A720FAAA246E26754F95F555DBF18698C41'
    'tools\test-8e9a-requests.ps1'='C6C97AFE65538F642D7F98620D918D014DE8612399CAFD91B32542F6146D7B0C'
    'tools\test-8e9a-pcf.ps1'='CC60DB09C18D626BD17D979E4A5F374CC54F4A83E93A6CD52A634D8F52A0B3D2'
    'artifacts\8E9A-Recovery-v2\tools\recover-8e9a-200.ps1'='FA3E557CB676F382D0267D209C8BA3B2079FE3311D1239D7A37A2CDD9FFE0555'
    'artifacts\8E9A-Recovery-v2.zip'='9A768025ABECAA9CA751BA1D6A09A8382D7D79D8F80502CA39E1488383972E84'
    'artifacts\telemetry\before-180-checked-20270101-023649.json'='4A65765E3741D1B4D922AFE876E3FCDA1B52F1CC88BD8A0BBD2F8AFDE6DD8D6C'
    $baseline='A6C639872DA08603CCD4652175BE44C185121D4A300A93DE6DCAD08468A8B75B'
}
function Confirm-TrialFiles {
    foreach($name in $files.Keys){
        $f=Get-Item -LiteralPath (Join-Path $base $name)
        if(($f.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
            (Get-FileHash -LiteralPath $f.FullName -Algorithm SHA256).Hash -ne $files[$name]){throw "Required file changed: $name"}
    }
}
function Confirm-Guard([string]$Required){
    $g=& $guard -Action Check
    $task=Get-ScheduledTask -TaskName 'Nvpwr-8E9A-200W-Recovery-v1' -TaskPath '\' -ErrorAction Stop
    if($g.Configuration -ne $Required -or $g.Guard -ne 'Registered' -or !$g.RanThisBoot -or
       $g.ThisBootTaskResult -ne 18 -or $task.State -ne 'Ready'){throw 'Startup guard or registry mismatch'}
    return $g
}
function Confirm-Live180 {
    $o=& $older -Action Check
    if($o.Configuration -ne 'Staged180' -or $o.RunningImage -ne 'ExactTrial180' -or $o.DeviceStatus -ne 0 -or
        $o.Key -ne $statePath -or $o.ValueName -ne $target){throw 'Unexpected existing override, device or image'}
    $a=& (Join-Path $PSScriptRoot 'test-8e9a-loaded-max.ps1')
    if($a.Driver -ne '621.47' -or $a.Image.LoadedMaxW -ne 180 -or $a.Image.ImageSha256 -ne $o.ImageSha256 -or
        @($a.F7CandidateMw|Where-Object {$_ -ne 175000}).Count -or
        @($a.EnforcedW|Where-Object {[decimal]$_ -ne 175}).Count){throw 'Unexpected runtime policy'}
    return $a
}
function Confirm-Idle {
    if(Get-Process -Name '3DMarkTimeSpy','FurMark*','nvpwr*','Prophecy*' -ErrorAction SilentlyContinue){throw 'Workload or tuner running'}
    $sample=(& (Join-Path $PSScriptRoot 'test-8e9a-pcf.ps1') -Samples 1).Readings[0]
    if(!$sample.SingleValidController -or $sample.AcLine -ne 'Online' -or $sample.PCF.Mask -ne 1 -or
       $sample.PCF.BoostStatus -ne 0 -or !$sample.PCF.DynamicBoost -or $sample.NvmlMaxW -ne 180 -or
       $sample.NvmlEnforcedW -ne 175 -or $null -eq $sample.GpuUtilPct -or $sample.GpuUtilPct -gt 12 -or
       $null -eq $sample.NvmlDrawAvgW -or $sample.NvmlDrawAvgW -gt 65){throw 'Expected idle AC power baseline'}
    $c=$sample.PCF.Controllers[0]
    if($c.Layout -ne 1 -or $c.MaxGpuMw -ne 175000 -or $c.MinGpuMw -ne 145000 -or
       $c.DefaultGpuMw -ne 150000 -or $c.PlatformTargetMw -ne 315000){throw 'PCF policy changed'}
    return [pscustomobject]@{Ac=$sample.AcLine;PcfMaxMw=$c.MaxGpuMw;DrawW=$sample.NvmlDrawAvgW;Util=$sample.GpuUtilPct}
}
function Confirm-Value($key,[string]$hex){
    $names=@($key.GetValueNames()|Where-Object {$_ -like 'romOverride*' -or $_ -eq 'vbios'})
    if($key.GetValue('DriverVersion') -ne '32.0.16.2147' -or $key.GetValue('ProviderName') -ne 'NVIDIA' -or
       $key.GetValue('MatchingDeviceId') -ne 'PCI\VEN_10DE&DEV_2C58&SUBSYS_8E9A103C' -or $names.Count -ne 1 -or
       $names[0] -ne $target -or $key.GetValueKind($target) -ne [Microsoft.Win32.RegistryValueKind]::Binary -or
       [BitConverter]::ToString($key.GetValue($target)) -cne $hex){throw 'Override no longer matches'}
}
foreach($dir in @($base,$PSScriptRoot,(Join-Path $base 'artifacts'),$folder)){
    if((Get-Item -LiteralPath $dir).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Unexpected directory link'}
}
if($Action -eq 'Stage200' -and !$PSCmdlet.ShouldProcess('8E9A Windows GPU MAX 180 W','Replace only with 200 W for next boot')){return}
$log=Join-Path $folder ('max200-{0}-{1}-{2}.json' -f $Action,(Get-Date -Format 'yyyyMMdd-HHmmss-fff'),$PID)
$stream=[IO.File]::Open($log,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
$enteredWrite=$false
$lease=$null
$r=[ordered]@{Started=(Get-Date).ToString('o');Action=$Action;Attempted=$false;Verified=$false;Rebooted=$false;Error=$null}
function Write-TrialReport {
    $b=[Text.Encoding]::UTF8.GetBytes(($r|ConvertTo-Json -Depth 6))
    $stream.Position=0
    $stream.Write($b,0,$b.Length)
    $stream.SetLength($b.Length)
    $stream.Flush($true)
}
try{
    if($Action -eq 'Stage200'){
        # Hold through final guard verification and any failure recovery. Never truncate the lock.
        $lease=[IO.File]::Open((Join-Path $folder 'max200-stage-exclusive.lock'),[IO.FileMode]::OpenOrCreate,[IO.FileAccess]::ReadWrite,[IO.FileShare]::None)
    }
    Confirm-TrialFiles
    $r.GuardBefore=Confirm-Guard 'Existing180'
    $r.ImageBefore=Confirm-Live180
    $r.Idle=Confirm-Idle
    $r.Volume=Get-CimInstance -Namespace 'root\CIMV2\Security\MicrosoftVolumeEncryption' -ClassName Win32_EncryptableVolume -Filter "DriveLetter='$env:SystemDrive'" -Property DriveLetter,ProtectionStatus,ConversionStatus |
        Select-Object DriveLetter,ProtectionStatus,ConversionStatus
    $info=& "$env:SystemRoot\System32\reagentc.exe" /info
    $r.RecoveryLocationPresent=($LASTEXITCODE -eq 0 -and ($info -join ' ') -match 'GLOBALROOT\\device\\harddisk\d+\\partition\d+\\Recovery\\WindowsRE')
    $r.DiskHealthy=(@(Get-PhysicalDisk | Where-Object HealthStatus -ne 'Healthy').Count -eq 0)
    $r.RecoveryReady=($r.DiskHealthy -and $r.RecoveryLocationPresent -and $null -ne $r.Volume -and
        $r.Volume.ProtectionStatus -eq 0 -and $r.Volume.ConversionStatus -eq 0)
    if($Action -eq 'Stage200'){
        if(!$r.RecoveryReady){throw 'Check Windows recovery availability and encryption status before staging'}
        $r.Backup=$baseline
        $backup=Get-Content -LiteralPath (Join-Path $base $baseline) -Raw | ConvertFrom-Json
        if($backup.ValueHex -cne $expected180 -or $backup.Prior180.RunningImage -ne 'ExactTrial180'){throw 'Backup mismatch'}
        $trial=[BitConverter]::GetBytes([int]200000)
        Confirm-TrialFiles
        $null=Confirm-Guard 'Existing180'
        $null=Confirm-Live180
        $r.Idle=Confirm-Idle
        $k=[Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($statePath,$true)
        if(!$k){throw 'No access to driver slot'}
        try{
            Confirm-Value $k $expected180
            $next=$k.GetValue($target)
            $trial.CopyTo($next,10)
            if([BitConverter]::ToString($next) -cne $expected200){throw 'New value differs from recovery target'}
            $r.WritePending=$true
            Write-TrialReport
            Confirm-Value $k $expected180
            $r.Attempted=$true
            $enteredWrite=$true
            $k.SetValue($target,$next,[Microsoft.Win32.RegistryValueKind]::Binary)
            $k.Flush()
            Confirm-Value $k $expected200
        }finally{$k.Dispose()}
        $r.GuardAfter=Confirm-Guard 'Exact200'
        $r.ImageAfter=& (Join-Path $PSScriptRoot 'test-8e9a-loaded-max.ps1')
        if($r.ImageAfter.Image.LoadedMaxW -ne 180){throw 'Unexpected live MAX change'}
        $r.Verified=$true
        $r.WritePending=$false
        $r.Ended=(Get-Date).ToString('o')
        Write-TrialReport
    }
}catch{
    $r.Error=$_.Exception.Message
    if($enteredWrite){
        $r.Verified=$false
        try{
            # Revert only this exact 200 W entry on failure; do not touch foreign state.
            $r.FailureRecovery=& $guard -Action Restore200 -Confirm:$false
        }catch{$r.FailureRecovery='Unverified. Do not reboot.'}
    }
    throw
}finally{
    try{
        if(!$r.Verified){$r.Ended=(Get-Date).ToString('o');Write-TrialReport}
    }finally{
        $stream.Dispose()
        if($null -ne $lease){$lease.Dispose()}
    }
}
[pscustomobject]$r
