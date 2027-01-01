#Requires -Version 5.1
# One machine, one Windows-side trial. No firmware writes, CURRENT calls or restarts.
# Check is read-only. See docs/8E9A-180.zh-CN.md for scope and recovery.
[CmdletBinding(SupportsShouldProcess=$true)]
param([ValidateSet('Check','Stage180','Undo180','SelfTest')][string]$Action='Check')
throw 'Published research snapshot. Private device binding removed. Do not use for recovery.'
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if (![Environment]::Is64BitProcess) {throw 'Use x64 Windows PowerShell.'}
$slot='{4d36e968-e325-11ce-bfc1-08002be10318}\0002'
$keyPath='SYSTEM\CurrentControlSet\Control\Class\'+$slot
$hardware='PCI\VEN_10DE&DEV_2C58&SUBSYS_8E9A103C'
$version='32.0.16.2147'
$valueName='romOverride00'
$stockHash='4C689B6C1AC8B5A669B7EFD087C893E12DDEF30FBED07465E7D6DD86D581E9D4'
$trialHash='69A593E94AE7F43BF0C279185E4A7FF4B73815AC769D0A6F895F95136C7B6B9F'
# Exact layout of the reviewed active image. The only change is the board MAX dword.
$maxAt=359222
$trial=[byte[]]::new(14)
[BitConverter]::GetBytes([int]$maxAt).CopyTo($trial,5)
$trial[9]=4
[BitConverter]::GetBytes([int]180000).CopyTo($trial,10)
function Get-OmenImageHash([byte[]]$Data){
    $sha=[Security.Cryptography.SHA256]::Create()
    try{[BitConverter]::ToString($sha.ComputeHash($Data)).Replace('-','')}
    finally{$sha.Dispose()}
}
$pnpDigest='REDACTED_LOCAL_DEVICE'
function Assert-OmenBinding {
    $parent=$reg.OpenSubKey(('SYSTEM\CurrentControlSet\Enum\'+$hardware+'&REV_A1'),$false)
    if(!$parent){throw 'Original device unavailable'}
    $found=0
    try {
        foreach($instance in $parent.GetSubKeyNames()){
            $id=$hardware+'&REV_A1\'+$instance
            if((Get-OmenImageHash ([Text.Encoding]::UTF8.GetBytes($id.ToUpperInvariant()))) -ne $pnpDigest){continue}
            $dev=$parent.OpenSubKey($instance,$false)
            if(!$dev){throw 'Device mapping unavailable'}
            try{if($dev.GetValue('Driver') -eq $slot -and $dev.GetValue('Service') -eq 'nvlddmkm'){$found++}}
            finally{$dev.Dispose()}
        }
    } finally {$parent.Dispose()}
    if($found -ne 1){throw 'Original device binding changed; do not modify this slot.'}
}
function Get-OmenTrialState($Key){
    if($Key.GetValue('MatchingDeviceId') -ne $hardware -or $Key.GetValue('ProviderName') -ne 'NVIDIA' -or
        $Key.GetValue('DriverVersion') -ne $version){throw 'Driver key identity changed.'}
    $names=@($Key.GetValueNames() | Where-Object {$_ -like 'romOverride*' -or $_ -eq 'vbios'})
    if(!$names.Count){return 'Absent'}
    if($names.Count -ne 1 -or $names[0] -ne $valueName -or
        $Key.GetValueKind($valueName) -ne [Microsoft.Win32.RegistryValueKind]::Binary){return 'Conflict'}
    if([BitConverter]::ToString($Key.GetValue($valueName)) -ceq [BitConverter]::ToString($trial)){return 'Staged180'}
    return 'Conflict'
}
function Assert-OmenStockImage([byte[]]$Image){
    if($Image.Length -ne 493824 -or (Get-OmenImageHash $Image) -ne $stockHash -or
       [BitConverter]::ToUInt32($Image,$maxAt) -ne 175000){throw 'Unexpected active image or stock limit.'}
    $copy=$Image.Clone()
    [Array]::Copy($trial,10,$copy,[BitConverter]::ToInt32($trial,5),[int]$trial[9])
    if((Get-OmenImageHash $copy) -ne $trialHash){throw 'Unexpected simulated image.'}
}
if($Action -eq 'SelfTest'){
    $rom=[IO.File]::ReadAllBytes((Join-Path $PSScriptRoot '..\references\8E9A\RTX5090_98.03.84.00.26.rom'))
    if((Get-OmenImageHash $rom) -ne 'E14EE054DCA417B46F5152A46FDEF10CA1EAAFBE7CDA1E4CDCCF8BC780CADA02'){throw 'Unexpected ROM'}
    $live=[byte[]]::new(493824)
    [Array]::Copy($rom,220160,$live,0,$live.Length)
    Assert-OmenStockImage $live
    if([BitConverter]::ToUInt32($live,$maxAt) -ne 175000){throw 'Source changed'}
    $live[0]=0
    try{Assert-OmenStockImage $live;throw 'Changed image accepted'}catch{if($_.Exception.Message -notlike 'Unexpected active*'){throw}}
    $mock=[pscustomobject]@{Items=@{MatchingDeviceId=$hardware;ProviderName='NVIDIA';DriverVersion=$version}}
    $mock|Add-Member ScriptMethod GetValue {param($Name) $this.Items[$Name]}
    $mock|Add-Member ScriptMethod GetValueNames {$this.Items.Keys}
    $mock|Add-Member ScriptMethod GetValueKind {param($Name) [Microsoft.Win32.RegistryValueKind]::Binary}
    if((Get-OmenTrialState $mock) -ne 'Absent'){throw 'Absent state error'}
    $mock.Items[$valueName]=$trial.Clone()
    if((Get-OmenTrialState $mock) -ne 'Staged180'){throw 'Trial state error'}
    $mock.Items.vbios=1
    if((Get-OmenTrialState $mock) -ne 'Conflict'){throw 'Additional setting ignored'}
    $mock.Items.Remove('vbios')
    $mock.Items[$valueName][10]=0
    if((Get-OmenTrialState $mock) -ne 'Conflict'){throw 'Foreign value accepted'}
    'Offline fixed-target and ownership tests passed.'
    return
}
$reg=[Microsoft.Win32.Registry]::LocalMachine
$bios=Get-ItemProperty -LiteralPath 'HKLM:\HARDWARE\DESCRIPTION\System\BIOS'
if($bios.BaseBoardProduct -ne '8E9A' -or $bios.BIOSVersion -ne 'F.06'){throw 'Unexpected board or firmware'}
Assert-OmenBinding
$check=$reg.OpenSubKey($keyPath,$false)
if(!$check){throw 'Missing NVIDIA device key.'}
try{$state=Get-OmenTrialState $check}finally{$check.Dispose()}
if($state -eq 'Conflict'){throw 'An unrelated configuration is present. No change made.'}
# Undo must work even if GPU initialization or WMI fails. Only remove this exact value.
if($Action -ne 'Undo180'){
    $card=@(Get-CimInstance -ClassName Win32_VideoController | Where-Object {$_.PNPDeviceID -like ($hardware+'&REV_A1\*')})
    if($card.Count -ne 1 -or $card[0].ConfigManagerErrorCode -ne 0 -or $card[0].DriverVersion -ne $version -or
       $card[0].Name -ne 'NVIDIA GeForce RTX 5090 Laptop GPU'){throw 'Active NVIDIA adapter mismatch.'}
    if((Get-OmenImageHash ([Text.Encoding]::UTF8.GetBytes($card[0].PNPDeviceID.ToUpperInvariant()))) -ne $pnpDigest){
        throw 'Active PnP instance mismatch.'
    }
    $device=Get-ItemProperty -LiteralPath ('HKLM:\SYSTEM\CurrentControlSet\Enum\'+$card[0].PNPDeviceID)
    if($device.Driver -ne $slot -or $device.Service -ne 'nvlddmkm'){throw 'Active driver slot changed.'}
    if(!('OmenImage.ReadOnly' -as [type])){
        Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
[assembly: DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
namespace OmenImage {
    public static class ReadOnly {
        [DllImport("nvapi64.dll",EntryPoint="nvapi_QueryInterface",ExactSpelling=true,CallingConvention=CallingConvention.Cdecl)]
        static extern IntPtr Api(uint id);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate int Session();
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate int EnumGpu(IntPtr list,out int count);
        static T Required<T>(uint id) where T:class {
            var p=Api(id);
            if(p==IntPtr.Zero) throw new NotSupportedException(typeof(T).Name);
            return Marshal.GetDelegateForFunctionPointer(p,typeof(T)) as T;
        }
        static void Check(int rc) {
            if(rc!=0) throw new InvalidOperationException("NVAPI image query failed, rc="+rc);
        }
        [StructLayout(LayoutKind.Sequential)]
        struct Image { public uint Version, Length; public IntPtr Buffer; }
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate int QueryImage(IntPtr gpu,ref Image data);
        public static byte[] Read() {
            var end=Required<Session>(0xD22BDD7E);
            Check(Required<Session>(0x0150E828)());
            try {
                var list=Marshal.AllocHGlobal(IntPtr.Size*64);
                try {
                    int count;
                    Check(Required<EnumGpu>(0xE5AC921F)(list,out count));
                    if(count!=1 || Marshal.ReadIntPtr(list)==IntPtr.Zero) throw new InvalidOperationException("Expected one GPU");
                    byte[] bytes=new byte[0xFA000];
                    var h=GCHandle.Alloc(bytes,GCHandleType.Pinned);
                    try {
                        var image=new Image{Version=0x20010, Length=(uint)bytes.Length, Buffer=h.AddrOfPinnedObject()};
                        Check(Required<QueryImage>(0xFC13EE11)(Marshal.ReadIntPtr(list),ref image));
                        if(image.Length==0 || image.Length>=bytes.Length || image.Version!=0x20010)
                            throw new InvalidOperationException("Unexpected or truncated image size: "+image.Length);
                        var data=new byte[image.Length];
                        Array.Copy(bytes,data,data.Length);
                        return data;
                    } finally {h.Free();}
                } finally {Marshal.FreeHGlobal(list);}
            } finally {Check(end());}
        }
    }
}
'@
    }
    $img=[OmenImage.ReadOnly]::Read()
    $sha=Get-OmenImageHash $img
    if($sha -ne (Get-OmenImageHash ([OmenImage.ReadOnly]::Read()))){throw 'Running images differ.'}
    $live=if($sha -eq $stockHash){'Stock175'}elseif($sha -eq $trialHash){'ExactTrial180'}else{'Unrecognized'}
    if($Action -eq 'Check'){
        [pscustomobject]@{Configuration=$state;RunningImage=$live;ImageSha256=$sha;DeviceStatus=$card[0].ConfigManagerErrorCode
            Key=$keyPath;ValueName=$valueName;DriverVersion=$version;PnpIdDigest=$pnpDigest;TrialFingerprint=Get-OmenImageHash $trial}
        return
    }
    if($state -ne 'Absent'){throw 'A setting already exists.'}
    Assert-OmenStockImage $img
    $smi=@(& "$env:SystemRoot\System32\nvidia-smi.exe" '--query-gpu=pci.device_id,pci.sub_device_id,driver_version,vbios_version,power.max_limit' '--format=csv,noheader,nounits')
    if($LASTEXITCODE -or $smi.Count -ne 1 -or $smi[0] -notmatch '^0x2C5810DE,\s*0x8E9A103C,\s*621\.47,\s*98\.03\.84\.00\.26,\s*175(\.0+)?$'){
        throw 'Expected stock public MAX and exact NVIDIA device/driver.'
    }
} elseif($state -ne 'Staged180'){throw 'No matching 180 W trial to remove.'}

if(!$PSCmdlet.ShouldProcess("HKLM\$keyPath\$valueName",$Action)){return}
Assert-OmenBinding
if($Action -eq 'Stage180'){
    $now=@(Get-CimInstance -ClassName Win32_VideoController | Where-Object {$_.PNPDeviceID -eq $card[0].PNPDeviceID})
    if($now.Count -ne 1 -or $now[0].ConfigManagerErrorCode -ne 0 -or $now[0].DriverVersion -ne $version){
        throw 'Active adapter changed before staging.'
    }
    if((Get-OmenImageHash ([Text.Encoding]::UTF8.GetBytes($now[0].PNPDeviceID.ToUpperInvariant()))) -ne $pnpDigest){
        throw 'Active PnP instance changed before staging.'
    }
    Assert-OmenStockImage ([OmenImage.ReadOnly]::Read())
}
$key=$reg.OpenSubKey($keyPath,$true)
if(!$key){throw 'Driver key unavailable for writing.'}
try{
    if((Get-OmenTrialState $key) -ne $state){throw 'Configuration changed. No action.'}
    if($Action -eq 'Stage180'){
        $key.SetValue($valueName,$trial,[Microsoft.Win32.RegistryValueKind]::Binary)
        $key.Flush()
        if((Get-OmenTrialState $key) -ne 'Staged180'){throw 'Unexpected registry readback. Inspect before reboot.'}
    }elseif($Action -eq 'Undo180'){
        $key.DeleteValue($valueName,$true)
        $key.Flush()
        if((Get-OmenTrialState $key) -ne 'Absent'){throw 'Removal not verified.'}
    }
    Get-OmenTrialState $key
}catch{
    $reason=$_.Exception.Message
    $observed='Unknown'
    try{
        $again=$reg.OpenSubKey($keyPath,$false)
        if($again){
            try{$observed=Get-OmenTrialState $again}finally{$again.Dispose()}
        }
    }catch{$observed='Unknown'}
    throw "Registry state after error: $observed. A change may persist. Do not retry or reboot before checking. $reason"
}finally{$key.Dispose()}
