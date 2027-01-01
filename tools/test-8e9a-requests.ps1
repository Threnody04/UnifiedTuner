#Requires -Version 5.1
# Read-only for HP 8E9A F.06 / 2C58 / 621.47. See docs/8E9A-requests.zh-CN.md.
[CmdletBinding()]
param([switch]$Json,[switch]$SelfTest,[switch]$CompareRom)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
if (![Environment]::Is64BitProcess) {throw 'Use x64 PowerShell.'}
if (!('OmenPower.ClientReads' -as [type])) {
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
[assembly: DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
namespace OmenPower {
    public class Reply {
        public int? Result;
        public byte[] Data;
    }
    public static class ClientReads {
        [DllImport("nvapi64.dll",EntryPoint="nvapi_QueryInterface",ExactSpelling=true,CallingConvention=CallingConvention.Cdecl)]
        static extern IntPtr Api(uint id);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate int Session();
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate int EnumGpu(IntPtr list,out int count);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate int Get(IntPtr gpu,IntPtr buffer);
        static T Required<T>(uint id) where T:class {
            var p=Api(id);
            if(p==IntPtr.Zero) throw new NotSupportedException(typeof(T).Name);
            return Marshal.GetDelegateForFunctionPointer(p,typeof(T)) as T;
        }
        static void Check(int rc) {
            if(rc!=0) throw new InvalidOperationException("NVAPI session or enumeration failed, rc="+rc);
        }
        static Reply Read(IntPtr gpu,uint id,uint ver,uint mask,uint source) {
            var p=Api(id);
            var r=new Reply {Data=new byte[ver&65535]};
            if(p==IntPtr.Zero) return r;
            var get=(Get)Marshal.GetDelegateForFunctionPointer(p,typeof(Get));
            BitConverter.GetBytes(ver).CopyTo(r.Data,0);
            BitConverter.GetBytes(mask).CopyTo(r.Data,4);
            if(source!=0) BitConverter.GetBytes(source).CopyTo(r.Data,44);
            var pin=GCHandle.Alloc(r.Data,GCHandleType.Pinned);
            try {r.Result=get(gpu,pin.AddrOfPinnedObject());}
            finally {pin.Free();}
            return r;
        }
        public static Reply[] Capture() {
            var end=Required<Session>(0xD22BDD7E);
            Check(Required<Session>(0x0150E828)());
            try {
                IntPtr gpu;
                var list=Marshal.AllocHGlobal(64*IntPtr.Size);
                try {
                    int count;
                    Check(Required<EnumGpu>(0xE5AC921F)(list,out count));
                    if(count!=1) throw new InvalidOperationException("Expected one GPU");
                    gpu=Marshal.ReadIntPtr(list);
                    if(gpu==IntPtr.Zero) throw new InvalidOperationException("Missing GPU");
                } finally {Marshal.FreeHGlobal(list);}
                return new [] {
                    Read(gpu,0x34206D86,0x100B8,0,0),
                    Read(gpu,0x70916171,0x10048,0,0),
                    Read(gpu,0x33AB0353,0x10528,1,0xF7),
                    Read(gpu,0x33AB0353,0x10528,1,0xF8),
                    Read(gpu,0x33AB0353,0x10528,1,0xFE),
                    Read(gpu,0x31B7A4CD,0x106E0,4,0),
                    Read(gpu,0x54924BF5,0x10728,0,0)
                };
            } finally {Check(end());}
        }
    }
}
'@
}
function Read-Word([byte[]]$Bytes,[int]$Offset) { [BitConverter]::ToUInt32($Bytes,$Offset) }
function Test-Layout($Reply,[int]$Version) {
    $Reply.Result -eq 0 -and $Reply.Data.Length -eq ($Version -band 65535) -and (Read-Word $Reply.Data 0) -eq $Version
}
function Get-SourceReading($Reply,[uint32]$Source) {
    $b=$Reply.Data
    $matched=(Test-Layout $Reply 0x10528) -and (Read-Word $b 4) -eq 1 -and (Read-Word $b 44) -eq $Source
    $raw=$null
    $candidate=$null
    if($matched){
        $raw=Read-Word $b 40
        if($raw -gt 0 -and $raw -le 1000000){$candidate=$raw}
    }
    [pscustomobject]@{Source=('0x{0:X2}' -f $Source);Status=$Reply.Result;LayoutMatches=$matched
        Raw=$raw;CandidateMw=$candidate}
}
function Get-PercentRange($Reply) {
    $b=$Reply.Data
    if(!(Test-Layout $Reply 0x100B8) -or $b[4] -ne 1 -or $b[5] -gt 4){return}
    for($i=0;$i -lt $b[5];$i++){
        $o=8+44*$i
        $lo=Read-Word $b ($o+12)
        $def=Read-Word $b ($o+24)
        $hi=Read-Word $b ($o+36)
        if($lo -gt $def -or $def -eq 0 -or $def -gt $hi -or $hi -eq [uint32]::MaxValue){continue}
        [pscustomobject]@{State=Read-Word $b $o;MinPct=$lo/1000;DefaultPct=$def/1000;MaxPct=$hi/1000}
    }
}
function Get-PercentTarget($Reply){
    $b=$Reply.Data
    if(!(Test-Layout $Reply 0x10048)){return}
    $count=Read-Word $b 4
    if($count -gt 4){return}
    for($i=0;$i -lt $count;$i++){
        $o=8+16*$i
        $val=Read-Word $b ($o+8)
        if($val -and $val -ne [uint32]::MaxValue){[pscustomobject]@{State=Read-Word $b $o;TargetPct=$val/1000}}
    }
}
function Get-BoardF7($Reply,[hashtable]$Details=@{}) {
    $b=$Reply.Data
    if(!(Test-Layout $Reply 0x106E0)){return $null}
    $Details.Version=Read-Word $b 0
    $Details.Mask=Read-Word $b 4
    $Details.SupportedMask=Read-Word $b 8
    if(!($Details.Mask -band 4) -or !($Details.SupportedMask -band 4)){return $null}
    $count=Read-Word $b 260
    $Details.EntryCount=$count
    if($count -gt 32){return $null}
    $Details.Sources=@(for($i=0;$i -lt $count;$i++){
        $id=Read-Word $b (264+8*$i)
        $raw=Read-Word $b (268+8*$i)
        $mw=$null
        if($raw -gt 0 -and $raw -le 1000000){$mw=$raw}
        [pscustomobject]@{Source=('0x{0:X2}' -f $id);Raw=$raw;CandidateMw=$mw}
    })
    $matchesF7=@($Details.Sources | Where-Object Source -eq '0xF7' | ForEach-Object {$_.Raw})
    $Details.F7Count=$matchesF7.Count
    if($matchesF7.Count -eq 1 -and $matchesF7[0] -gt 0 -and $matchesF7[0] -le 1000000){return $matchesF7[0]}
    return $null
}
function Get-BoardRange($Reply){
    if(!(Test-Layout $Reply 0x10728) -or !((Read-Word $Reply.Data 4) -band 1)){return $null}
    $lo=Read-Word $Reply.Data 48
    $def=Read-Word $Reply.Data 52
    $hi=Read-Word $Reply.Data 56
    if($lo -lt 1000 -or $lo -gt 100000 -or $def -lt $lo -or $hi -lt $def -or $hi -gt 1000000){return $null}
    return [pscustomobject]@{MinMw=$lo;DefaultMw=$def;MaxMw=$hi}
}
if($SelfTest){
    $r=[pscustomobject]@{Result=0;Data=[byte[]]::new(1320)}
    foreach($pair in @(@(0,0x10528),@(4,1),@(40,175000),@(44,247))){[BitConverter]::GetBytes($pair[1]).CopyTo($r.Data,$pair[0])}
    if((Get-SourceReading $r 247).CandidateMw -ne 175000 -or (Get-SourceReading $r 248).LayoutMatches){throw 'Source mismatch'}
    [BitConverter]::GetBytes([uint32]::MaxValue).CopyTo($r.Data,40)
    if($null -ne (Get-SourceReading $r 247).CandidateMw){throw 'Sentinel accepted'}
    $missing=Get-SourceReading $r 248 | ConvertTo-Json -Compress | ConvertFrom-Json
    if($null -ne $missing.Raw -or $null -ne $missing.CandidateMw){throw 'Missing JSON value'}
    $r.Data=[byte[]]::new(184)
    foreach($pair in @(@(0,0x100B8),@(4,257),@(20,50000),@(32,100000),@(44,110000))){[BitConverter]::GetBytes($pair[1]).CopyTo($r.Data,$pair[0])}
    if((Get-PercentRange $r).MaxPct -ne 110){throw 'Percent conversion'}
    $r.Data[5]=5
    if(@(Get-PercentRange $r).Count){throw 'Invalid count accepted'}
    $r.Data=[byte[]]::new(1760)
    foreach($pair in @(@(0,0x106E0),@(4,4),@(8,4),@(260,1),@(264,247),@(268,175000),@(272,247))){
        [BitConverter]::GetBytes($pair[1]).CopyTo($r.Data,$pair[0])
    }
    if((Get-BoardF7 $r) -ne 175000){throw 'Board F7 missing'}
    $r.Data[260]=2
    if($null -ne (Get-BoardF7 $r)){throw 'Duplicate board source'}
    $r.Data[272]=252
    [BitConverter]::GetBytes([uint32]::MaxValue).CopyTo($r.Data,276)
    [BitConverter]::GetBytes(200000).CopyTo($r.Data,268)
    $info=@{}
    if((Get-BoardF7 $r $info) -ne 200000 -or $info.Sources.Count -ne 2 -or
        $info.Sources[1].Source -ne '0xFC' -or $null -ne $info.Sources[1].CandidateMw){throw 'Board source details'}
    $r.Result=-104
    $r.Data[260]=1
    if($null -ne (Get-BoardF7 $r)){throw 'Failed query accepted'}
    $r.Result=0
    $r.Data=[byte[]]::new(1832)
    foreach($pair in @(@(0,0x10728),@(4,1),@(48,5000),@(52,95000),@(56,175000))){
        [BitConverter]::GetBytes($pair[1]).CopyTo($r.Data,$pair[0])
    }
    if((Get-BoardRange $r).MaxMw -ne 175000){throw 'Board range decode failed'}
    [BitConverter]::GetBytes(200000).CopyTo($r.Data,52)
    if($null -ne (Get-BoardRange $r)){throw 'Invalid board range accepted'}
    'Client power offline tests passed.'
    return
}
$bios=Get-ItemProperty 'HKLM:\HARDWARE\DESCRIPTION\System\BIOS'
$gpu=@(& "$env:SystemRoot\System32\nvidia-smi.exe" '--query-gpu=pci.device_id,pci.sub_device_id,driver_version,vbios_version,power.max_limit,enforced.power.limit' '--format=csv,noheader,nounits')
if($LASTEXITCODE -or $gpu.Count -ne 1){throw 'Expected a single NVIDIA GPU.'}
$f=$gpu[0] -split ',\s*'
if($bios.BaseBoardProduct -ne '8E9A' -or $bios.BIOSVersion -ne 'F.06' -or $f.Count -ne 6 -or
    $f[0] -ne '0x2C5810DE' -or $f[1] -ne '0x8E9A103C' -or $f[2] -ne '621.47' -or $f[3] -ne '98.03.84.00.26'){
    throw 'Unreviewed hardware or driver.'
}
$data=[OmenPower.ClientReads]::Capture()
$valid=$null
$rangeCount=$null
$targetCount=$null
if(Test-Layout $data[0] 0x100B8){$valid=$data[0].Data[4];$rangeCount=$data[0].Data[5]}
if(Test-Layout $data[1] 0x10048){$targetCount=Read-Word $data[1].Data 4}
$boardInfo=@{}
$boardValue=Get-BoardF7 $data[5] $boardInfo
$boardRange=Get-BoardRange $data[6]
$romMatch=$null
$romHash=$null
if($CompareRom){
    $rom=& (Join-Path $PSScriptRoot 'test-8e9a-firmware.ps1') -BiosPackage ''
    if ($rom.Vbios -ne $f[3] -or $rom.Sha256 -ne 'E14EE054DCA417B46F5152A46FDEF10CA1EAAFBE7CDA1E4CDCCF8BC780CADA02') {
        throw 'Unexpected ROM identity'
    }
    $romHash=$rom.Sha256
    if($null -ne $boardRange){
        $romMatch=($rom.MinimumMw -eq $boardRange.MinMw -and $rom.DefaultMw -eq $boardRange.DefaultMw -and $rom.MaximumMw -eq $boardRange.MaxMw)
    }
}
$result=[pscustomobject]@{
    BoardRangeStatus=$data[6].Result;BoardRange=$boardRange;BoardMatchesRom=$romMatch;RomSha256=$romHash
    Timestamp=(Get-Date).ToString('o');Board=$bios.BaseBoardProduct;BIOS=$bios.BIOSVersion
    Device=$f[0];Subsystem=$f[1];Driver=$f[2];Vbios=$f[3];MaxW=$f[4];EnforcedW=$f[5]
    RangeValidByte=$valid;RangeCount=$rangeCount;TargetCount=$targetCount
    RangeStatus=$data[0].Result;PercentRanges=@(Get-PercentRange $data[0])
    TargetStatus=$data[1].Result;PercentTargets=@(Get-PercentTarget $data[1])
    ClientQueries=@(Get-SourceReading $data[2] 247;Get-SourceReading $data[3] 248;Get-SourceReading $data[4] 254)
    BoardStatus=$data[5].Result;BoardDetails=$boardInfo;BoardF7CandidateMw=$boardValue
}
if($Json){$result|ConvertTo-Json -Depth 7}else{$result}
