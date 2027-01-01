#Requires -Version 5.1
# Public NVML GPM, x64. Collect two hardware samples, no profiling-mode changes.
[CmdletBinding()]param([ValidateRange(200,5000)][int]$IntervalMs=1000,[switch]$Json)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if(![Environment]::Is64BitProcess){throw 'Use 64-bit PowerShell'}
if(!('OmenGpm.Metrics' -as [type])){
Add-Type -TypeDefinition @'
using System;
using System.Threading;
using System.Runtime.InteropServices;
[assembly:DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
namespace OmenGpm {
 public sealed class Metric {
    public int Id,Status;
    public double? Percent;
    public string Name;
 }
 public sealed class Result {
    public int SupportStatus,RequestStatus,EnforcedStatus;
    public bool Supported;
    public uint? EnforcedMw,RequestedMw;
    public int? Sample1Code,Sample2Code,MetricsCode;
    public Metric[] Metrics;
 }
 public static class Metrics {
    [DllImport("nvml.dll")] static extern int nvmlInit_v2();
    [DllImport("nvml.dll")] static extern int nvmlShutdown();
    [DllImport("nvml.dll")] static extern int nvmlDeviceGetCount_v2(out uint count);
    [DllImport("nvml.dll")] static extern int nvmlDeviceGetHandleByIndex_v2(uint index,out IntPtr gpu);
    [DllImport("nvml.dll")] static extern int nvmlDeviceGetPowerManagementLimit(IntPtr gpu,out uint value);
    [DllImport("nvml.dll")] static extern int nvmlDeviceGetEnforcedPowerLimit(IntPtr gpu,out uint value);
    [DllImport("nvml.dll")] static extern int nvmlGpmQueryDeviceSupport(IntPtr gpu,[In,Out] uint[] support);
    [DllImport("nvml.dll")] static extern int nvmlGpmSampleAlloc(out IntPtr sample);
    [DllImport("nvml.dll")] static extern int nvmlGpmSampleFree(IntPtr sample);
    [DllImport("nvml.dll")] static extern int nvmlGpmSampleGet(IntPtr gpu,IntPtr sample);
    [DllImport("nvml.dll")] static extern int nvmlGpmMetricsGet([In,Out] byte[] buffer);
    static void Check(int rc,string call){if(rc!=0)throw new Exception(call+" rc="+rc);}
    public static Result Read(int ms){
      var r=new Result();
      IntPtr gpu,a=IntPtr.Zero,b=IntPtr.Zero;
      Check(nvmlInit_v2(),"NVML");
      try {
        uint count,val;
        Check(nvmlDeviceGetCount_v2(out count),"Count");
        if(count!=1)throw new InvalidOperationException("Requires one GPU");
        Check(nvmlDeviceGetHandleByIndex_v2(0,out gpu),"GPU");
        r.RequestStatus=nvmlDeviceGetPowerManagementLimit(gpu,out val);
        if(r.RequestStatus==0)r.RequestedMw=val;
        r.EnforcedStatus=nvmlDeviceGetEnforcedPowerLimit(gpu,out val);
        if(r.EnforcedStatus==0)r.EnforcedMw=val;
        uint[] info={1,0};
        r.SupportStatus=nvmlGpmQueryDeviceSupport(gpu,info);
        r.Supported=r.SupportStatus==0 && info[1]==1;
        if(!r.Supported)return r;
        Check(nvmlGpmSampleAlloc(out a),"First buffer");
        Check(nvmlGpmSampleAlloc(out b),"Second buffer");
        r.Sample1Code=nvmlGpmSampleGet(gpu,a);
        if(r.Sample1Code!=0)return r;
        Thread.Sleep(ms);
        r.Sample2Code=nvmlGpmSampleGet(gpu,b);
        if(r.Sample2Code!=0)return r;
        // nvmlGpmMetricsGet_t v1 on x64: 24-byte header, 40-byte records.
        int[] ids={1,2,3,10,12};
        string[] labels={"Graphics","SM active","SM occupancy","DRAM bandwidth","FP32"};
        byte[] buf=new byte[65536];
        BitConverter.GetBytes(1).CopyTo(buf,0);
        BitConverter.GetBytes(ids.Length).CopyTo(buf,4);
        BitConverter.GetBytes(a.ToInt64()).CopyTo(buf,8);
        BitConverter.GetBytes(b.ToInt64()).CopyTo(buf,16);
        for(int i=0;i<ids.Length;i++) BitConverter.GetBytes(ids[i]).CopyTo(buf,24+40*i);
        r.MetricsCode=nvmlGpmMetricsGet(buf);
        if(r.MetricsCode!=0)return r;
        r.Metrics=new Metric[ids.Length];
        for(int i=0;i<ids.Length;i++){
            int off=24+40*i;
            if(BitConverter.ToInt32(buf,off)!=ids[i])throw new Exception("Metric ID mismatch");
            double v=BitConverter.ToDouble(buf,off+8);
            var m=new Metric{Id=ids[i],Name=labels[i],Status=BitConverter.ToInt32(buf,off+4)};
            if(m.Status==0 && v>=0 && v<=100)m.Percent=v;
            r.Metrics[i]=m;
        }
        return r;
      } finally {
        if(b!=IntPtr.Zero)nvmlGpmSampleFree(b);
        if(a!=IntPtr.Zero)nvmlGpmSampleFree(a);
        nvmlShutdown();
      }
    }
 }
}
'@
}
$r=[pscustomobject]@{
    Start=(Get-Date).ToString('o')
    Elevated=[Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
    Data=[OmenGpm.Metrics]::Read($IntervalMs)
    End=(Get-Date).ToString('o')
}
if($Json){$r|ConvertTo-Json -Depth 6}else{$r}
