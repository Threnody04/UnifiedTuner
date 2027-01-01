#Requires -Version 5.1
# Defaults to read-only. Does not stage a limit, restart a device or reboot Windows.
[CmdletBinding(SupportsShouldProcess=$true)]
param(
    [ValidateSet('Check','SelfTest','Arm','Restore250','Disarm')][string]$Action='Check',
    [string]$ProjectRoot
)
throw 'Published research snapshot. The private machine binding is redacted. Do not use for recovery.'
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if(![Environment]::Is64BitProcess){throw 'Use x64 PowerShell.'}
$name='Nvpwr-8E9A-250W-Recovery-v1'
$exe=Join-Path ([Environment]::SystemDirectory) 'WindowsPowerShell\v1.0\powershell.exe'

# Self-contained task body. No executable or script is loaded from user-writable locations.
$recover={
    param($Root,[bool]$Apply)
    $ErrorActionPreference='Stop'
    Set-StrictMode -Version Latest
    $slot='{4d36e968-e325-11ce-bfc1-08002be10318}\0002'
    $hw='PCI\VEN_10DE&DEV_2C58&SUBSYS_8E9A103C'
    $id=$hw+'&REV_A1\REDACTED_LOCAL_DEVICE'
    $path='SYSTEM\CurrentControlSet\Control\Class\'+$slot
    $field='romOverride00'
    function AssertDevice {
        $board=$Root.OpenSubKey('HARDWARE\DESCRIPTION\System\BIOS',$false)
        if(!$board){throw 'No board'}
        try{
            if($board.GetValue('BaseBoardProduct') -ne '8E9A' -or $board.GetValue('BIOSVersion') -ne 'F.06'){throw 'Board mismatch'}
        }finally{$board.Dispose()}
        $dev=$Root.OpenSubKey(('SYSTEM\CurrentControlSet\Enum\'+$id),$false)
        if(!$dev){throw 'No PnP mapping'}
        try{
            if($dev.GetValue('Driver') -ne $slot -or $dev.GetValue('Service') -ne 'nvlddmkm'){throw 'Adapter mismatch'}
        }finally{$dev.Dispose()}
    }
    function GetState($k){
        if($k.GetValue('MatchingDeviceId') -ne $hw -or $k.GetValue('ProviderName') -ne 'NVIDIA' -or
            $k.GetValue('DriverVersion') -ne '32.0.16.2147'){throw 'Driver mismatch'}
        $keys=@($k.GetValueNames() | Where-Object {$_ -like 'romOverride*' -or $_ -eq 'vbios'})
        if(!$keys.Count){return 'Absent'}
        if($keys.Count -ne 1 -or $keys[0] -ne $field -or
            $k.GetValueKind($field) -ne [Microsoft.Win32.RegistryValueKind]::Binary){throw 'Foreign configuration'}
        $hex=[BitConverter]::ToString($k.GetValue($field))
        if($hex -ceq '00-00-00-00-00-36-7B-05-00-04-90-D0-03-00'){return 'Exact250'}
        if($hex -ceq '00-00-00-00-00-36-7B-05-00-04-20-BF-02-00'){return 'Existing180'}
        throw 'Unknown override'
    }
    AssertDevice
    $key=$Root.OpenSubKey($path,$false)
    if(!$key){throw 'Driver unavailable'}
    try{$state=GetState $key}finally{$key.Dispose()}
    if(!$Apply -or $state -ne 'Exact250'){return $state}
    $key=$Root.OpenSubKey($path,$true)
    if(!$key){throw 'No write access'}
    try{
        AssertDevice
        if((GetState $key) -ne 'Exact250'){throw 'Configuration changed'}
        $key.DeleteValue($field,$true)
        $key.Flush()
    }finally{$key.Dispose()}
    AssertDevice
    $key=$Root.OpenSubKey($path,$false)
    if(!$key){throw 'Cannot verify'}
    try{if((GetState $key) -ne 'Absent'){throw 'Removal unverified'}}finally{$key.Dispose()}
    return 'Cleared250'
}
$payload='try { $s=& {'+$recover.ToString()+'} ([Microsoft.Win32.Registry]::LocalMachine) $true; if($s -eq ''Absent''){exit 10}; if($s -eq ''Cleared250''){exit 0}; exit 18 }catch{exit 20}'
$payload=$payload.Replace([string][char]13,'').Replace([string][char]10,[Environment]::NewLine)
$arguments='-NoLogo -NoProfile -NonInteractive -Command "'+$payload+'"'
if($payload.Contains('"') -or $arguments.Length -gt 7500){throw 'Unexpected command format'}
function TestBootConditions([xml]$Xml){
    $triggers=$Xml.SelectNodes("/*[local-name()='Task']/*[local-name()='Triggers']/*")
    if($triggers.Count -ne 1 -or $triggers[0].LocalName -ne 'BootTrigger'){return $false}
    foreach($node in $triggers[0].ChildNodes){
        if($node.LocalName -eq 'Enabled' -and $node.InnerText -eq 'true'){continue}
        if($node.LocalName -eq 'Delay' -and $node.InnerText -eq 'PT0S'){continue}
        return $false
    }
    foreach($node in $Xml.SelectNodes("/*[local-name()='Task']/*[local-name()='Settings']/*")){
        if($node.LocalName -in @('RunOnlyIfIdle','RunOnlyIfNetworkAvailable','DisallowStartIfOnBatteries',
            'StopIfGoingOnBatteries','WakeToRun') -and $node.InnerText -ne 'false'){return $false}
        if($node.LocalName -eq 'Enabled' -and $node.InnerText -ne 'true'){return $false}
    }
    return $true
}
function TestRunTime($Started,$Run){
    return ($null -ne $Started -and $null -ne $Run -and $Run -ge $Started -and $Run -le [datetime]::Now)
}
if($Action -eq 'SelfTest'){
    $fixture='<Task xmlns="http://schemas.microsoft.com/windows/2004/02/mit/task"><Triggers><BootTrigger><Enabled>true</Enabled></BootTrigger></Triggers><Settings></Settings></Task>'
    if(!(TestBootConditions $fixture)){throw 'Valid trigger rejected'}
    foreach($field in 'StartBoundary','EndBoundary','Delay','Repetition'){
        if(TestBootConditions ($fixture.Replace('</BootTrigger>',"<$field>PT1M</$field></BootTrigger>"))){throw "Invalid trigger: $field"}
    }
    foreach($field in 'RunOnlyIfIdle','RunOnlyIfNetworkAvailable','StopIfGoingOnBatteries'){
        if(TestBootConditions ($fixture.Replace('</Settings>',"<$field>true</$field></Settings>"))){throw "Invalid condition: $field"}
    }
    $time=[datetime]::Now.AddMinutes(-5)
    if((TestRunTime $time ($time.AddDays(-1))) -or !(TestRunTime $time ($time.AddSeconds(15)))){throw 'Stale result'}
    $null=[scriptblock]::Create($payload)
    $n='romOverride00'
    $mock=[pscustomobject]@{Items=@{BaseBoardProduct='8E9A';BIOSVersion='F.06';ProviderName='NVIDIA'
        MatchingDeviceId='PCI\VEN_10DE&DEV_2C58&SUBSYS_8E9A103C';DriverVersion='32.0.16.2147'
        Driver='{4d36e968-e325-11ce-bfc1-08002be10318}\0002';Service='nvlddmkm'}
        Kind=3;Deletes=0;Mode='Normal'}
    $mock|Add-Member ScriptMethod OpenSubKey {param($Path,$Write)
        if($Write -and $this.Mode -eq 'Drift'){$this.Items.romOverride00[10]=0}
        if($Write -and $this.Mode -eq 'Denied'){return $null}
        return $this
    }
    $mock|Add-Member ScriptMethod Dispose {}
    $mock|Add-Member ScriptMethod Flush {}
    $mock|Add-Member ScriptMethod GetValueNames {$this.Items.Keys}
    $mock|Add-Member ScriptMethod GetValueKind {param($Name) $this.Kind}
    $mock|Add-Member ScriptMethod GetValue {param($Name) $this.Items[$Name]}
    $mock|Add-Member ScriptMethod DeleteValue {param($Name,$Required)
        if($Name -ne 'romOverride00' -or !$Required){throw 'Wrong field'}
        $this.Deletes++
        if($this.Mode -ne 'Sticky'){$this.Items.Remove($Name)}
    }
    function AssertRefusal($Reason){
        try{$null=& $recover $mock $true;throw 'Unexpected success'}
        catch{if($_.Exception.Message -ne $Reason){throw}}
    }
    $value=[byte[]]::new(14)
    [BitConverter]::GetBytes(359222).CopyTo($value,5)
    $value[9]=4
    [BitConverter]::GetBytes(250000).CopyTo($value,10)
    if((& $recover $mock $true) -ne 'Absent'){throw 'Missing key'}
    $mock.Items[$n]=$value.Clone()
    [BitConverter]::GetBytes(180000).CopyTo($mock.Items[$n],10)
    if((& $recover $mock $true) -ne 'Existing180'){throw '180 W changed'}
    [BitConverter]::GetBytes(200000).CopyTo($mock.Items[$n],10)
    AssertRefusal 'Unknown override'
    $mock.Items[$n]=$value.Clone()
    if((& $recover $mock $false) -ne 'Exact250'){throw 'Read-only check'}
    $mock.Kind=1
    AssertRefusal 'Foreign configuration'
    $mock.Kind=3
    foreach($key in 'vbios','romOverride01'){
        $mock.Items[$key]=1
        AssertRefusal 'Foreign configuration'
        $mock.Items.Remove($key)
    }
    foreach($key in 'DriverVersion','Driver','BIOSVersion'){
        $old=$mock.Items[$key]
        $mock.Items[$key]='wrong'
        $why=@{DriverVersion='Driver mismatch';Driver='Adapter mismatch';BIOSVersion='Board mismatch'}
        AssertRefusal $why[$key]
        $mock.Items[$key]=$old
    }
    $mock.Mode='Denied'
    AssertRefusal 'No write access'
    $mock.Mode='Drift'
    AssertRefusal 'Unknown override'
    if($mock.Deletes){throw 'Unexpected deletion'}
    $mock.Items[$n]=$value.Clone()
    $mock.Mode='Sticky'
    AssertRefusal 'Removal unverified'
    $mock.Mode='Normal'
    if((& $recover $mock $true) -ne 'Cleared250' -or (& $recover $mock $true) -ne 'Absent' -or
        $mock.Deletes -ne 2 -or !$mock.Items.ContainsKey('Service')){throw 'Recovery or idempotence'}
    'Offline recovery tests passed. No system calls to Task Scheduler or the registry.'
    return
}
$root=[Microsoft.Win32.Registry]::LocalMachine
$current=& $recover $root $false
if($Action -eq 'Restore250'){
    if($current -ne 'Exact250'){return $current}
    if($PSCmdlet.ShouldProcess('Exact 250 W MAX only','Remove override and verify absence')){
        & $recover $root $true
    }
    return
}
function GetGuard {
    $tasks=@(Get-ScheduledTask -TaskPath '\' -ErrorAction Stop | Where-Object TaskName -eq $name)
    if(!$tasks.Count){
        # Filtering can hide a SYSTEM-owned task. Confirm absence by exact lookup.
        $scheduler=New-Object -ComObject Schedule.Service
        $scheduler.Connect()
        try{
            $null=$scheduler.GetFolder('\').GetTask($name)
            return 'Unavailable'
        }catch{
            $err=$_.Exception
            while($null -ne $err.InnerException){$err=$err.InnerException}
            if($err.HResult -eq -2147024894){return 'NotInstalled'} # ERROR_FILE_NOT_FOUND
            return 'Unavailable'
        }
    }
    $t=$tasks[0]
    if($tasks.Count -ne 1 -or $t.Actions.Count -ne 1 -or $t.Actions[0].Execute -ne $exe -or
        $t.Actions[0].Arguments.Replace([string][char]13,'') -cne $arguments.Replace([string][char]13,'') -or
        $t.Principal.UserId -notin @('SYSTEM','S-1-5-18','NT AUTHORITY\SYSTEM') -or
        $t.Triggers.Count -ne 1 -or $t.Triggers[0].CimClass.CimClassName -ne 'MSFT_TaskBootTrigger'){return 'Conflict'}
    if(!$t.Settings.Enabled -or !$t.Triggers[0].Enabled -or $t.Settings.DisallowStartIfOnBatteries -or
        $t.Settings.StopIfGoingOnBatteries){return 'Inactive'}
    if(!(TestBootConditions (Export-ScheduledTask -TaskName $name -TaskPath '\'))){return 'Inactive'}
    return 'Registered'
}
if($Action -eq 'Check'){
    $status='Unavailable'
    $last=$null
    $ran=$null
    $boot=$null
    $fresh=$false
    try{
        $status=GetGuard
        if($status -eq 'Registered'){
            $info=Get-ScheduledTaskInfo -TaskPath '\' -TaskName $name
            $ran=$info.LastRunTime
            $boot=(Get-CimInstance Win32_OperatingSystem -Property LastBootUpTime).LastBootUpTime
            $fresh=TestRunTime $boot $ran
            if($fresh){$last=$info.LastTaskResult}
        }
    }catch{$status='Unavailable'}
    [pscustomobject]@{Configuration=$current;Guard=$status;BootTime=$boot;LastRunTime=$ran
        RanThisBoot=$fresh;ThisBootTaskResult=$last;LiveLimitVerified=$false}
    return
}
if($PSVersionTable.PSEdition -ne 'Desktop'){throw 'Use x64 Windows PowerShell 5.1 for task management'}
$guard=GetGuard
if($Action -eq 'Disarm'){
    if($current -eq 'Exact250' -or $guard -notin @('Registered','Inactive')){throw 'Cannot remove this guard'}
    if($PSCmdlet.ShouldProcess($name,'Remove matching recovery task')){
        if((& $recover $root $false) -eq 'Exact250' -or (GetGuard) -ne $guard){throw 'State changed'}
        Unregister-ScheduledTask -TaskPath '\' -TaskName $name -Confirm:$false
        if((GetGuard) -ne 'NotInstalled'){throw 'Removal unverified'}
        'NotInstalled'
    }
    return
}
if($Action -ne 'Arm' -or $guard -ne 'NotInstalled' -or $current -ne 'Absent'){throw 'Expected absent override and no existing task'}
if(!$ProjectRoot){$ProjectRoot=Split-Path -Parent $PSScriptRoot}
$backup=Join-Path $ProjectRoot 'artifacts\telemetry\before-180-checked-20270101-023649.json'
# Windows PowerShell 5.1 propagates -WhatIf to Get-FileHash's pipeline.
# Compute the digest directly so the read-only check also runs during preview.
$sha=[Security.Cryptography.SHA256]::Create()
try{$fingerprint=[BitConverter]::ToString($sha.ComputeHash([IO.File]::ReadAllBytes($backup))).Replace('-','')}
finally{$sha.Dispose()}
if($fingerprint -ne '4A65765E3741D1B4D922AFE876E3FCDA1B52F1CC88BD8A0BBD2F8AFDE6DD8D6C'){
    throw 'Original absence backup missing or changed'
}
if($PSCmdlet.ShouldProcess($name,'Register boot recovery for exact 250 W only')){
    $a=New-ScheduledTaskAction -Execute $exe -Argument $arguments
    $t=New-ScheduledTaskTrigger -AtStartup
    $p=New-ScheduledTaskPrincipal -UserId 'SYSTEM' -LogonType ServiceAccount -RunLevel Highest
    $s=New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit (New-TimeSpan -Minutes 2) -MultipleInstances IgnoreNew
    if((& $recover $root $false) -ne 'Absent'){throw 'Configuration changed'}
    $null=Register-ScheduledTask -TaskPath '\' -TaskName $name -Action $a -Trigger $t -Principal $p -Settings $s -Description 'Remove only the exact 8E9A 250 W trial at Windows startup. No reboot.'
    if((GetGuard) -ne 'Registered'){throw 'Task may exist. Verification failed. Do not stage.'}
    'Registered. This does not prove boot execution. No power setting was changed.'
}
