// .NET Framework 4.8 x64. No Intel binaries are redistributed.
// Values travel via a bounded integer result, never through a shared writable file.
using System;
using System.Collections;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Security.Cryptography;
using System.Security.Principal;
using System.ServiceProcess;
using System.Management;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Win32;

internal static class CpuSdk {
    const int Invalid=11, NoService=12, Version=13, InUse=14, Init=15, Range=16,
        Conflict=17, Proposal=18, Readback=19, Uncertain=20, HpRejected=21, NoAC=22, HpAccepted=23;
    static readonly string Root=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),
        @"Intel\Intel(R) Extreme Tuning Utility\Client");
    static readonly uint[] Id={48,47,102};
    static readonly string[] Names={"Turbo Boost Power Max","Turbo Boost Short Power Max","Processor Core IccMax"};
    static bool attempted;
    static bool Host(){
        const string b=@"HKEY_LOCAL_MACHINE\HARDWARE\DESCRIPTION\System\BIOS";
        return (string)Registry.GetValue(b,"BaseBoardProduct",null)=="8E9A" &&
            (string)Registry.GetValue(b,"BIOSVersion",null)=="F.06" &&
            (string)Registry.GetValue(b,"SystemManufacturer",null)=="HP" &&
            ((string)Registry.GetValue(@"HKEY_LOCAL_MACHINE\HARDWARE\DESCRIPTION\System\CentralProcessor\0",
                "ProcessorNameString","")).Trim()=="Intel(R) Core(TM) Ultra 9 290HX Plus";
    }
    static bool Check(string file,string digest){
        using(var h=SHA256.Create())using(var f=File.OpenRead(Path.Combine(Root,file)))
            return BitConverter.ToString(h.ComputeHash(f)).Replace("-","")==digest;
    }
    static bool ClientOpen(){
        return new[]{"PerfTune","XtuUi","XtuUiLauncher","XTUCLI"}.Any(n=>Process.GetProcessesByName(n).Length!=0);
    }
    static bool AC(){return SystemInformation.PowerStatus.PowerLineStatus==PowerLineStatus.Online;}
    static bool Valid(int[] n){
        return n!=null && n.Length==3 && n[0]>=35 && n[0]<=180 && n[1]>=n[0] &&
            n[1]<=210 && n[2]>=200 && n[2]<=320;
    }
    static int Pack(int[] n){return Valid(n)?0x4b000000 | n[0] | (n[1]<<8) | ((n[2]-199)<<16):Range;}
    static object Prop(object obj,string name){return obj.GetType().GetProperty(name).GetValue(obj,null);}
    static bool Success(object result){
        return (bool)result.GetType().GetMethod("op_Implicit",new[]{result.GetType()}).Invoke(null,new[]{result});
    }
    // Only explicit public ITuningLibrary methods. Never contact private transport endpoints.
    static object api;
    static Type contract;
    static object Call(string method,params object[] args){
        return contract.GetMethod(method).Invoke(api,args);
    }
    static object[] Controls(){
        return ((IEnumerable)Call("GetAvailableControls")).Cast<object>().ToArray();
    }
    static int[] Read(object[] all){
        var result=new int[3];
        for(int i=0;i<3;i++){
            object c=all.SingleOrDefault(x=>(uint)Prop(x,"Id")==Id[i]);
            if(c==null || (string)Prop(c,"Name")!=Names[i] || (string)Prop(c,"Units")!=(i==2?"A":"W") ||
                !(bool)Prop(c,"Enabled") || (bool)Prop(c,"ReadOnly") || (bool)Prop(c,"RequiresReboot"))return null;
            decimal v=(decimal)Prop(c,"ActiveValue");
            if(v!=decimal.Truncate(v) || v<1 || v>320)return null;
            result[i]=(int)v;
        }
        return Valid(result)?result:null;
    }
    static bool Unchanged(object[] all,Dictionary<uint,decimal> proposal){
        foreach(var c in all){
            uint id=(uint)Prop(c,"Id");
            decimal expected;
            if(!proposal.TryGetValue(id,out expected))expected=(decimal)Prop(c,"ActiveValue");
            if((decimal)Prop(c,"ProposedValue")!=expected)return false;
        }
        return true;
    }
    static int[] Merge(int[] original,int[] desired,int[] current){
        if(!Valid(original)||!Valid(desired)||!Valid(current))return null; // Preserve unedited values from the newest client read.
        var merged=(int[])current.Clone();
        for(int i=0;i<3;i++)if(original[i]!=desired[i])merged[i]=desired[i];
        return Valid(merged)?merged:null;
    }
    static bool Delta(IEnumerable items,Dictionary<uint,decimal> changes){
        if(items==null)return false;
        var seen=new HashSet<uint>();
        foreach(object c in items){
            decimal n; uint id=(uint)Prop(c,"Id");
            if(!changes.TryGetValue(id,out n) || !seen.Add(id) || (decimal)Prop(c,"Value")!=n ||
                (bool)Prop(c,"RebootRequired") || !(bool)Prop(c,"Enabled"))return false;
        }
        return seen.Count==changes.Count;
    }
    static int Intel(int[] original,int[] desired){
        if(ClientOpen())return InUse;
        if(!Directory.Exists(Root))return NoService;
        using(var svc=new ServiceController("XtuService"))if(svc.Status!=ServiceControllerStatus.Running)return NoService;
        if(!Check("IntelOverclockingSDK.dll","A30ECF7FEB8E24C89B4B84B22FE5D9D0C524E4BA7924543E67603802D0D49F73") ||
            !Check("XtuCommon.dll","2A52C6E9D0EDC2557314238F2CF52FE7A7385545E319C5C973ACCB6DE2CA2727"))return Version;
        var sdk=Assembly.LoadFrom(Path.Combine(Root,"IntelOverclockingSDK.dll"));
        if(!String.Equals(sdk.Location,Path.Combine(Root,"IntelOverclockingSDK.dll"),StringComparison.OrdinalIgnoreCase))return Version;
        var type=sdk.GetType("Intel.Overclocking.SDK.IntelOverclockingLibrary",true);
        var lib=Activator.CreateInstance(type);
        if(!(bool)type.GetMethod("Initialize").Invoke(lib,null) ||
           !(bool)type.GetMethod("PlatformCompatibilityCheck").Invoke(lib,null))return Init;
        contract=sdk.GetType("Intel.Overclocking.SDK.Tuning.ITuningLibrary",true);
        api=Prop(lib,"TuningLib");
        var all=Controls();
        int[] active=Read(all);
        if(active==null)return Range;
        if(desired==null)return Unchanged(all,new Dictionary<uint,decimal>())?Pack(active):InUse;
        var changes=new Dictionary<uint,decimal>();
        if(ClientOpen() || !Unchanged(all,changes) || (bool)contract.GetProperty("IsAutomatedProcessRunning").GetValue(api,null))return InUse;
        int[] next=Merge(original,desired,active);
        if(next==null)return Conflict;
        Type p=sdk.GetType("Intel.Overclocking.SDK.Tuning.ClientTuningProposal",true);
        var list=(IList)Activator.CreateInstance(typeof(List<>).MakeGenericType(p));
        for(int i=0;i<3;i++)if(next[i]!=active[i]){
            var ctl=all.Single(x=>(uint)Prop(x,"Id")==Id[i]);
            var values=(IList<decimal>)Prop(ctl,"SupportedValues");
            if(values==null || !values.Contains(next[i]))return Range;
            if(i==1 && !all.Any(x=>(uint)Prop(x,"Id")==49 && (decimal)Prop(x,"ActiveValue")==1))return Range;
            var item=Activator.CreateInstance(p);
            p.GetProperty("Id").SetValue(item,Id[i],null);
            p.GetProperty("Value").SetValue(item,(decimal)next[i],null);
            list.Add(item);changes.Add(Id[i],next[i]);
        }
        if(changes.Count==0)return Pack(active);
        if(!AC())return NoAC;
        object[] args={list,null,false,false,false};
        try{
            var proposed=Call("ProposeChange",args);
            if((bool)args[2] || !Success(proposed) || !Delta(args[1] as IEnumerable,changes))return Proposal;
            var again=Controls();
            var observed=Read(again);
            if(ClientOpen() || observed==null || !observed.SequenceEqual(active) || !Unchanged(again,changes) || !AC())return Conflict;
            attempted=true;
            if(!Success(Call("ApplyChanges",false)))return Uncertain;
            var after=Read(( (IEnumerable)Call("RescanAvailableControls")).Cast<object>().ToArray());
            if(after==null || !after.SequenceEqual(next))return Readback;
            return Pack(after);
        }finally{
            if(!attempted && !ClientOpen())Call("DiscardChanges");
        }
    }
    static byte[] Packet(int peak){
        if(peak<169 || peak>350)return null;
        byte[] b=new byte[128];b[0]=32;b[2]=(byte)(peak&255);b[3]=(byte)(peak>>8);
        b[6]=b[7]=b[10]=b[11]=255;return b;
    }
    static int Peak(int value){
        byte[] data=Packet(value);
        if(data==null || !AC())return Invalid;
        var scope=new ManagementScope(@"\\.\root\wmi");
        scope.Connect();
        using(var query=new ManagementObjectSearcher(scope,new ObjectQuery("SELECT * FROM hpqBIntM WHERE Active=True")))
        using(var results=query.Get())
        using(var cls=new ManagementClass(scope,new ManagementPath("hpqBDataIn"),null)){
            if(results.Count!=1)return HpRejected;
            foreach(ManagementObject endpoint in results)using(endpoint)
            using(var rec=cls.CreateInstance())
            using(var input=endpoint.GetMethodParameters("hpqBIOSInt0")){
                rec["Sign"]=new byte[]{83,69,67,85};rec["Command"]=(uint)0x20008;
                rec["CommandType"]=(uint)0x37;rec["Size"]=(uint)data.Length;rec["hpqBData"]=data;
                input["InData"]=rec;
                if(!AC())return NoAC;
                attempted=true;
                using(var result=endpoint.InvokeMethod("hpqBIOSInt0",input,null)){
                    var reply=result["OutData"] as ManagementBaseObject;
                    if(reply==null || reply["rwReturnCode"]==null)return Uncertain;
                    return Convert.ToUInt32(reply["rwReturnCode"])==0?HpAccepted:HpRejected;
                }
            }
        }
        return HpRejected;
    }
    static int Test(){
        int[] a={160,160,263},b={155,160,263},c={150,190,283};
        if(Pack(a)!=0x4b40a0a0 || !Merge(a,b,c).SequenceEqual(new[]{155,190,283}) ||
           Merge(a,b,new[]{100,120,283})!=null || Valid(new[]{181,210,320}) ||
           Valid(new[]{160,211,263}) || Valid(new[]{100,150,321}) || Valid(new[]{100,150,199}) ||
           !Valid(new[]{180,210,320}) || Packet(168)!=null || Packet(351)!=null)return 1;
        for(int n=169;n<=350;n++){
            var x=Packet(n);
            if(x.Length!=128 || BitConverter.ToUInt16(x,2)!=n || x[0]!=32 || x[1]!=0 ||
                BitConverter.ToUInt16(x,6)!=65535 || BitConverter.ToUInt16(x,10)!=65535 ||
                x.Where((v,i)=>!new[]{0,2,3,6,7,10,11}.Contains(i)).Any(v=>v!=0))return 2;
        }
        return 0;
    }
    [MTAThread] static int Main(string[] args){
        try{
            if(args.Length==1 && args[0]=="--selftest")return Test();
            if(!new WindowsPrincipal(WindowsIdentity.GetCurrent()).IsInRole(WindowsBuiltInRole.Administrator) || !Host())return Invalid;
            bool read=args.Length==1 && args[0]=="--read";
            bool submit=args.Length==7 && args[0]=="--apply";
            bool peak=args.Length==2 && args[0]=="--pl4";
            if(!read && !submit && !peak)return Invalid;
            int[] n=args.Skip(1).Select(v=>int.Parse(v,System.Globalization.NumberStyles.None)).ToArray();
            if(!read && !AC())return NoAC;
            using(var mutex=new Mutex(false,@"Local\UnifiedTunerCPU461")){
                if(!mutex.WaitOne(0))return InUse;
                try{
                    if(peak)return Peak(n[0]);
                    if(read)return Intel(null,null);
                    int[] from=n.Take(3).ToArray(),to=n.Skip(3).ToArray();
                    if(!Valid(from) || !Valid(to) || from.SequenceEqual(to))return Invalid;
                    return Intel(from,to);
                }finally{mutex.ReleaseMutex();}
            }
        }catch(Exception){return attempted?Uncertain:Init;}
    }
}
