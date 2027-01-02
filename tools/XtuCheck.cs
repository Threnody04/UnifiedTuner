using System;
using System.Linq;
using System.IO;
using System.Reflection;
using System.Runtime.CompilerServices;
using Intel.Overclocking.SDK;
// .NET Framework x64, compile against the installed Intel XTU Client SDK only.
// No proposal, write, boot preference, reset or service-management calls.
class XtuCheck {
    static string root = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),@"Intel\Intel(R) Extreme Tuning Utility\Client");
    [MTAThread] static int Main() {
        if (System.Diagnostics.Process.GetProcessesByName("PerfTune").Length != 0) return 7;
        AppDomain.CurrentDomain.AssemblyResolve += (s,e) => {
            var name = new AssemblyName(e.Name).Name;
            if(name.IndexOfAny(Path.GetInvalidFileNameChars())>=0)return null;
            string p=Path.Combine(root,name+".dll");
            return File.Exists(p)?Assembly.LoadFrom(p):null;
        };
        try { return Probe(); }
        catch(Exception e){Console.Error.WriteLine(e.GetBaseException().Message);return 4;}
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    static int Probe(){
        var sdk = new IntelOverclockingLibrary();
        Console.WriteLine("Initialize {0}",sdk.GetType().Assembly.FullName);
        if(!sdk.Initialize()){Console.Error.WriteLine("XTU Initialize failed");return 2;}
        Console.WriteLine("Platform {0}",sdk.PlatformCompatibilityCheck());
        var controls=sdk.TuningLib.GetAvailableControls();
        Console.WriteLine("Count {0}",controls.Count);
        foreach(var c in controls.Where(c=> new uint[]{47,48,49,50,66,84,102}.Contains(c.Id) ||
                System.Text.RegularExpressions.Regex.IsMatch(c.Name??"", "Power|Icc|Current|PL4|TDP",System.Text.RegularExpressions.RegexOptions.IgnoreCase)))
            Console.WriteLine("{0} {1} {2} active={3} pending={4} enabled={5} ro={6} reboot={7} range={8}..{9}",c.Id,c.Name,c.Units,c.ActiveValue,c.ProposedValue,c.Enabled,c.ReadOnly,c.RequiresReboot,c.SupportedValues==null?0:c.SupportedValues.FirstOrDefault(),c.SupportedValues==null?0:c.SupportedValues.LastOrDefault());
        return 0;
    }
}
