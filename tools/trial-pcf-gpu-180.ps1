#Requires -Version 5.1
# HP 8E9A, one transient ACMaxGPULimit test only. Check does not invoke a setter.
[CmdletBinding(SupportsShouldProcess=$true)]
param([ValidateSet('Check','SelfTest','Admin180','LoadCheck','TimeSpy180')][string]$Action='Check',[switch]$Json)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if(![Environment]::Is64BitProcess){throw 'Requires x64'}
if('OmenPulse.Test' -as [type]){throw 'Use a fresh PowerShell process.'}
Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Threading;
[assembly:DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
namespace OmenPulse {
 public class Reading {
    public string Phase,Time;
    public int Ms;
    public uint TppMw,MinMw,DefaultMw,PcfMaxMw,BoardMaxMw,EnforcedMw,F7Mw,Util,Temp;
    public bool Boost,AC;
    public double Cpu;
    public uint AverageMw,GraphicsMHz;
    public ulong Events;
    public int SpyPid;
 }
 public class Report {
    public List<Reading> Rows=new List<Reading>();
    public bool Attempted,ReleaseAttempted,RestoredValues,SetEntry,HoldCompleted;
    public int? ReleaseMs,MonitorPid;
    public int? SetRc,ReleaseRc,MasterRc;
    public uint? MasterMask;
    public string Error;
 }
 public class Row {
    public int Index,Layout,Status;
    public uint PlatformTargetMw,DefaultGpuMw,MinGpuMw,MaxGpuMw;
    public bool Valid;
 }
 public static class Test {
        [DllImport("nvapi64.dll", EntryPoint="nvapi_QueryInterface", ExactSpelling=true, CallingConvention=CallingConvention.Cdecl)]
        static extern IntPtr Api(uint id);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate int Session();
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate int Mode(int mode);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate int Control(IntPtr result);
        static T Bind<T>(uint id) where T:class {
            IntPtr fn=Api(id);
            if(fn==IntPtr.Zero) throw new NotSupportedException("Missing NVAPI entry for "+typeof(T).Name);
            return Marshal.GetDelegateForFunctionPointer(fn,typeof(T)) as T;
        }
        static void Check(string label,int rc) {
            if(rc!=0) throw new InvalidOperationException(label+" rc="+rc);
        }
        static int Call(Control get,byte[] data) {
            var pin=GCHandle.Alloc(data,GCHandleType.Pinned);
            try {return get(pin.AddrOfPinnedObject());}
            finally {pin.Free();}
        }
        static byte[] Header(uint mask,uint version) {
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

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate int EnumGpu(IntPtr list,out int count);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate int Board(IntPtr gpu,IntPtr data);
    [DllImport("nvml.dll")] static extern int nvmlInit_v2();
    [DllImport("nvml.dll")] static extern int nvmlShutdown();
    [DllImport("nvml.dll")] static extern int nvmlDeviceGetHandleByIndex_v2(uint index,out IntPtr gpu);
    [DllImport("nvml.dll")] static extern int nvmlDeviceGetEnforcedPowerLimit(IntPtr gpu,out uint mw);
    [DllImport("nvml.dll")] static extern int nvmlDeviceGetPowerManagementLimitConstraints(IntPtr gpu,out uint min,out uint max);
    [DllImport("nvml.dll")] static extern int nvmlDeviceGetTemperature(IntPtr gpu,uint sensor,out uint temp);
    [StructLayout(LayoutKind.Sequential)] struct Utilization {public uint gpu,mem;}
    [DllImport("nvml.dll")] static extern int nvmlDeviceGetUtilizationRates(IntPtr gpu,out Utilization util);
    [DllImport("kernel32.dll")] static extern bool GetSystemTimes(out long idle,out long kernel,out long user);
    static long idle,total;
    static double Cpu(){
        long i,k,u;
        if(!GetSystemTimes(out i,out k,out u))throw new Exception("CPU unavailable");
        double duration=k+u-total;
        double value=duration>0 ? (1.0-(i-idle)/duration)*100 : 100;
        total=k+u;idle=i;
        return Math.Round(value,2);
    }
    static void Ok(int rc,string label){Check(label,rc);}
    // Fixed v1 index 0. No replay of getter buffers. Single-field reset only.
    static byte[] Request(bool release){
        var b=Header(1,0x10c88);
        b[8]=1;
        BitConverter.GetBytes(release ? uint.MaxValue : 180000u).CopyTo(b,56);
        return b;
    }
    static IntPtr Single(){
        var list=Marshal.AllocHGlobal(64*IntPtr.Size);
        try{
            int n;Ok(Bind<EnumGpu>(0xe5ac921f)(list,out n),"GPU count");
            if(n!=1 || Marshal.ReadIntPtr(list)==IntPtr.Zero)throw new Exception("Expected one GPU");
            return Marshal.ReadIntPtr(list);
        }finally{Marshal.FreeHGlobal(list);}
    }
    static void Topology(){
        var b=Header(0,0x1189c);
        Ok(Call(Bind<Control>(0xb4c5d8ba),b),"PCF topology");
        if(Mask(b)!=1)throw new Exception("Unexpected controller mask");
    }
    static uint F7(IntPtr gpu) {
        var b=Header(0x106e0,4);
        var h=GCHandle.Alloc(b,GCHandleType.Pinned);
        try{Ok(Bind<Board>(0x31b7a4cd)(gpu,h.AddrOfPinnedObject()),"Board");}finally{h.Free();}
        if(U(b,0)!=0x106e0 || (U(b,4)&U(b,8)&4)==0 || U(b,260)!=3)throw new Exception("Board layout");
        int mask=0;uint f7=0;
        for(int i=264;i<288;i+=8){
            uint id=U(b,i),v=U(b,i+4);
            if(id==247){mask|=1;f7=v;}
            if(id==252 && v==uint.MaxValue)mask|=2;
            if(id==254 && v==uint.MaxValue)mask|=4;
        }
        if(mask!=7 || f7==0 || f7>180000)throw new Exception("Unexpected board sources");
        return f7;
    }
    static Reading Read(IntPtr gpu,IntPtr dev){
        var r=new Reading{Time=DateTimeOffset.Now.ToString("o")};
        var b=Header(1,0x10c88);
        Ok(Call(Bind<Control>(0x93456591),b),"PCF read");
        var data=Decode(0,1,b);
        r.TppMw=data.PlatformTargetMw;r.DefaultMw=data.DefaultGpuMw;r.MinMw=data.MinGpuMw;r.PcfMaxMw=data.MaxGpuMw;
        b=new byte[64];Ok(Call(Bind<Control>(0xc80068a1),b),"Boost");
        r.Boost=b[0]==1;
        r.F7Mw=F7(gpu);
        uint low;Utilization util;
        Ok(nvmlDeviceGetPowerManagementLimitConstraints(dev,out low,out r.BoardMaxMw),"NVML limits");
        if(low!=5000)throw new Exception("Unexpected NVML minimum");
        Ok(nvmlDeviceGetEnforcedPowerLimit(dev,out r.EnforcedMw),"Enforced");
        Ok(nvmlDeviceGetTemperature(dev,0,out r.Temp),"Temperature");
        Ok(nvmlDeviceGetUtilizationRates(dev,out util),"Utilization");r.Util=util.gpu;
        r.AC=PowerLine()=="Online";
        r.Cpu=Cpu();return r;
    }
    static bool Context(Reading r,uint tpp) {
        return r.AC && r.Boost && r.BoardMaxMw==180000 && r.MinMw==145000 && r.DefaultMw==150000 &&
          tpp==315000 && r.TppMw==tpp && r.EnforcedMw>0 && r.EnforcedMw<=180000;
    }
    static bool Idle(Reading r){
        return r.Util<=10 && r.Temp>0 && r.Temp<=65 && r.Cpu>=0 && r.Cpu<25;
    }
    static void Observe(Report p,Func<Reading> read,Func<bool,int> set,bool apply,Action mark,int wait){
        var timer=new Stopwatch();
        uint tpp=0;int ready=0;
        for(int i=0;i<(apply?40:4);i++){
            if(wait>0)Thread.Sleep(wait);
            var r=read();r.Phase="Before";p.Rows.Add(r);
            if(i==0)tpp=r.TppMw;
            if(!Context(r,tpp) || r.PcfMaxMw!=175000 || r.EnforcedMw!=175000 || r.F7Mw!=175000)
                throw new Exception("Original policy changed");
            ready=Idle(r)?ready+1:0;
            if(ready>=4)break;
        }
        if(!apply)return;
        if(ready<4)throw new Exception("No idle window");
        mark();
        try{
            p.Attempted=true;timer.Start();
            p.SetRc=set(false);
            if(p.SetRc!=0)throw new Exception("PCF request rejected");
            for(int i=0;i<19;i++){
                if(wait>0){
                    int delay=(int)(250*(i+1)-timer.ElapsedMilliseconds);
                    if(delay>0)Thread.Sleep(delay);
                    if(timer.ElapsedMilliseconds>4900)break;
                }
                var r=read();r.Phase="During";r.Ms=(int)timer.ElapsedMilliseconds;p.Rows.Add(r);
                if(!Context(r,tpp) || !Idle(r) || (r.PcfMaxMw!=175000 && r.PcfMaxMw!=180000))
                    throw new Exception("Load, power or companion changed");
                if(i==18)p.HoldCompleted=true;
            }
        }finally{
            try{
                // Never clear another client's override after a rejected request.
                if(p.SetRc==0){
                    p.ReleaseAttempted=true;
                    p.ReleaseMs=(int)timer.ElapsedMilliseconds;
                    p.ReleaseRc=set(true);
                }
            }finally{
                int restored=0;
                for(int i=0;i<6;i++){
                    if(wait>0)Thread.Sleep(350);
                    var r=read();r.Phase="After";r.Ms=(int)timer.ElapsedMilliseconds;p.Rows.Add(r);
                    restored=(Context(r,tpp) && r.PcfMaxMw==175000 && r.EnforcedMw==175000 && r.F7Mw==175000)?restored+1:0;
                }
                p.RestoredValues=restored>=3;
            }
        }
    }
    [DllImport("nvml.dll")] static extern int nvmlDeviceGetPowerUsage(IntPtr dev,out uint mw);
    [DllImport("nvml.dll")] static extern int nvmlDeviceGetClockInfo(IntPtr dev,uint type,out uint mhz);
    [DllImport("nvml.dll")] static extern int nvmlDeviceGetCurrentClocksEventReasons(IntPtr dev,out ulong flags);
    // Pin the optional overlay process at baseline. Never change its settings.
    static int monitorPid=-1;
    static long monitorStart;
    static void MonitorIdentity(){
        var monitors=Process.GetProcessesByName("MSIAfterburner");
        try{
            if(monitors.Length>1)throw new Exception("Multiple monitoring processes");
            int id=monitors.Length==0 ? 0 : monitors[0].Id;
            long start=id==0 ? 0 : monitors[0].StartTime.Ticks;
            if(id!=0 && !String.Equals(monitors[0].MainModule.FileName,
                @"C:\Program Files (x86)\MSI Afterburner\MSIAfterburner.exe",StringComparison.OrdinalIgnoreCase))
                throw new Exception("Unexpected monitoring path");
            if(monitorPid<0){monitorPid=id;monitorStart=start;}
            if(id!=monitorPid || start!=monitorStart)throw new Exception("Monitoring process changed");
        }finally{foreach(var m in monitors)m.Dispose();}
    }
    static Reading LoadRead(IntPtr gpu,IntPtr dev,int pid,long ticks){
        Reading r=Read(gpu,dev);
        if(pid>0)MonitorIdentity();
        Ok(nvmlDeviceGetPowerUsage(dev,out r.AverageMw),"Average power");
        Ok(nvmlDeviceGetClockInfo(dev,0,out r.GraphicsMHz),"Graphics clock");
        Ok(nvmlDeviceGetCurrentClocksEventReasons(dev,out r.Events),"Clock events");
        r.SpyPid=0;
        var ps=Process.GetProcessesByName("3DMarkTimeSpy");
        try{
            if(ps.Length==1 && ps[0].Id==pid && !ps[0].HasExited && ps[0].StartTime.Ticks==ticks &&
               String.Equals(ps[0].MainModule.FileName,@"C:\Program Files (x86)\Steam\steamapps\common\3DMark\dlc\time-spy-test\bin\x64\3DMarkTimeSpy.exe",StringComparison.OrdinalIgnoreCase))
                r.SpyPid=pid;
        }finally{foreach(var q in ps)q.Dispose();}
        return r;
    }
    static bool Exact(Reading r,uint cap){
        return Context(r,315000) && r.PcfMaxMw==cap && r.F7Mw==cap && r.EnforcedMw==cap;
    }
    static bool Healthy(Reading r){
        return r.SpyPid>0 && r.Util>=90 && r.Util<=100 && r.Temp>0 && r.Temp<80 &&
            r.AverageMw>0 && r.AverageMw<=185000 && (r.Events & 0xE8UL)==0 &&
            r.GraphicsMHz>0;
    }
    static void Bench(Report p,Func<Reading> read,Func<bool,int> set,Action mark){
        int stable=0,previous=0;
        var timer=Stopwatch.StartNew();
        while(timer.ElapsedMilliseconds<90000){
            Thread.Sleep(500);
            var r=read(); r.Phase="Before"; r.Ms=(int)timer.ElapsedMilliseconds;p.Rows.Add(r);
            if(r.SpyPid<=0)throw new Exception("Time Spy process exited or changed");
            if(!Context(r,315000) || r.PcfMaxMw!=175000 || r.Temp==0 || r.Temp>=80 ||
                (r.Events & 0xE8UL)!=0 || r.AverageMw>185000)throw new Exception("Baseline safety check");
            if(r.Ms-previous>900)stable=0;
            previous=r.Ms;
            stable=Exact(r,175000) && Healthy(r) && r.AverageMw>=165000 ? stable+1:0;
            if(stable>=25)break;
        }
        p.MonitorPid=monitorPid; if(stable<25)throw new Exception("No steady Time Spy baseline");
        mark();
        try{
            p.Attempted=true;timer.Restart();
            p.SetRc=set(false);
            if(p.SetRc!=0)throw new Exception("PCF request rejected");
            for(int i=1;i<=30;i++){
                int delay=(int)(500*i-timer.ElapsedMilliseconds);
                if(delay>0)Thread.Sleep(delay);
                if(timer.ElapsedMilliseconds>15250)throw new Exception("Sample deadline missed");
                var r=read();r.Phase="During";r.Ms=(int)timer.ElapsedMilliseconds;p.Rows.Add(r);
                if(!Healthy(r) || r.AverageMw<150000 || !Exact(r,180000) || r.Ms>500*i+350)
                    throw new Exception("Load, policy, power or temperature changed");
            }
            p.HoldCompleted=true;
        }finally{
            try{
                if(p.SetRc==0){
                    p.ReleaseAttempted=true;p.ReleaseMs=(int)timer.ElapsedMilliseconds;
                    p.ReleaseRc=set(true);
                }
            }finally{
                int restored=0;
                for(int i=0;i<18;i++){
                    Thread.Sleep(500);
                    var r=read();r.Phase="After";r.Ms=(int)timer.ElapsedMilliseconds;p.Rows.Add(r);
                    restored=Exact(r,175000)?restored+1:0;
                    if(i>=2 && (r.Temp>=80 || r.SpyPid==0 || p.ReleaseRc!=0))break;
                }
                p.RestoredValues=restored>=3;
            }
        }
    }
    public static Report Run(bool apply,Action mark,int pid=0,long ticks=0){
        var p=new Report();
        var end=Bind<Session>(0xd22bdd7e);
        var close=Bind<Mode>(0xd7c61344);
        Ok(nvmlInit_v2(),"NVML");
        try{
            IntPtr dev;Ok(nvmlDeviceGetHandleByIndex_v2(0,out dev),"NVML handle");
            Ok(Bind<Session>(0x0150e828)(),"NVAPI");
            try{
                IntPtr gpu=Single();
                Ok(Bind<Mode>(0xad298d3f)(1),"PCF init");
                try{
                    Topology();
                    var info=Header(0,0x33208);
                    if(Api(0x1071dbd3)!=IntPtr.Zero){
                        p.MasterRc=Call(Bind<Control>(0x1071dbd3),info);
                        if(p.MasterRc==0 && U(info,4)==0x33208)p.MasterMask=U(info,0);
                    }
                    p.SetEntry=Api(0xb78734ab)!=IntPtr.Zero;
                    if(apply && !p.SetEntry)throw new Exception("No PCF setter");
                    Control setter=apply?Bind<Control>(0xb78734ab):null;
                    var cmd=Request(false);var reset=Request(true);
                    Cpu();
                    if(pid>0 && apply)
                        Bench(p,()=>LoadRead(gpu,dev,pid,ticks),release=>Call(setter,release?reset:cmd),mark);
                    else if(pid<0){
                        var r=LoadRead(gpu,dev,pid,ticks);r.Phase="Check";p.Rows.Add(r);
                    }else Observe(p,()=>Read(gpu,dev),release=>Call(setter,release?reset:cmd),apply,mark,500);
                }finally{Ok(close(1),"PCF end");}
            }finally{Ok(end(),"NVAPI end");}
        }catch(Exception ex){p.Error=ex.Message;}
        finally{nvmlShutdown();}
        return p;
    }
    public static string SelfTest(){
        foreach(bool release in new bool[]{true,false}){
            var b=Request(release);
            if(U(b,0)!=1 || U(b,4)!=0x10c88 || b[8]!=1 || U(b,56)!=(release?uint.MaxValue:180000u))
                throw new Exception("Command mismatch");
            for(int i=9;i<b.Length;i++)if((i<56 || i>=60) && b[i]!=0)throw new Exception("Unexpected field");
        }
        foreach(string mode in new string[]{"Check","Pass","Busy","Unchanged","Rejected","ReadFail","Drift","ReleaseFail","Sticky","High","MarkFail"}){
            var p=new Report();int writes=0,resets=0;
            Func<Reading> read=()=>{
                bool live=writes!=0 && resets==0;
                if(live && mode=="ReadFail")throw new Exception("Read error");
                return new Reading{AC=true,Boost=true,Temp=50,Util=mode=="Busy"?90u:0u,
                    BoardMaxMw=180000,MinMw=145000,DefaultMw=150000,
                    TppMw=live && mode=="Drift"?310000u:315000u,F7Mw=175000,EnforcedMw=175000,
                    PcfMaxMw=(live && mode!="Unchanged") || (resets>0 && mode=="Sticky") || mode=="High"?180000u:175000u};
            };
            try{
                Observe(p,read,release=>{
                    if(release){resets++;return mode=="ReleaseFail"?-1:0;}
                    writes++;return mode=="Rejected"?-1:0;
                },mode!="Check",()=>{if(mode=="MarkFail")throw new Exception("Marker failure");},0);
            }catch(Exception ex){p.Error=ex.Message;}
            bool blocked=mode=="Check" || mode=="High" || mode=="Busy" || mode=="MarkFail";
            if(writes!=(blocked?0:1) || resets!=(mode=="Rejected"?0:writes) || p.Attempted==blocked ||
                (p.RestoredValues!=(!blocked && mode!="Sticky")) ||
                (p.ReleaseRc==-1)!=(mode=="ReleaseFail") ||
                (p.HoldCompleted!=(mode=="Pass" || mode=="Sticky" || mode=="ReleaseFail" || mode=="Unchanged")))
                throw new Exception("Incorrect mock outcome "+mode);
        }
        return "Mock single-field tests passed.";
    }
 }
}
'@
if($Action -eq 'SelfTest'){[OmenPulse.Test]::SelfTest();return}
$bench=$Action -eq 'TimeSpy180'
$apply=$bench -or $Action -eq 'Admin180'
$spyId=0
$started=[long]0
if($Action -eq 'LoadCheck'){$spyId=-1}
$folder=Join-Path $PSScriptRoot '..\artifacts\telemetry'
$stamp=Join-Path $folder 'pcf180-admin-once.lock'
$record=Join-Path $folder 'pcf180-admin-once.json'
if($bench){
    $stamp=Join-Path $folder 'pcf180-timespy-once.lock'
    # A rejected preflight keeps its own evidence, but only mark() consumes the fixed write lock.
    $record=Join-Path $folder ('pcf180-timespy-{0}-{1}.json' -f (Get-Date -Format 'yyyyMMdd-HHmmss-fff'),$PID)
}
if($apply){
    if(!$PSCmdlet.ShouldProcess('8E9A GPU only','One transient admin 180 W PCF request and release')){return}
    $user=[Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
    if(!$user.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){throw 'Administrator required'}
    if((Test-Path -LiteralPath $stamp) -or (Test-Path -LiteralPath $record)){throw 'Admin trial already locked'}
    foreach($path in @($PSScriptRoot,(Split-Path $PSScriptRoot),(Join-Path $PSScriptRoot '..\artifacts'),$folder)){
        if((Get-Item -LiteralPath $path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Unexpected link'}
    }
    $expected=@{
        'test-8e9a-loaded-max.ps1'='B07C8CF2F416F46DB9569525EAEB0A720FAAA246E26754F95F555DBF18698C41'
        'test-8e9a-requests.ps1'='C6C97AFE65538F642D7F98620D918D014DE8612399CAFD91B32542F6146D7B0C'
        '..\artifacts\telemetry\pcf180-single-attempt.lock'='4BF5122F344554C53BDE2EBB8CD2B7E3D1600AD631C385A5D7CCE23C7785459A'
        '..\artifacts\telemetry\pcf180-trial-20270101.json'='C2A775543FF303FEBF313383FDDCF842AFE2138C327D086663B562CA4FBB23D1'
    }
    if($bench){
        $expected['..\artifacts\telemetry\pcf180-admin-once.lock']=$expected['..\artifacts\telemetry\pcf180-single-attempt.lock']
        $expected['..\artifacts\telemetry\pcf180-admin-once.json']='70EA2CBDB50C87B2DD69222B6176BEB0C3BDE5FA6288CD63F12DD41134B669FE'
        $expected['..\artifacts\telemetry\pcf180-timespy-once.json']='6F2555F7462883BBE552048BF0405BFC1A2D70B217B8DA34E0B5906392881F27'
        $deadline=[Diagnostics.Stopwatch]::StartNew()
        do{
            $spy=@(Get-Process -Name '3DMarkTimeSpy' -ErrorAction SilentlyContinue)
            if($spy.Count -gt 1){throw 'Multiple tests'}
            if($spy.Count -eq 1){break}
            Start-Sleep -Milliseconds 500
        }while($deadline.Elapsed.TotalSeconds -lt 180)
        if($spy.Count -ne 1 -or $spy[0].Path -ne 'C:\Program Files (x86)\Steam\steamapps\common\3DMark\dlc\time-spy-test\bin\x64\3DMarkTimeSpy.exe'){throw 'Time Spy unavailable'}
        $spyId=$spy[0].Id
        $started=$spy[0].StartTime.Ticks
        if($spyId -le 0 -or $started -le 0){throw 'Missing Time Spy identity'}
    }
    foreach($file in $expected.Keys){
        if((Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $file) -Algorithm SHA256).Hash -ne $expected[$file]){throw 'Prior evidence or reader changed'}
    }
    # Only the same monitoring process observed throughout this load baseline may coexist.
    $conflict=Get-Process | Where-Object {
        $_.Name -match 'afterburn|nvpwr|inspector|g-helper|omenmon|throttle|furmark|legion|gputweak|prophecy' -and
        !($bench -and $_.Name -eq 'MSIAfterburner' -and $_.Path -eq 'C:\Program Files (x86)\MSI Afterburner\MSIAfterburner.exe')
    }
    if($conflict){throw 'Conflicting tool or load'}
}
if($apply -and !$bench -and (Get-Process -Name '3DMark*' -ErrorAction SilentlyContinue)){throw '3DMark active'}
$before=& (Join-Path $PSScriptRoot 'test-8e9a-loaded-max.ps1')
if($before.Image.LoadedMaxW -ne 180 -or $before.Driver -ne '621.47'){throw 'Expected exact trial MAX 180'}
$marker=[Action]{
    $stream=[IO.File]::Open($stamp,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
    try{$stream.WriteByte(1);$stream.Flush($true)}finally{$stream.Dispose()}
}
if($apply){
    # Reserve an exclusive, new record before touching a power field.
    $log=[IO.File]::Open($record,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
    try{
        $report=[OmenPulse.Test]::Run($true,$marker,$spyId,$started)
        $during=@($report.Rows | Where-Object Phase -eq During)
        $seenPcf=@($during | Where-Object PcfMaxMw -eq 180000).Count
        $seenEnforced=@($during | Where-Object EnforcedMw -eq 180000).Count
        $report | Add-Member -NotePropertyMembers @{Elevated=$true;Pcf180Samples=$seenPcf;Enforced180Samples=$seenEnforced}
        $bytes=[Text.Encoding]::UTF8.GetBytes(($report|ConvertTo-Json -Depth 5))
        $log.Write($bytes,0,$bytes.Length)
        $log.Flush($true)
    }finally{$log.Dispose()}
    if($report.Error -or !$report.Attempted -or $report.SetRc -ne 0 -or !$report.HoldCompleted -or
       !$report.ReleaseAttempted -or $report.ReleaseRc -ne 0 -or !$report.RestoredValues -or
       $report.ReleaseMs -gt $(if($bench){15350}else{5000}) -or $seenPcf -lt 1 -or $seenEnforced -lt 1){throw 'Trial incomplete or ineffective. Inspect record. Do not retry.'}
}else{$report=[OmenPulse.Test]::Run($false,$marker,$spyId,$started)}
if($Json){$report|ConvertTo-Json -Depth 5}else{$report}
