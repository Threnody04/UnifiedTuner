#Requires -Version 5.1
# NVIDIA Platform Controllers and Framework. Snapshot of current requests only.
# No power setters. See docs/PCF-621.47.zh-CN.md for data sources and limitations.
[CmdletBinding()]
param(
    [ValidateRange(1,60)][int]$Samples=1,
    [switch]$CompareRom,
    [switch]$Json,
    [switch]$SelfTest
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if(![Environment]::Is64BitProcess){ throw 'Use x64 PowerShell.' }
if(!('NvpwrPcf.Reader' -as [type])) {
Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
[assembly: DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
namespace NvpwrPcf {
    public class Row {
        public int Index, Layout, Status;
        public uint PlatformTargetMw, DefaultGpuMw, MinGpuMw, MaxGpuMw;
        public bool Valid;
    }
    public class Snapshot {
        public uint Mask;
        public bool? DynamicBoost;
        public int BoostStatus;
        public List<Row> Controllers = new List<Row>();
    }
    public static class Reader {
        [DllImport("nvapi64.dll", EntryPoint="nvapi_QueryInterface", ExactSpelling=true, CallingConvention=CallingConvention.Cdecl)]
        static extern IntPtr Api(uint id);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate int Session();
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate int Mode(int mode);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate int Get(IntPtr result);
        static T Resolve<T>(uint id) where T:class {
            IntPtr fn=Api(id);
            if(fn==IntPtr.Zero) throw new NotSupportedException("Missing NVAPI entry for "+typeof(T).Name);
            return Marshal.GetDelegateForFunctionPointer(fn,typeof(T)) as T;
        }
        static void Check(string label,int rc) {
            if(rc!=0) throw new InvalidOperationException(label+" rc="+rc);
        }
        static int Query(Get get,byte[] data) {
            var pin=GCHandle.Alloc(data,GCHandleType.Pinned);
            try {return get(pin.AddrOfPinnedObject());}
            finally {pin.Free();}
        }
        static byte[] Buffer(uint version,uint mask) {
            var data=new byte[65536];
            BitConverter.GetBytes(mask).CopyTo(data,0);
            BitConverter.GetBytes(version).CopyTo(data,4);
            return data;
        }
        static uint U(byte[] bytes,int at) {return BitConverter.ToUInt32(bytes,at);}
        public static uint Mask(byte[] info) {
            if(info.Length<0x189C || U(info,4)!=0x1189C) throw new FormatException("Controller info version");
            uint mask=U(info,0);
            for(int i=0;i<32;++i) {
                if(((mask & (1u<<i))!=0)!=(info[28+i*196]==1)) throw new FormatException("Controller list inconsistent");
            }
            return mask;
        }
        public static Row Decode(int index, int layout, byte[] bytes) {
            if(index<0 || index>=32 || (layout!=1 && layout!=2)) throw new ArgumentOutOfRangeException();
            uint version=layout==1?0x10C88u:0x21640u;
            if(bytes.Length<(version&65535) || U(bytes,4)!=version || U(bytes,0)!=(1u<<index))
                throw new FormatException("Unexpected power response");
            int first=layout==1?44+100*index:76+176*index;
            var r=new Row {Index=index,Layout=layout,PlatformTargetMw=U(bytes,first),
                DefaultGpuMw=U(bytes,first+4),MinGpuMw=U(bytes,first+8),MaxGpuMw=U(bytes,first+12)};
            r.Valid=r.PlatformTargetMw>0 && r.PlatformTargetMw<=1000000 && r.MinGpuMw>0 &&
                r.MinGpuMw<=r.DefaultGpuMw && r.DefaultGpuMw<=r.MaxGpuMw && r.MaxGpuMw<=1000000;
            return r;
        }
        [DllImport("kernel32.dll")]
        static extern bool GetSystemPowerStatus(out PowerStatus status);
        [StructLayout(LayoutKind.Sequential)]
        struct PowerStatus {
            public byte Ac, Flags, Percent, Saver;
            public uint Lifetime, FullLifetime;
        }
        public static string PowerLine() {
            PowerStatus status;
            if (!GetSystemPowerStatus(out status)) return "Unknown";
            return status.Ac==1 ? "Online" : (status.Ac==0 ? "Offline" : "Unknown");
        }
        public static Snapshot Read() {
            var init=Resolve<Session>(0x0150E828);
            var end=Resolve<Session>(0xD22BDD7E);
            Check("NVAPI init",init());
            try {
                var open=Resolve<Mode>(0xAD298D3F);
                var close=Resolve<Mode>(0xD7C61344);
                Check("PCF init",open(1));
                try {
                    var s=new Snapshot();
                    var info=Buffer(0x1189C,0);
                    Check("Controller list",Query(Resolve<Get>(0xB4C5D8BA),info));
                    s.Mask=Mask(info);
                    var get=Resolve<Get>(0x93456591);
                    for(int i=0;i<32;i++) {
                        uint bit=1u<<i;
                        if((s.Mask&bit)==0) continue;
                        for(int layout=1;layout<=2;layout++) {
                            var buf=Buffer(layout==1?0x10C88u:0x21640u,bit);
                            int rc=Query(get,buf);
                            if(rc==-9 && layout==1) continue;
                            s.Controllers.Add(rc==0?Decode(i,layout,buf):new Row{Index=i,Layout=layout,Status=rc});
                            break;
                        }
                    }
                    if(Api(0xC80068A1)!=IntPtr.Zero) {
                        byte[] boost=new byte[64];
                        s.BoostStatus=Query(Resolve<Get>(0xC80068A1),boost);
                        if(s.BoostStatus==0 && boost[0]<=1) s.DynamicBoost=boost[0]==1;
                    } else s.BoostStatus=-3;
                    return s;
                } finally {Check("PCF end",close(1));}
            } finally {Check("NVAPI end",end());}
        }
    }
}
'@
}

function ConvertTo-Reading([string]$Value) {
    if ($Value -match '^\d+(\.\d+)?$') { return [double]::Parse($Value,[cultureinfo]::InvariantCulture) }
    return $null
}
function Test-Response {
    # Synthetic data only. Never open NVAPI sessions for these checks.
    $info=[byte[]]::new(0x189C)
    [BitConverter]::GetBytes(0x1189C).CopyTo($info,4)
    $info[0]=4
    $info[28+2*196]=1
    if ([NvpwrPcf.Reader]::Mask($info) -ne 4) { throw 'Mask decode' }
    $info[0]=1
    try { [void][NvpwrPcf.Reader]::Mask($info); throw 'Accepted inconsistent mask' }
    catch [FormatException] {}
    foreach ($layout in 1,2) {
        $version,$offset=if ($layout -eq 1) {0x10C88,244} else {0x21640,428}
        $buf=[byte[]]::new($version -band 65535)
        $buf[0]=4
        [BitConverter]::GetBytes([int]$version).CopyTo($buf,4)
        foreach ($v in 315000,150000,145000,175000) {
            [BitConverter]::GetBytes($v).CopyTo($buf,$offset)
            $offset+=4
        }
        $row=[NvpwrPcf.Reader]::Decode(2,$layout,$buf)
        if (!$row.Valid -or $row.PlatformTargetMw -ne 315000 -or $row.DefaultGpuMw -ne 150000 -or
            $row.MinGpuMw -ne 145000 -or $row.MaxGpuMw -ne 175000) { throw 'Field decode' }
        [BitConverter]::GetBytes(100000).CopyTo($buf,$offset-4)
        if ([NvpwrPcf.Reader]::Decode(2,$layout,$buf).Valid) { throw 'Accepted inverted range' }
        try { [void][NvpwrPcf.Reader]::Decode(0,$layout,$buf); throw 'Accepted wrong index' }
        catch [FormatException] {}
        try { [void][NvpwrPcf.Reader]::Decode(2,$layout,[byte[]]::new(32)); throw 'Accepted short reply' }
        catch [FormatException] {}
    }
    if ($null -ne (ConvertTo-Reading '[N/A]') -or (ConvertTo-Reading '175.00') -ne 175) {throw 'SMI conversion'}
    $missing=[pscustomobject]@{Value=ConvertTo-Reading '[N/A]'}
    if (($missing | ConvertTo-Json -Compress) -ne '{"Value":null}') {throw 'JSON null serialization'}
    'PCF offline checks passed.'
}
if ($SelfTest) { Test-Response; return }

$machine=Get-ItemProperty -LiteralPath 'HKLM:\HARDWARE\DESCRIPTION\System\BIOS'
$secureBoot=try {Get-ItemPropertyValue -LiteralPath 'HKLM:\SYSTEM\CurrentControlSet\Control\SecureBoot\State' -Name UEFISecureBootEnabled} catch {$null}
$rom=if ($CompareRom) { & (Join-Path $PSScriptRoot 'test-8e9a-firmware.ps1') -BiosPackage '' }
$query='name,driver_version,vbios_version,power.max_limit,enforced.power.limit,power.draw.average,pci.device_id,pci.sub_device_id,power.limit,utilization.gpu'
$readings=@(for ($i=0; $i -lt $Samples; $i++) {
    if ($i) {Start-Sleep -Seconds 1}
    $start=(Get-Date).ToString('o')
    $gpu=@(& "$env:SystemRoot\System32\nvidia-smi.exe" "--query-gpu=$query" '--format=csv,noheader,nounits')
    if ($LASTEXITCODE -or $gpu.Count -ne 1) {throw 'Requires exactly one NVIDIA GPU.'}
    $f=$gpu[0] -split ',\s*'
    if ($f.Count -ne 10) {throw 'Unexpected nvidia-smi format.'}
    if ($machine.BaseBoardProduct -ne '8E9A' -or $machine.BIOSVersion -ne 'F.06' -or
        $f[0] -notmatch '5090 Laptop' -or $f[1] -ne '621.47' -or $f[2] -ne '98.03.84.00.26' -or
        $f[6] -ne '0x2C5810DE' -or $f[7] -ne '0x8E9A103C') {
        throw 'Expected HP 8E9A F.06, RTX 5090 Laptop 98.03.84.00.26, driver 621.47.'
    }
    if ($CompareRom -and $rom.Vbios -ne $f[2]) {throw 'ROM mismatch.'}
    $line=[NvpwrPcf.Reader]::PowerLine()
    $pcf=[NvpwrPcf.Reader]::Read()
    $max=ConvertTo-Reading $f[3]
    $unique=($pcf.Controllers.Count -eq 1 -and $pcf.Controllers[0].Valid)
    $sameMax=$null
    $sameBase=$null
    if ($CompareRom -and $unique) {
        $row=$pcf.Controllers[0]
        $sameBase=($rom.BaseTgpMw -eq $row.DefaultGpuMw)
        if ($null -ne $max) {
            $sameMax=($rom.MaximumMw -eq $row.MaxGpuMw -and $rom.MaximumMw -eq ($max*1000))
        }
    }
    [pscustomobject]@{
        Start=$start; End=(Get-Date).ToString('o'); AcLine=$line
        NvmlMaxW=$max; NvmlEnforcedW=ConvertTo-Reading $f[4]; NvmlDrawAvgW=ConvertTo-Reading $f[5]
        NvmlRequestedW=ConvertTo-Reading $f[8]; GpuUtilPct=ConvertTo-Reading $f[9]
        PCF=$pcf; SingleValidController=$unique
        RomPcfNvmlMaxEqual=$sameMax; RomBaseEqualsPcfDefault=$sameBase
    }
})
$result=[pscustomobject]@{
    Board=$machine.BaseBoardProduct; BIOS=$machine.BIOSVersion; SecureBootFlag=$secureBoot
    Gpu=$f[0]; Driver=$f[1]; VBIOS=$f[2]; Device=$f[6]; Subsystem=$f[7]
    Rom=$rom; Readings=$readings
}
if ($Json) {$result | ConvertTo-Json -Depth 8} else {$result}
