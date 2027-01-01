#Requires -Version 5.1
# Only reads cached Windows ACPI tables and a local ROM. No AML execution.
# Branches and field units are documented in docs/8E9A-ACPI.zh-CN.md.
[CmdletBinding()]
param([string]$Snapshot,[switch]$Json)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'

function Read-VerifiedTable([string]$Slot,[string]$Digest) {
    $keys=@(Get-ChildItem -LiteralPath "HKLM:\HARDWARE\ACPI\$Slot" -Recurse |
        Where-Object { $_.Property -contains '00000000' })
    if ($keys.Count -ne 1) {throw "Missing or ambiguous table $Slot"}
    $data=[byte[]]$keys[0].GetValue('00000000')
    $signature=if ($Slot -eq 'DSDT') {'DSDT'} else {'SSDT'}
    if ($data.Length -lt 36 -or [Text.Encoding]::ASCII.GetString($data,0,4) -cne $signature -or
        [BitConverter]::ToUInt32($data,4) -ne $data.Length -or
        ([Linq.Enumerable]::Sum([int[]]$data) % 256) -ne 0) {throw "Invalid table $Slot"}
    $sha=[Security.Cryptography.SHA256]::Create()
    try { $hash=[BitConverter]::ToString($sha.ComputeHash($data)).Replace('-','') }
    finally { $sha.Dispose() }
    if ($hash -ne $Digest) { throw "Unreviewed $Slot ($hash). Do not reuse the F.06 offsets." }
    return ,$data
}

function Read-ModeBranch([byte[]]$Data,[int]$At,[int]$Mode) {
    # Reviewed If (NVXX == 4) with four consecutive Store (constant, NameSeg) operations.
    if ($Data[$At] -ne 0xA0 -or [Text.Encoding]::ASCII.GetString($Data,$At+9,4) -cne 'NVXX' -or
        $Data[$At+14] -ne 4) {throw "Wrong NVXX branch at $At"}
    $end=$At+1+$Data[$At+1]
    $p=$At+15
    $fields=@{}
    foreach ($name in 'ACBT','AMAT','AMIT','ATPP') {
        if ($Data[$p] -ne 0x70) {throw 'Expected Store'}
        $p++
        switch ([int]$Data[$p]) {
            0  { $value=0; $p++ }
            10 { $value=[int]$Data[$p+1]; $p+=2 }
            11 { $value=[int][BitConverter]::ToUInt16($Data,$p+1); $p+=3 }
            default {throw 'Unexpected integer format'}
        }
        if ([Text.Encoding]::ASCII.GetString($Data,$p,4) -cne $name) {throw "Expected $name"}
        $p+=4
        if ($name -eq 'AMIT' -and $value -ge 32768) { $value-=65536 }
        $fields[$name]=$value
    }
    if ($p -ne $end) {throw 'Branch length mismatch'}
    [pscustomobject]@{
        ModeLowNibble=$Mode; Offset=$At; Raw=$fields
        CtgpOffsetMw=125*$fields.ACBT
        BoostUpperDeltaMw=125*$fields.AMAT
        BoostLowerDeltaMw=125*$fields.AMIT
        AtppTermMw=125*$fields.ATPP
    }
}

