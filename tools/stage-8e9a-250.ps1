#Requires -Version 5.1
# Only 8E9A F.06, 621.47, loaded 200 W, stock runtime. Does not reload the GPU.
[CmdletBinding(SupportsShouldProcess=$true)]
param([ValidateSet('Check','Stage250')][string]$Action='Check')
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
if($PSVersionTable.PSEdition -ne 'Desktop' -or ![Environment]::Is64BitProcess){throw 'Use Windows PowerShell x64'}
$principal=[Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
if(!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){throw 'Administrator verification required'}
$base=Split-Path $PSScriptRoot
$folder=Join-Path $base 'artifacts\telemetry'
$guard=Join-Path $PSScriptRoot 'recover-8e9a-250.ps1'
$taskName='Nvpwr-8E9A-250W-Recovery-v1'
$slot='SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}\0002'
$field='romOverride00'
$expected='00-00-00-00-00-36-7B-05-00-04-90-D0-03-00'
$files=@{
    'tools\recover-8e9a-250.ps1'='6A35E9098D49E5555E516EE733AD1AB7E9A1ADA0AF502F480DD1EEFFED758997'
    'tools\check-8e9a-250.ps1'='047573DBF1D30E338FDAC993A40CA069F46E5533601C02F89554F5100D2CA453'
    'tools\trial-8e9a-200.ps1'='400B0192E8878C1AF0958F0E5B141AC9BD3A59160AB8E97B35586B5D1578961E'
    'tools\measure-8e9a-links.ps1'='550843390EC878FDF040BBDCC4FD2A520E20189C8ECAFE5C061DBAA806141164'
    'tools\test-8e9a-requests.ps1'='C6C97AFE65538F642D7F98620D918D014DE8612399CAFD91B32542F6146D7B0C'
    'tools\test-8e9a-pcf.ps1'='CC60DB09C18D626BD17D979E4A5F374CC54F4A83E93A6CD52A634D8F52A0B3D2'
    'artifacts\8E9A-Recovery-v2\tools\recover-8e9a-200.ps1'='FA3E557CB676F382D0267D209C8BA3B2079FE3311D1239D7A37A2CDD9FFE0555'
    'artifacts\telemetry\before-180-checked-20270101-023649.json'='4A65765E3741D1B4D922AFE876E3FCDA1B52F1CC88BD8A0BBD2F8AFDE6DD8D6C'
}
function Assert-Files {
    foreach($key in $files.Keys){
        $f=Get-Item -LiteralPath (Join-Path $base $key)
        if(($f.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
            (Get-FileHash -LiteralPath $f.FullName).Hash -ne $files[$key]){throw "Reference changed: $key"}
    }
}
function Assert-Slot($k,[bool]$present){
    $names=@($k.GetValueNames()|Where-Object {$_ -like 'romOverride*' -or $_ -eq 'vbios'})
    if($k.GetValue('DriverVersion') -ne '32.0.16.2147' -or $k.GetValue('ProviderName') -ne 'NVIDIA' -or
       $k.GetValue('MatchingDeviceId') -ne 'PCI\VEN_10DE&DEV_2C58&SUBSYS_8E9A103C'){throw 'Wrong adapter'}
    if(!$present){
        if($names.Count -ne 0){throw 'Override already present'}
    }elseif($names.Count -ne 1 -or $names[0] -ne $field -or $k.GetValueKind($field) -ne 'Binary' -or
            [BitConverter]::ToString($k.GetValue($field)) -cne $expected){throw 'Override readback failed'}
}
function Confirm-Live {
    $live=& (Join-Path $PSScriptRoot 'check-8e9a-250.ps1')
    if(!$live.Baseline175 -or $live.LoadedMaxW -ne 200 -or
       $live.ImageSha256 -ne 'CC37B04FB692541C5DFC45B2B8D5C6CDD93B8909372E31B91CBAA6B4D8BA363B'){throw 'Not the confirmed 200 W boot at 175 W'}
    foreach($row in $live.Rows){
        if($null -eq $row.Util -or $row.Util -gt 15 -or $row.AvgW -le 0 -or $row.AvgW -gt 65){throw 'Not idle'}
    }
    if(Get-Process -Name '3DMarkTimeSpy','FurMark*','nvpwr*','TestPowerGui','Prophecy*' -ErrorAction SilentlyContinue){throw 'Active workload or tuner'}
    $devices=@(Get-CimInstance Win32_VideoController|Where-Object PNPDeviceID -like 'PCI\VEN_10DE*')
    if($devices.Count -ne 1 -or $devices[0].ConfigManagerErrorCode -ne 0 -or $devices[0].DriverVersion -ne '32.0.16.2147'){throw 'Device mismatch'}
    $events=Get-WinEvent -LogName System -MaxEvents 500 -ErrorAction Stop |
        Where-Object {$_.TimeCreated -gt (Get-Date).AddMinutes(-2) -and $_.Level -in 1,2,3 -and $_.ProviderName -match 'nvlddmkm|^Display$|WHEA-Logger|DxgKrnl|^disk$|stornvme|storport'}
    if($events){throw 'Recent hardware or driver event'}
    return $live
}
function Confirm-Recovery([string]$configuration){
    $g=& $guard -Action Check
    $t=Get-ScheduledTask -TaskPath '\' -TaskName $taskName
    if($g.Guard -ne 'Registered' -or $g.Configuration -ne $configuration -or $t.State -ne 'Ready' -or
       !$g.RanThisBoot -or $g.ThisBootTaskResult -ne 10 -or $g.LastRunTime -lt $script:checkFrom -or $g.LastRunTime -le $script:priorRun){throw 'Recovery not verified'}
    return $g
}
foreach($dir in @($base,$PSScriptRoot,(Join-Path $base 'artifacts'),$folder)){
    if((Get-Item -LiteralPath $dir).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Unexpected directory link'}
}
if($Action -eq 'Stage250' -and !$PSCmdlet.ShouldProcess('8E9A / next boot','Register and test exact cleanup, then stage 250 W MAX once')){return}
$stamp=(Get-Date -Format 'yyyyMMdd-HHmmss-fff')+'-'+$PID
$file=Join-Path $folder ('max250-'+$Action+'-'+$stamp+'.json')
$log=[IO.File]::Open($file,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
$lease=$null
$entered=$false
$r=[ordered]@{Start=(Get-Date).ToString('o');Action=$Action;Attempted=$false;Verified=$false;Rebooted=$false;Error=$null}
function Save-Report {
    $b=[Text.Encoding]::UTF8.GetBytes(($r|ConvertTo-Json -Depth 8))
    $log.Position=0
    $log.Write($b,0,$b.Length)
    $log.SetLength($b.Length)
    $log.Flush($true)
}
try{
    if($Action -eq 'Stage250'){
        $lease=[IO.File]::Open((Join-Path $folder 'max250-stage.lock'),[IO.FileMode]::OpenOrCreate,[IO.FileAccess]::ReadWrite,[IO.FileShare]::None)
    }
    Assert-Files
    $r.Guard200=& (Join-Path $PSScriptRoot 'trial-8e9a-200.ps1') -Action Check
    if($r.Guard200.Configuration -ne 'Absent' -or $r.Guard200.Guard -ne 'Registered' -or !$r.Guard200.RanThisBoot -or
       $r.Guard200.ThisBootTaskResult -ne 0 -or $r.Guard200.BootTime.ToString('yyyyMMddHHmmss') -ne '20270101132117'){
        throw 'Previous boot or 200 W cleanup changed'
    }
    $r.Before=& $guard -Action Check
    if($r.Before.Configuration -ne 'Absent' -or $r.Before.Guard -notin 'Registered','NotInstalled'){throw 'Unexpected guard state'}
    $r.Live=Confirm-Live
    $r.Volume=Get-CimInstance -Namespace 'root\CIMV2\Security\MicrosoftVolumeEncryption' -ClassName Win32_EncryptableVolume -Filter "DriveLetter='$env:SystemDrive'" -Property DriveLetter,ProtectionStatus,ConversionStatus |
        Select-Object DriveLetter,ProtectionStatus,ConversionStatus
    $info=& "$env:SystemRoot\System32\reagentc.exe" /info
    $r.RecoveryLocationPresent=($LASTEXITCODE -eq 0 -and ($info -join ' ') -match 'GLOBALROOT\\device\\harddisk\d+\\partition\d+\\Recovery\\WindowsRE')
    $disks=@(Get-PhysicalDisk)
    $r.DiskHealthy=($disks.Count -gt 0 -and @($disks | Where-Object HealthStatus -ne 'Healthy').Count -eq 0)
    if(!$r.DiskHealthy -or !$r.RecoveryLocationPresent -or $null -eq $r.Volume -or
       $r.Volume.ProtectionStatus -ne 0 -or $r.Volume.ConversionStatus -ne 0){throw 'Recovery status changed'}
    $r.Backup=[ordered]@{Slot=$slot;Field=$field;Present=$false;Config='Absent';VerifiedImage=$r.Live.ImageSha256;Driver=$r.Live.Driver}
    Save-Report
    if($Action -eq 'Stage250'){
        if($r.Before.Guard -eq 'NotInstalled'){
            $r.Install=& $guard -Action Arm -ProjectRoot $base -Confirm:$false
        }
        $g=& $guard -Action Check
        if($g.Guard -ne 'Registered' -or $g.Configuration -ne 'Absent'){throw 'Guard registration not verified'}
        $script:priorRun=(Get-ScheduledTaskInfo -TaskName $taskName -TaskPath '\').LastRunTime
        $script:checkFrom=(Get-Date).AddSeconds(-1)
        Start-ScheduledTask -TaskName $taskName -TaskPath '\'
        $deadline=(Get-Date).AddSeconds(25)
        do{
            Start-Sleep -Milliseconds 600
            $last=Get-ScheduledTaskInfo -TaskName $taskName -TaskPath '\'
            $task=Get-ScheduledTask -TaskName $taskName -TaskPath '\'
        }while(($last.LastRunTime -lt $script:checkFrom -or $last.LastRunTime -le $script:priorRun -or $task.State -ne 'Ready') -and (Get-Date) -lt $deadline)
        $r.Trial=Confirm-Recovery 'Absent'
        Save-Report
        Assert-Files
        $r.FinalCheck=Confirm-Live
        $r.Checked=Confirm-Recovery 'Absent'
        $next=[byte[]]::new(14)
        [BitConverter]::GetBytes([int]359222).CopyTo($next,5)
        $next[9]=4
        [BitConverter]::GetBytes([int]250000).CopyTo($next,10)
        if([BitConverter]::ToString($next) -cne $expected){throw 'Target mismatch'}
        $r.WritePending=$true
        Save-Report
        $key=[Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($slot,$true)
        if(!$key){throw 'Cannot open driver slot'}
        try{
            Assert-Slot $key $false
            $r.Attempted=$true
            $entered=$true
            $key.SetValue($field,$next,[Microsoft.Win32.RegistryValueKind]::Binary)
            $key.Flush()
            Assert-Slot $key $true
        }finally{$key.Dispose()}
        $r.After=Confirm-Recovery 'Exact250'
        $r.LiveAfter=Confirm-Live
        $r.Verified=$true
        $r.WritePending=$false
    }
    $r.End=(Get-Date).ToString('o')
    Save-Report
}catch{
    $r.Error=$_.Exception.Message
    $r.Verified=$false
    if($entered){
        try{
            if((Get-FileHash -LiteralPath $guard).Hash -ne $files['tools\recover-8e9a-250.ps1']){throw 'Guard changed'}
            $r.FailureRecovery=& $guard -Action Restore250 -Confirm:$false
            $r.FailureCheck=& $guard -Action Check
            if($r.FailureCheck.Configuration -ne 'Absent'){throw 'Override still present'}
            $r.WritePending=$false
        }catch{$r.FailureRecovery='Unverified. Do not reboot.'}
    }
    $r.End=(Get-Date).ToString('o')
    Save-Report
    throw
}finally{
    $log.Dispose()
    if($null -ne $lease){$lease.Dispose()}
}
[pscustomobject]$r
