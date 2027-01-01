#Requires -Version 5.1
# Live readback only. No setter, no registry writes, no firmware files created.
[CmdletBinding()]param()
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if(![Environment]::Is64BitProcess){throw 'x64 required'}
function Digest([byte[]]$bytes) {
    $hash=[Security.Cryptography.SHA256]::Create()
    try{[BitConverter]::ToString($hash.ComputeHash($bytes)).Replace('-','')}finally{$hash.Dispose()}
}
foreach($pair in @(
    @('test-8e9a-requests.ps1','C6C97AFE65538F642D7F98620D918D014DE8612399CAFD91B32542F6146D7B0C'),
    @('test-8e9a-pcf.ps1','CC60DB09C18D626BD17D979E4A5F374CC54F4A83E93A6CD52A634D8F52A0B3D2')
)){
    if((Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $pair[0])).Hash -ne $pair[1]){throw 'Reader changed'}
}
$reader=Join-Path $PSScriptRoot 'test-8e9a-requests.ps1'
$before=& $reader
# Same read-only NVAPI image interface as the frozen 180 W recovery script.
if(!('OmenImage.ReadOnly' -as [type])){
    Add-Type -TypeDefinition @"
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
"@
}
$image=[OmenImage.ReadOnly]::Read()
$sha=Digest $image
if($image.Length -ne 493824 -or (Digest ([OmenImage.ReadOnly]::Read())) -ne $sha){throw 'Running image unstable'}
$loaded=[BitConverter]::ToUInt32($image,359222)
if($loaded -notin 175000,180000,200000,250000){throw 'Unknown MAX'}
# Compare all remaining bytes to the known production 175 W image, in memory only.
[BitConverter]::GetBytes([int]175000).CopyTo($image,359222)
if((Digest $image) -ne '4C689B6C1AC8B5A669B7EFD087C893E12DDEF30FBED07465E7D6DD86D581E9D4'){throw 'Image differs outside MAX'}
$after=& $reader
foreach($r in @($before,$after)){
    if($r.Driver -ne '621.47' -or $r.BoardRangeStatus -ne 0 -or $r.BoardRange.MaxMw -ne $loaded -or
        $r.BoardRange.MinMw -ne 5000 -or $r.BoardRange.DefaultMw -ne 95000 -or
        ([decimal]$r.MaxW)*1000 -ne $loaded){throw 'Board / NVML / image disagreement'}
}
$rows=@(& (Join-Path $PSScriptRoot 'measure-8e9a-links.ps1') -Samples 5)
if($rows.Count -ne 5){throw 'Missing baseline samples'}
$baseline=$true
foreach($sample in $rows){
    if(([decimal]$sample.MaxW)*1000 -ne $loaded -or ([decimal]$sample.BeforeW) -ne 175 -or
       $sample.AfterW -ne 175 -or $sample.PCFmW -ne 175000 -or $sample.F7mW -ne 175000 -or
       $sample.MinmW -ne 145000 -or $sample.DefaultmW -ne 150000 -or $sample.TPPmW -ne 315000 -or !$sample.Boost){
        $baseline=$false
    }
}
[pscustomobject]@{
    Captured=(Get-Date).ToString('o');Driver=$after.Driver;TargetW=250;LoadedMaxW=($loaded/1000)
    ImageSha256=$sha;MaxAllowsTarget=($loaded -eq 250000);Baseline175=$baseline
    Attempted=$false;Runtime250Verified=$false;Sustained250Verified=$false;Rows=$rows
}
