#Requires -Version 5.1
# Query two NVML views of the same driver. No setters, WMI, helper driver or UAC.
[CmdletBinding()]
param([ValidateRange(0,31)][int]$Gpu=0, [switch]$Json)
$ErrorActionPreference='Stop'
if (![Environment]::Is64BitProcess) { throw 'Use 64-bit PowerShell.' }
if (!('NvpwrReadOnly.PowerAudit' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Text;
[assembly: DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
namespace NvpwrReadOnly {
    // NVIDIA nvml.h, nvmlFieldValue_t. Only integer power fields are requested.
    [StructLayout(LayoutKind.Sequential)]
    public struct Field {
        public uint id, scope;
        public long timestamp, latency;
        public int type, status;
        public ulong value;
    }
    public static class PowerAudit {
        [DllImport("nvml.dll")] public static extern int nvmlInit_v2();
        [DllImport("nvml.dll")] public static extern int nvmlShutdown();
        [DllImport("nvml.dll")] public static extern int nvmlDeviceGetHandleByIndex_v2(uint index, out IntPtr gpu);
        [DllImport("nvml.dll")] public static extern int nvmlSystemGetDriverVersion(StringBuilder s,uint n);
        [DllImport("nvml.dll")] public static extern int nvmlDeviceGetName(IntPtr gpu,StringBuilder s,uint n);
        [DllImport("nvml.dll")] public static extern int nvmlDeviceGetVbiosVersion(IntPtr gpu,StringBuilder s,uint n);
        [DllImport("nvml.dll")] public static extern int nvmlDeviceGetPowerManagementLimitConstraints(IntPtr gpu,out uint min,out uint max);
        [DllImport("nvml.dll")] public static extern int nvmlDeviceGetPowerManagementLimit(IntPtr gpu,out uint request);
        [DllImport("nvml.dll")] public static extern int nvmlDeviceGetFieldValues(IntPtr gpu,int count,[In,Out] Field[] fields);
        [DllImport("nvml.dll")] private static extern IntPtr nvmlErrorString(int status);
        public static string Error(int status) {return Marshal.PtrToStringAnsi(nvmlErrorString(status));}
        public static Field[] Limits(IntPtr gpu,uint scope) {
            if(Marshal.SizeOf(typeof(Field))!=40) throw new InvalidOperationException("Field ABI");
            // Field scope 2 is GPU base. It is distinct from the setter's power scope enum.
            uint[] ids=scope>=2 ? new uint[]{187,188,189,190} : new uint[]{187,188,189,190,192};
            Field[] a=new Field[ids.Length];
            for(int i=0;i<a.Length;i++) {a[i].id=ids[i];a[i].scope=scope;a[i].status=-1;}
            int rc=nvmlDeviceGetFieldValues(gpu,a.Length,a);
            for(int i=0;i<a.Length;i++) {
                if(rc!=0) a[i].status=rc;
                else if(a[i].id!=ids[i] || a[i].scope!=scope) throw new InvalidOperationException("Unexpected field");
            }
            return a;
        }
    }
}
'@
}
$api=[NvpwrReadOnly.PowerAudit]
function Assert-NvmlResult([int]$Code) {
    if($Code -ne 0) {throw "NVML $Code ($($api::Error($Code)))"}
}
Assert-NvmlResult ($api::nvmlInit_v2())
try {
    $handle=[IntPtr]::Zero
    Assert-NvmlResult ($api::nvmlDeviceGetHandleByIndex_v2($Gpu,[ref]$handle))
    $name=[Text.StringBuilder]::new(128)
    $driver=[Text.StringBuilder]::new(128)
    $vbios=[Text.StringBuilder]::new(128)
    Assert-NvmlResult ($api::nvmlDeviceGetName($handle,$name,128))
    Assert-NvmlResult ($api::nvmlSystemGetDriverVersion($driver,128))
    Assert-NvmlResult ($api::nvmlDeviceGetVbiosVersion($handle,$vbios,128))
    [uint32]$low=0; [uint32]$high=0; [uint32]$request=0
    $rangeRc=$api::nvmlDeviceGetPowerManagementLimitConstraints($handle,[ref]$low,[ref]$high)
    $requestRc=$api::nvmlDeviceGetPowerManagementLimit($handle,[ref]$request)
    # NVIDIA's field-value docs specify 2 for GPU base. The separate power scope
    # enumeration uses 3. Record both raw outcomes without treating either as GPU MAX.
    $scopes=[ordered]@{GPU=0;Module=1;GPUBaseField2=2;Scope3Check=3}
    $fields=@{187='Minimum';188='Maximum';189='Default';190='Enforced';192='Requested'}
    $rows=foreach ($scope in $scopes.Keys) {
        foreach ($f in $api::Limits($handle,$scopes[$scope])) {
            $mw=$null
            $status=$api::Error($f.status)
            if ($f.status -eq 0) {
                if ($f.type -in 1,2,3 -and $f.value -lt [uint32]::MaxValue) { $mw=$f.value }
                else { $status="Unexpected type or sentinel ($($f.type))" }
            }
            [pscustomobject]@{Scope=$scope; Field=$fields[[int]$f.id]; MilliWatts=$mw; Code=$f.status; Status=$status}
        }
    }
    $maxField=($rows | Where-Object { $_.Scope -eq 'GPU' -and $_.Field -eq 'Maximum' }).MilliWatts
    $target=if($rangeRc -or !$high -or $low -gt $high -or $high -eq [uint32]::MaxValue){'Unknown'}
        elseif($null -ne $maxField -and $high -ne $maxField){'Conflicting limits; refresh'}
        elseif($high -lt 250000 -or $low -gt 250000){'Outside NVML range'}
        else{'Within range, write and sustained draw unverified'}
    $result=[pscustomobject]@{
        Timestamp=(Get-Date).ToString('o'); GPU=$name.ToString(); Driver=$driver.ToString(); VBIOS=$vbios.ToString()
        RangeCode=$rangeRc; MinMw=$(if(!$rangeRc){$low}else{$null}); MaxMw=$(if(!$rangeRc){$high}else{$null})
        RequestCode=$requestRc; RequestMw=$(if(!$requestRc){$request}else{$null})
        Target250W=$target
        Fields=@($rows)
    }
} finally { $null=$api::nvmlShutdown() }
if($Json){$result | ConvertTo-Json -Depth 4}
else { $result | Format-List * -ExcludeProperty Fields; $result.Fields | Format-Table -AutoSize }
