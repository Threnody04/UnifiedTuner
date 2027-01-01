#Requires -Version 5.1
# Query active Windows display targets only. No changes to the display topology.
[CmdletBinding()]param([switch]$Json)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if(!('OmenDisplay.Active' -as [type])){
Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
[assembly:DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
namespace OmenDisplay {
 public static class Active {
   [DllImport("user32.dll")] static extern int GetDisplayConfigBufferSizes(uint flags,out uint n,out uint m);
   [DllImport("user32.dll")] static extern int QueryDisplayConfig(uint flags,ref uint n,[Out] byte[] paths,ref uint m,[Out] byte[] modes,IntPtr topology);
   [DllImport("user32.dll")] static extern int DisplayConfigGetDeviceInfo([In,Out] byte[] data);
   public class Route {
      public string Connector, Source, Target, Monitor;
      public bool Available;
   }
   static byte[] Device(byte[] paths,int offset,int type,int size) {
      byte[] buf=new byte[size];
      BitConverter.GetBytes(type).CopyTo(buf,0);
      BitConverter.GetBytes(size).CopyTo(buf,4);
      Array.Copy(paths,offset,buf,8,12);
      if(type==4) Array.Clear(buf,16,4);
      int rc=DisplayConfigGetDeviceInfo(buf);
      if(rc!=0) throw new Win32Exception(rc);
      return buf;
   }
   static string Adapter(byte[] paths,int off){
      string s=Encoding.Unicode.GetString(Device(paths,off,4,276),20,256);
      Match m=Regex.Match(s,@"VEN_[0-9a-f]{4}&DEV_[0-9a-f]{4}",RegexOptions.IgnoreCase);
      return m.Success ? m.Value.ToUpperInvariant() : "Other/unknown";
   }
   static string Connector(uint type){
      switch(type){
       case 6:return "LVDS";
       case 5:return "HDMI";
       case 10:return "DP";
       case 11:return "eDP";
       case 13:return "Embedded UDI";
       case 0x80000000:return "Internal";
       default:return "Type "+type;
      }
   }
   public static Route[] Read(){
     for(int pass=0;pass<4;pass++){
        uint n,m;
        int rc=GetDisplayConfigBufferSizes(2,out n,out m);
        if(rc!=0) throw new Win32Exception(rc);
        if(n==0 || n>1024 || m>4096) throw new InvalidOperationException("Unexpected display path counts");
        // DISPLAYCONFIG_PATH_INFO = 20 byte source, 48 byte target, 4 byte flags.
        byte[] paths=new byte[72*n];
        byte[] modes=new byte[64*m];
        rc=QueryDisplayConfig(2,ref n,paths,ref m,modes,IntPtr.Zero);
        if(rc==122) continue;
        if(rc!=0) throw new Win32Exception(rc);
        Route[] result=new Route[n];
        for(int i=0;i<n;i++){
           int p=72*i;
           if((BitConverter.ToUInt32(paths,p+68)&1)==0) throw new Exception("Inactive path");
           byte[] target=Device(paths,p+20,2,420);
           uint tech=BitConverter.ToUInt32(paths,p+36);
           if(tech!=BitConverter.ToUInt32(target,24)) throw new Exception("Connector mismatch");
           result[i]=new Route{ Source=Adapter(paths,p), Target=Adapter(paths,p+20),
               Available=BitConverter.ToUInt32(paths,p+60)!=0, Connector=Connector(tech),
               Monitor=Encoding.Unicode.GetString(target,36,128).Split('\0')[0] };
        }
        return result;
     }
     throw new Exception("Unstable display topology");
   }
 }
}
'@
}
$rows=@([OmenDisplay.Active]::Read())
if(!$rows.Count){throw 'No active display paths'}
$result=[pscustomobject]@{Time=(Get-Date).ToString('o');Active=$rows}
if($Json){$result|ConvertTo-Json -Depth 4}else{$result}