$board=Get-ItemProperty -LiteralPath 'HKLM:\HARDWARE\DESCRIPTION\System\BIOS'
if ($board.BaseBoardProduct -ne '8E9A' -or $board.BIOSVersion -ne 'F.06') {throw 'Expected 8E9A F.06'}
$hashes=[ordered]@{
    DSDT='C8E9511FA0D8D5424E526103BEFA4A8FBE00F6DC56A3D8710D27D8DA475C5D36'
    SSDE='87EB5F91FEE570467D6E17EFA6B57BD337638152BCCE16D08C8FE181249A5331'
    SSDO='FECE5F7014E9541ADE45AE6F23675EC8643159D8A399CE95ED881DB816D5D22B'
}
$dsdt=Read-VerifiedTable DSDT $hashes.DSDT
$null=Read-VerifiedTable SSDE $hashes.SSDE
$npcf=Read-VerifiedTable SSDO $hashes.SSDO
$subsystem='0x{0:X8}' -f [BitConverter]::ToUInt32($dsdt,205016)
$device='0x{0:X4}10DE' -f [BitConverter]::ToUInt16($dsdt,207584)
$variant=$dsdt[207588]
if ($subsystem -ne '0x8E9A103C' -or $device -ne '0x2C5810DE' -or $variant -ne 4) {throw 'GPU branch mismatch'}
$rom=& (Join-Path $PSScriptRoot 'test-8e9a-firmware.ps1') -BiosPackage ''
if ($rom.Sha256 -ne 'E14EE054DCA417B46F5152A46FDEF10CA1EAAFBE7CDA1E4CDCCF8BC780CADA02') {throw 'Unreviewed ROM'}
$modes=@(
    Read-ModeBranch $npcf 21779 0
    Read-ModeBranch $npcf 21979 1
    Read-ModeBranch $npcf 22365 4
)
# This is a conditional prediction, not the current MODE, DTGP or a writable range.
$base=$rom.DefaultMw+$modes[1].CtgpOffsetMw
$low=$base+$modes[1].BoostLowerDeltaMw
$high=$base+$modes[1].BoostUpperDeltaMw
$comparison=$null
if ($Snapshot) {
    $saved=Get-Content -LiteralPath $Snapshot -Raw | ConvertFrom-Json
    if ($saved.Board -ne $board.BaseBoardProduct -or $saved.BIOS -ne $board.BIOSVersion -or
        $saved.Device -ne $device -or $saved.Subsystem -ne $subsystem -or $saved.Driver -ne '621.47' -or
        $saved.VBIOS -ne $rom.Vbios -or $saved.Rom.Sha256 -ne $rom.Sha256 -or !$saved.Readings.Count) {
        throw 'Incompatible PCF snapshot'
    }
    $comparison=@(foreach ($sample in $saved.Readings) {
        if ($sample.AcLine -ne 'Online' -or $sample.PCF.Controllers.Count -ne 1) {throw 'Need AC and one controller'}
        $row=$sample.PCF.Controllers[0]
        if ($row.Valid -ne $true -or $row.Status -ne 0) {throw 'Invalid controller data'}
        [pscustomobject]@{
            Start=$sample.Start
            PcfTripleMatches=($row.MinGpuMw -eq $low -and $row.DefaultGpuMw -eq $base -and $row.MaxGpuMw -eq $high)
            NvmlMaxMatches=($sample.NvmlMaxW -eq ($high/1000))
            EnforcedW=$sample.NvmlEnforcedW
            EnforcedMatchesPrediction=($null -ne $sample.NvmlEnforcedW -and $sample.NvmlEnforcedW -eq ($high/1000))
            BoostStatus=$sample.PCF.BoostStatus
            DynamicBoost=$sample.PCF.DynamicBoost
            BoostConfirmedOn=($sample.PCF.BoostStatus -eq 0 -and $sample.PCF.DynamicBoost -is [bool] -and $sample.PCF.DynamicBoost)
            PlatformTargetMw=$row.PlatformTargetMw
        }
    })
}
$result=[pscustomobject]@{
    Board=$board.BaseBoardProduct; BIOS=$board.BIOSVersion; TableHashes=$hashes
    RomSha256=$rom.Sha256; DeviceBranch=$device; SubsystemBranch=$subsystem; NVXX=$variant
    GpsvInitialByte=$npcf[2814]; OghpOneBranches=$modes
    PredictionForMode1Ctgp1Dtgp1=[ordered]@{
        RomDefaultMw=$rom.DefaultMw; MinMw=$low; DefaultMw=$base; MaxMw=$high
        MatchesRomBaseAndMax=($base -eq $rom.BaseTgpMw -and $high -eq $rom.MaximumMw)
    }
    ComparedReadings=$comparison
}
if ($Json) {$result | ConvertTo-Json -Depth 7} else {$result}
