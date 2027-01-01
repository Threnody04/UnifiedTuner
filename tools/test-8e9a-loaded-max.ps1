#Requires -Version 5.1
# HP 8E9A F.06 / 621.47. Inspect the running MAX separately from the persisted setting.
# Does not use task registration, change any setting, save a ROM or restart a device.
[CmdletBinding()]
param([switch]$SelfTest,[switch]$Json)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if(![Environment]::Is64BitProcess){throw 'Use x64 PowerShell.'}
$states=@{
    '4C689B6C1AC8B5A669B7EFD087C893E12DDEF30FBED07465E7D6DD86D581E9D4'=175
    '69A593E94AE7F43BF0C279185E4A7FF4B73815AC769D0A6F895F95136C7B6B9F'=180
    'CC37B04FB692541C5DFC45B2B8D5C6CDD93B8909372E31B91CBAA6B4D8BA363B'=200
}
function Get-ImageDigest([byte[]]$Data){
    $sha=[Security.Cryptography.SHA256]::Create()
    try{[BitConverter]::ToString($sha.ComputeHash($Data)).Replace('-','')}
    finally{$sha.Dispose()}
}
function Test-LoadedMax([byte[]]$Image,$BoardMw,$PublicW) {
    if($Image.Length -ne 493824){throw 'Image length mismatch'}
    $digest=Get-ImageDigest $Image
    if(!$states.ContainsKey($digest)){throw 'Unexpected running image'}
    $w=$states[$digest]
    if([BitConverter]::ToUInt32($Image,359222) -ne $w*1000 -or $BoardMw -ne $w*1000 -or
        $PublicW -notmatch '^[0-9]+(\.0+)?$' -or [decimal]$PublicW -ne $w){throw 'Image and MAX disagree'}
    [pscustomobject]@{ImageSha256=$digest;LoadedMaxW=$w;TargetW=200;MaxAtTarget=($w -eq 200);SustainedDrawVerified=$false}
}
if($SelfTest){
    # Generate expected image identities in RAM only, from the original user-supplied ROM.
    $rom=[IO.File]::ReadAllBytes((Join-Path $PSScriptRoot '..\references\8E9A\RTX5090_98.03.84.00.26.rom'))
    if((Get-ImageDigest $rom) -ne 'E14EE054DCA417B46F5152A46FDEF10CA1EAAFBE7CDA1E4CDCCF8BC780CADA02'){throw 'Unknown original ROM'}
    $sample=[byte[]]::new(493824)
    [Array]::Copy($rom,220160,$sample,0,$sample.Length)
    foreach($w in 175,180,200){
        if($w -ne 175){[BitConverter]::GetBytes([int]($w*1000)).CopyTo($sample,359222)}
        $x=Test-LoadedMax $sample ($w*1000) "$w.00"
        if($x.LoadedMaxW -ne $w -or $x.MaxAtTarget -ne ($w -eq 200) -or $x.SustainedDrawVerified){throw 'Image classification'}
    }
    try{$null=Test-LoadedMax $sample 180000 '200.00';throw 'Board mismatch missed'}
    catch{if($_.Exception.Message -ne 'Image and MAX disagree'){throw}}
    try{$null=Test-LoadedMax $sample 200000 '180.00';throw 'Public mismatch missed'}
    catch{if($_.Exception.Message -ne 'Image and MAX disagree'){throw}}
    $sample[0]=$sample[0] -bxor 1
    try{$null=Test-LoadedMax $sample 200000 '200.00';throw 'Other change missed'}
    catch{if($_.Exception.Message -ne 'Unexpected running image'){throw}}
    'Offline image and MAX checks passed for 175/180/200 W.'
    return
}
$reader=Join-Path $PSScriptRoot 'test-8e9a-requests.ps1'
$before=& $reader
# Same read-only NVAPI image interface as the frozen 180 W recovery script.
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

$image=[OmenImage.ReadOnly]::Read()
$second=[OmenImage.ReadOnly]::Read()
$after=& $reader
if((Get-ImageDigest $image) -ne (Get-ImageDigest $second)){throw 'Image changed during query'}
foreach($r in $before,$after){
    if($r.BoardRangeStatus -ne 0 -or $null -eq $r.BoardRange -or $r.BoardRange.MinMw -ne 5000 -or
       $r.BoardRange.DefaultMw -ne 95000){throw 'Board data unavailable or changed'}
    $max=Test-LoadedMax $image $r.BoardRange.MaxMw $r.MaxW
}
$result=[pscustomobject]@{Start=$before.Timestamp;End=$after.Timestamp;Driver=$after.Driver
    Image=$max;F7CandidateMw=@($before.BoardF7CandidateMw,$after.BoardF7CandidateMw)
    EnforcedW=@($before.EnforcedW,$after.EnforcedW)}
if($Json){$result | ConvertTo-Json -Depth 4}else{$result}
