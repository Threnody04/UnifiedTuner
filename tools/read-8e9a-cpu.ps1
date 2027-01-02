#Requires -Version 5.1
# Run from an elevated Windows PowerShell. HP GetPowerData only, no Set method.
[CmdletBinding()]
param()
$ErrorActionPreference='Stop'
$bios=Get-ItemProperty 'HKLM:\HARDWARE\DESCRIPTION\System\BIOS'
if ($bios.BaseBoardProduct -ne '8E9A' -or $bios.BIOSVersion -ne 'F.06') {throw 'Expected 8E9A F.06'}
$cpu=(Get-ItemProperty 'HKLM:\HARDWARE\DESCRIPTION\System\CentralProcessor\0').ProcessorNameString.Trim()
if ($cpu -ne 'Intel(R) Core(TM) Ultra 9 290HX Plus') {throw 'Unexpected processor'}
$instances=@(Get-CimInstance -Namespace root/wmi -ClassName hpqBIntM | Where-Object Active)
if ($instances.Count -ne 1) {throw 'Expected a single active HP WMI instance'}
$inputRecord=New-CimInstance -Namespace root/wmi -ClassName hpqBDataIn -ClientOnly -Property @{
    Command=[uint32]0x20008
    CommandType=[uint32]0x2A
    Sign=[byte[]](83,69,67,85)
    Size=[uint32]0
    hpqBData=[byte[]](0,0,0,0)
}
$reply=Invoke-CimMethod -InputObject $instances[0] -MethodName hpqBIOSInt128 -Arguments @{InData=$inputRecord} -OperationTimeoutSec 5
if ($null -eq $reply.OutData -or $null -eq $reply.OutData.rwReturnCode -or $reply.OutData.rwReturnCode -ne 0) {
    throw "GetPowerData unsuccessful, HP status $($reply.OutData.rwReturnCode)"
}
$bytes=[byte[]]$reply.OutData.Data
if ($bytes.Length -ne 128) {throw 'Unexpected GetPowerData size'}
[pscustomobject]@{ Board=$bios.BaseBoardProduct; Bios=$bios.BIOSVersion; Source='0x20008/0x2A'; Time=(Get-Date).ToString('s'); RawPrefix=($bytes[0..31] -join ','); Length=$bytes.Length }
