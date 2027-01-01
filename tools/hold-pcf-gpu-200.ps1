#Requires -Version 5.1
# HP 8E9A, one transient ACMaxGPULimit test only. Check does not invoke a setter.
[CmdletBinding(SupportsShouldProcess=$true)]
param([ValidateSet('Check','Keep200')][string]$Action='Check',[switch]$Json)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if(![Environment]::Is64BitProcess){throw 'Requires x64'}
if('OmenManual200.Test' -as [type]){throw 'Use a fresh PowerShell process.'}
Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Diagnostics.Eventing.Reader;
using System.Runtime.InteropServices;
using System.Threading;
[assembly:DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
namespace OmenManual200 {
 public class Reading {
    public string Phase,Time;
    public long Ms;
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
    public long? ReleaseMs,HighLoadMs;
    public int? MonitorPid;
    public int ScanWarnings;
    public int? SetRc,ReleaseRc,MasterRc;
    public uint? MasterMask;
    public string Error,EndReason;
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
        BitConverter.GetBytes(release ? uint.MaxValue : 200000u).CopyTo(b,56);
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
        if(mask!=7 || f7==0 || f7>200000)throw new Exception("Unexpected board sources");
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
        return r.AC && r.Boost && r.BoardMaxMw==200000 && r.MinMw==145000 && r.DefaultMw==150000 &&
          tpp==315000 && r.TppMw==tpp && r.EnforcedMw>0 && r.EnforcedMw<=200000;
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
    static Reading LoadRead(IntPtr gpu,IntPtr dev,bool watch){
        Reading r=Read(gpu,dev);
        if(watch)MonitorIdentity();
        Ok(nvmlDeviceGetPowerUsage(dev,out r.AverageMw),"Average power");
        Ok(nvmlDeviceGetClockInfo(dev,0,out r.GraphicsMHz),"Graphics clock");
        Ok(nvmlDeviceGetCurrentClocksEventReasons(dev,out r.Events),"Clock events");
        r.SpyPid=0;
        if(!watch)return r;
        // Workload is a label only. Ending or replacing it is not a stop signal.
        var ps=Process.GetProcessesByName("3DMarkTimeSpy");
        try{if(waitingForScan && ps.Length>1)throw new Exception("Multiple renderers");if(ps.Length==1)r.SpyPid=ps[0].Id;}finally{foreach(var q in ps)q.Dispose();}
        return r;
    }
    static bool Exact(Reading r,uint cap){
        return Context(r,315000) && r.PcfMaxMw==cap && r.F7Mw==cap && r.EnforcedMw==cap;
    }
    // Watch for hardware and driver events throughout the session.
    const string Filter="*[System[(Level=1 or Level=2 or Level=3) and (Provider[@Name='Microsoft-Windows-WHEA-Logger'] or Provider[@Name='nvlddmkm'] or Provider[@Name='Display'] or Provider[@Name='Microsoft-Windows-DxgKrnl'] or Provider[@Name='disk'] or Provider[@Name='stornvme'])]]";
    static volatile string warning;
    static void Healthy(Reading r){
        if(warning!=null)throw new Exception(warning);
        if(r.Temp>=80)throw new Exception("GPU temperature stop: "+r.Temp+" C (limit 80 C)");
        if(r.AverageMw>205000)throw new Exception("GPU average power stop: "+r.AverageMw+" mW");
        if((r.Events & 0xE8UL)!=0)throw new Exception("GPU clock protection: 0x"+r.Events.ToString("X"));
        if(r.Util>100 || r.Temp==0 || r.AverageMw==0 || r.GraphicsMHz==0)
            throw new Exception("Invalid GPU telemetry");
    }

    public static string StopFile;
    public static System.IO.StreamWriter Live;
    static void SaveRow(Reading r){
        Live.WriteLine(String.Join(",",r.Time,r.Phase,r.Ms,r.PcfMaxMw,r.F7Mw,r.EnforcedMw,r.AverageMw,r.Temp,r.Util,r.Events,r.GraphicsMHz,r.SpyPid));
        Live.Flush();
    }
    static bool Stopped(){return System.IO.File.Exists(StopFile);}
    // Only a new SystemInfo scan before rendering can restart the quiet interval.
    // An event in any later phase is terminal. Never write a second time.
    static readonly object gate=new object();
    static bool waitingForScan;
    static long lastScanWarning;
    static int postponed;
    static DateTime armedAt;
    static bool NewScan(DateTime when){
        var scans=Process.GetProcessesByName("FMSIScan");
        try{
            foreach(var scan in scans){
                try{
                    DateTime start=scan.StartTime.ToUniversalTime();
                    double age=(when.ToUniversalTime()-start).TotalSeconds;
                    if(start>=armedAt && age>=0 && age<=20)return true;
                }catch(InvalidOperationException){}
            }
            return false;
        }finally{foreach(var s in scans)s.Dispose();}
    }
    static bool Rendering(){
        var ps=Process.GetProcessesByName("3DMarkTimeSpy");
        try{return ps.Length!=0;}finally{foreach(var q in ps)q.Dispose();}
    }
    static void EventReceived(object source,EventRecordWrittenEventArgs args){
        try{
            using(var ev=args.EventRecord){
                if(ev==null || args.EventException!=null){warning="System event subscription failed";return;}
                lock(gate){
                    if(waitingForScan && ev.ProviderName=="Microsoft-Windows-WHEA-Logger" &&
                       ev.Level==3 && ev.Id==17 && ev.TimeCreated.HasValue &&
                       NewScan(ev.TimeCreated.Value) && !Rendering()){
                        lastScanWarning=Stopwatch.GetTimestamp();
                        postponed++;
                        return;
                    }
                    if(warning==null)warning=ev.ProviderName+" id="+ev.Id;
                }
            }
        }catch{warning="System event read failed";}
    }
    static long VerifySpy(int pid){
        using(var spy=Process.GetProcessById(pid)){
            if(spy.StartTime.ToUniversalTime()<armedAt || !String.Equals(spy.MainModule.FileName,
                @"C:\Program Files (x86)\Steam\steamapps\common\3DMark\dlc\time-spy-test\bin\x64\3DMarkTimeSpy.exe",
                StringComparison.OrdinalIgnoreCase) || spy.HasExited)throw new Exception("Unexpected Time Spy instance");
            return spy.StartTime.Ticks;
        }
    }
    static void AwaitRender(Report p,Func<Reading> read,Stopwatch timer,Action mark){
        int pid=0,stable=0;
        long started=0,prev=timer.ElapsedMilliseconds;
        lock(gate){armedAt=DateTime.UtcNow;waitingForScan=true;}
        while(timer.ElapsedMilliseconds<600000){
            Thread.Sleep(450);
            if(Stopped())throw new Exception("Cancelled while waiting");
            var r=read();r.Ms=timer.ElapsedMilliseconds;
            Healthy(r);
            if(!Exact(r,175000) || r.Ms-prev>1600)throw new Exception("Baseline or telemetry changed");
            prev=r.Ms;
            if(r.SpyPid!=0 && pid==0){
                lock(gate){waitingForScan=false;}
                pid=r.SpyPid;started=VerifySpy(pid);
            }
            if(pid!=0 && (r.SpyPid!=pid || VerifySpy(pid)!=started))throw new Exception("First workload ended before request");
            bool quiet;
            lock(gate){
                p.ScanWarnings=postponed;
                quiet=lastScanWarning==0 || Stopwatch.GetTimestamp()-lastScanWarning>=61L*Stopwatch.Frequency;
            }
            r.Phase=pid==0?"Waiting":quiet?"Before":"Quiet";
            if(p.Rows.Count>=600)p.Rows.RemoveRange(60,300);
            p.Rows.Add(r);SaveRow(r);
            stable=(pid>0 && r.Util>=90 && r.Temp<=75 && r.AverageMw>=145000 && r.AverageMw<=178000)?stable+1:0;
            if(stable>=10 && quiet){
                if(Stopped() || warning!=null || VerifySpy(pid)!=started)throw new Exception("Interrupted before request");
                mark();
                var final=read();final.Ms=timer.ElapsedMilliseconds;final.Phase="Before";
                Healthy(final);
                if(!Exact(final,175000) || final.SpyPid!=pid || VerifySpy(pid)!=started ||
                    final.Util<90 || final.Temp>75 || final.AverageMw<145000 || final.AverageMw>178000 ||
                    final.Ms-r.Ms>1000)throw new Exception("Final workload check failed");
                p.Rows.Add(final);SaveRow(final);
                if(timer.ElapsedMilliseconds-final.Ms>250 || VerifySpy(pid)!=started)throw new Exception("Stale final sample");
                return;
            }
        }
        throw new Exception("No eligible workload within 10 minutes");
    }
    static void ObserveManual(Report p,Func<Reading> read,Func<Reading> after,Func<bool,int> set,bool apply,Action mark,Action ready){
        using(var watcher=new EventLogWatcher(new EventLogQuery("System",PathType.LogName,Filter))){
            watcher.EventRecordWritten+=EventReceived;
            watcher.Enabled=true;
            var recent=new EventLogQuery("System",PathType.LogName,Filter);
            recent.ReverseDirection=true;
            using(var reader=new EventLogReader(recent)){
                while(true){
                    using(var last=reader.ReadEvent()){
                        if(last==null)break;
                        if(!last.TimeCreated.HasValue)throw new Exception("No event time");
                        if(last.TimeCreated.Value<=DateTime.Now.AddSeconds(-60))break;
                        throw new Exception("Recent "+last.ProviderName+" id="+last.Id);
                    }
                }
            }
            var timer=Stopwatch.StartNew();
            int stable=0;
            for(int n=0;n<60;n++){
                Thread.Sleep(450);
                if(Stopped())throw new Exception("Stopped before request");
                var r=read();r.Phase="Before";r.Ms=timer.ElapsedMilliseconds;p.Rows.Add(r);
                Healthy(r);
                if(!Exact(r,175000) || r.SpyPid!=0)throw new Exception("Expected 175 W and no running test");
                if(apply)SaveRow(r);
                stable=(r.Temp<=65 && r.Util<=15 && r.AverageMw<65000 && r.Cpu>=0 && r.Cpu<25)?stable+1:0;
                if(stable>=6)break;
            }
            if(stable<6)throw new Exception("Waiting for idle timed out");
            if(!apply)return;
            p.MonitorPid=monitorPid;
            if(warning!=null || Stopped())throw new Exception("Preflight interrupted");
            AwaitRender(p,read,timer,mark);
            if(warning!=null || Stopped())throw new Exception("Stopped before request");
            try{
                p.Attempted=true;timer.Restart();
                p.SetRc=set(false);
                if(p.SetRc!=0)throw new Exception("PCF request rejected");
                long count=0,prev=0;
                while(true){
                    if(Stopped()){p.EndReason="User stop";break;}
                    Thread.Sleep(450);
                    if(warning!=null)throw new Exception(warning);
                    if(Stopped()){p.EndReason="User stop";break;}
                    var r=read();r.Phase="During";r.Ms=timer.ElapsedMilliseconds;
                    if(p.Rows.Count>=600)p.Rows.RemoveRange(60,300);
                    p.Rows.Add(r);
                    try{
                        Healthy(r);
                        if(!Exact(r,200000))throw new Exception("GPU limits, AC or platform changed");
                        if(r.Ms-prev>1100)throw new Exception("Telemetry delayed: "+(r.Ms-prev)+" ms");
                    }catch{r.Phase="Trip";throw;}
                    prev=r.Ms;
                    if(!p.HighLoadMs.HasValue && r.Util>=90)p.HighLoadMs=r.Ms;
                    SaveRow(r);
                    if(++count==3)ready();
                }
                p.HoldCompleted=count>=3;
            }finally{
                try{
                    if(p.SetRc==0){
                        p.ReleaseAttempted=true;p.ReleaseMs=timer.ElapsedMilliseconds;
                        p.ReleaseRc=set(true);
                    }
                }finally{
                    int restored=0;
                    for(int i=0;i<10;i++){
                        Thread.Sleep(400);
                        var r=after();r.Phase="After";r.Ms=timer.ElapsedMilliseconds;p.Rows.Add(r);
                        restored=Exact(r,175000)?restored+1:0;
                    }
                    p.RestoredValues=restored>=3;
                    if(warning!=null)p.Error=warning;
                    // Save the triggering sample only after release, never delay a safety action for I/O.
                    foreach(var finalRow in p.Rows)if(finalRow.Phase=="Trip" || finalRow.Phase=="After")SaveRow(finalRow);
                }
            }
        }
    }
    public static Report Run(bool apply,Action mark, Action ready){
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
                    ObserveManual(p,()=>LoadRead(gpu,dev,apply),()=>LoadRead(gpu,dev,false),
                                  release=>Call(setter,release?reset:cmd),apply,mark,ready);
                }finally{Ok(close(1),"PCF end");}
            }finally{Ok(end(),"NVAPI end");}
        }catch(Exception ex){p.Error=ex.Message;}
        finally{nvmlShutdown();}
        return p;
    }
 }
}
'@
$apply=$Action -eq 'Keep200'
$folder=Join-Path $PSScriptRoot '..\artifacts\telemetry'
$stamp=Join-Path $folder 'pcf200-scan-once.lock'
$signal=Join-Path $folder 'pcf200-scan-confirmation.txt'
$record=Join-Path $folder ('pcf200-{0}-{1}-{2}.json' -f $Action,(Get-Date -Format 'yyyyMMdd-HHmmss'),$PID)
foreach($path in @($PSScriptRoot,(Split-Path $PSScriptRoot),(Join-Path $PSScriptRoot '..\artifacts'),$folder)){
    if((Get-Item -LiteralPath $path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Unexpected link'}
}
[OmenManual200.Test]::StopFile=Join-Path $folder 'pcf200-keep.stop'
$expected=@{
    '..\artifacts\telemetry\pcf200-keep-once.lock'='8A8C4118CCD66EE050DD9EDBAD8BBA169CDF66A14C65E97202BBE5E6D9890CB5'
    '..\artifacts\telemetry\pcf200-keep-confirmation.txt'='6EB26317DC496828591B94BC85A17504D0ED112375E9FEAAC0A4B1EED82ADCDB'
    '..\artifacts\telemetry\pcf200-Keep200-20270101-135506-21908.json'='E77A84A4FEFA4ED961DCEB2606F8886029AE0C0B5A41E0BC80C6D1A83ABE48D6'
    '..\artifacts\telemetry\pcf200-hold-once.lock'='99DB1352AFB0EC88E2D02E7EB7580758B3FAE5E0E9EC6C40F2F90B1205029EDC'
    '..\artifacts\telemetry\pcf200-Hold200-20270101-134622-21540.json'='0753EE55CBF6A2810C9E84D79E1FB85996DC64508E12E9F244B4C8CB98D9BF97'
    '..\artifacts\telemetry\pcf200-repeat-once.lock'='8A9B6487DA1D7F2F11B42615FCA4C1EC61E2754ABAEDB3B41C23E4B20D149689'
    '..\artifacts\telemetry\pcf200-Repeat200-20270101-133855-27524.json'='D9283367BDC29748D78BEF0652CF164BF6AE42F29B6055624C65B6431DDEB107'
    '..\artifacts\telemetry\pcf200-manual-once.lock'='04110E44C261396E5CB3EBADCC336891D4464B5124D4C52CA3156443AF916798'
    '..\artifacts\telemetry\pcf200-first-confirmation.txt'='F663C4BC8ECE937FDC2A102749BFFBF1AFD9D18A298DC8FE397092263C3A447C'
    '..\artifacts\telemetry\pcf200-Manual200-20270101-133521-15832.json'='0336D3A5FF95153A4B23A0383222DBC0D68243FE0268086802B2089F69691695'
    'test-8e9a-loaded-max.ps1'='B07C8CF2F416F46DB9569525EAEB0A720FAAA246E26754F95F555DBF18698C41'
    'test-8e9a-requests.ps1'='C6C97AFE65538F642D7F98620D918D014DE8612399CAFD91B32542F6146D7B0C'
    'trial-8e9a-200.ps1'='400B0192E8878C1AF0958F0E5B141AC9BD3A59160AB8E97B35586B5D1578961E'
    '..\artifacts\telemetry\guard200-boot-20270101-132714.json'='6A2F960991DC5DAABC9A944177E015E64AB4BB28B83714F20E8859421238C417'
    '..\artifacts\telemetry\max200-Stage200-20270101-131909-708-5816.json'='126B26002FF2C22F5A2738FF9B490270CF1AB8C35C75852582096E04EA838CF6'
}
foreach($file in $expected.Keys){
    if((Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $file)).Hash -ne $expected[$file]){throw 'Trial evidence or reader changed'}
}
if($apply){
    $lastKeep=Get-Content -LiteralPath (Join-Path $folder 'pcf200-Keep200-20270101-135506-21908.json') -Raw|ConvertFrom-Json
    if(!$lastKeep.RestoredValues -or $lastKeep.ReleaseRc -ne 0 -or !$lastKeep.ReleaseAttempted -or $lastKeep.SetRc -ne 0){throw 'Previous keep session did not restore'}
    $lastHold=Get-Content -LiteralPath (Join-Path $folder 'pcf200-Hold200-20270101-134622-21540.json') -Raw|ConvertFrom-Json
    if(!$lastHold.RestoredValues -or $lastHold.ReleaseRc -ne 0 -or !$lastHold.ReleaseAttempted){throw 'Unverified prior session'}
    $prior=Get-Content -LiteralPath (Join-Path $folder 'pcf200-Manual200-20270101-133521-15832.json') -Raw|ConvertFrom-Json
    if(!$prior.RestoredValues -or $prior.ReleaseRc -ne 0 -or $prior.SetRc -ne 0 -or !$prior.ReleaseAttempted -or $prior.HoldCompleted -or $prior.Error -ne 'Time Spy exited or changed'){throw 'Previous run not confirmed released'}
    $previous=Get-Content -LiteralPath (Join-Path $folder 'pcf200-Repeat200-20270101-133855-27524.json') -Raw|ConvertFrom-Json
    if(!$previous.RestoredValues -or $previous.ReleaseRc -ne 0 -or $previous.SetRc -ne 0 -or !$previous.ReleaseAttempted){throw 'Previous hold did not restore'}
    if(!$PSCmdlet.ShouldProcess('8E9A AC GPU only','One 200 W PCF request after clean Time Spy preflight until explicit stop or protection')){return}
    $user=[Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
    if(!$user.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){throw 'Administrator required'}
    if((Test-Path $stamp) -or (Test-Path $signal) -or (Test-Path -LiteralPath ([OmenManual200.Test]::StopFile))){throw 'Already attempted'}
}
$g=& (Join-Path $PSScriptRoot 'trial-8e9a-200.ps1') -Action Check
if($g.Configuration -ne 'Absent'){throw 'Persistent setting has not cleared'}
if($apply -and ($g.Guard -ne 'Registered' -or !$g.RanThisBoot -or $null -eq $g.ThisBootTaskResult -or
   $g.ThisBootTaskResult -ne 0 -or $g.BootTime.ToString('yyyyMMddHHmmss') -ne '20270101132117')){throw 'Guard or boot changed'}
if(Get-Process | Where-Object Name -Match 'nvpwr|inspector|g-helper|omenmon|throttle|furmark|legion|gputweak|prophecy|3DMarkTimeSpy'){throw 'Conflicting tool or load'}
$img=& (Join-Path $PSScriptRoot 'test-8e9a-loaded-max.ps1')
if($img.Image.LoadedMaxW -ne 200 -or $img.Driver -ne '621.47'){throw 'Expected loaded MAX 200'}
function Write-Marker([string]$Path){
    $stream=[IO.File]::Open($Path,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
    try{
        $bytes=[Text.Encoding]::UTF8.GetBytes([datetimeoffset]::Now.ToString('o'))
        $stream.Write($bytes,0,$bytes.Length)
        $stream.Flush($true)
    }finally{$stream.Dispose()}
}
$marker=[Action]{Write-Marker $stamp}
$notify=[Action]{Write-Marker $signal}
$log=[IO.File]::Open($record,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
try{
    if($apply){
        $livePath=[IO.Path]::ChangeExtension($record,'csv')
        $liveFile=[IO.File]::Open($livePath,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::Read)
        [OmenManual200.Test]::Live=[IO.StreamWriter]::new($liveFile,[Text.UTF8Encoding]::new($false))
        [OmenManual200.Test]::Live.WriteLine('Time,Phase,Ms,PcfMaxMw,F7Mw,EnforcedMw,AverageMw,Temp,Util,Events,GraphicsMHz,SpyPid')
    }
    $r=[OmenManual200.Test]::Run($apply,$marker,$notify)
    $r|Add-Member -NotePropertyMembers @{Guard=$g;Image=$img;Action=$Action}
    $bytes=[Text.Encoding]::UTF8.GetBytes(($r|ConvertTo-Json -Depth 6))
    $log.Write($bytes,0,$bytes.Length)
    $log.Flush($true)
}finally{
    $log.Dispose()
    if($null -ne [OmenManual200.Test]::Live){[OmenManual200.Test]::Live.Dispose()}
}
if($Json){$r|ConvertTo-Json -Depth 6}else{$r}
if($r.Error -or ($apply -and (!$r.Attempted -or $r.SetRc -ne 0 -or !$r.ReleaseAttempted -or $r.ReleaseRc -ne 0 -or !$r.RestoredValues -or !$r.HoldCompleted))){
    throw 'Incomplete test. Check readings and release status. Do not retry automatically.'
}
