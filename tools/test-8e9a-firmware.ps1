#Requires -Version 5.1
# Read-only, specific to HP 8E9A / Blackwell 2C58. No firmware tools or setters.
# Uses NVIDIA BIT v1.00, BIOSDATA v2 and BIT_PERF_PTRS v2. See docs/8E9A-F06.zh-CN.md.
[CmdletBinding()]
param(
    [string]$Rom,
    [string]$BiosPackage,
    [switch]$CompareLive,
    [switch]$Json
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if (!$PSBoundParameters.ContainsKey('Rom')) {
    $Rom = Join-Path $PSScriptRoot '..\references\8E9A\RTX5090_98.03.84.00.26.rom'
}
if (!$PSBoundParameters.ContainsKey('BiosPackage')) {
    $BiosPackage = Join-Path $PSScriptRoot '..\references\8E9A\F.06 Rev.A.exe'
}
$source = Get-Item -LiteralPath $Rom
if ($source.Length -lt 65536 -or $source.Length -gt 16MB) { throw 'Unexpected ROM size' }
$bytes = [IO.File]::ReadAllBytes($source.FullName)
function Read-U16([int]$At) { [BitConverter]::ToUInt16($bytes,$At) }
function Read-U32([int]$At) { [BitConverter]::ToUInt32($bytes,$At) }
function Test-ByteSum([int]$At,[int]$Length) {
    $sum = 0
    for ($i=0; $i -lt $Length; ++$i) { $sum += $bytes[$At+$i] }
    return (($sum -band 255) -eq 0)
}
$images = @(for ($start=0; $start+26 -le $bytes.Length; $start+=512) {
    if ((Read-U16 $start) -ne 0xAA55) { continue }
    $pcir = $start + (Read-U16 ($start+24))
    if ($pcir+24 -gt $bytes.Length -or (Read-U32 $pcir) -ne 0x52494350) { continue }
    $length = (Read-U16 ($pcir+16))*512
    if (!$length -or $start+$length -gt $bytes.Length -or $pcir+24 -gt $start+$length) {
        throw 'Incomplete PCI structure'
    }
    [pscustomobject]@{ Start=$start; Length=$length; Header=$pcir
        Vendor=(Read-U16 ($pcir+4)); Device=(Read-U16 ($pcir+6)); Type=$bytes[$pcir+20] }
})
$legacy = @($images | Where-Object { $_.Vendor -eq 0x10DE -and $_.Type -eq 0 })
if ($legacy.Count -ne 1 -or $legacy[0].Device -ne 0x2C58) { throw 'Expected one NVIDIA 2C58 legacy image' }
$gpu = $legacy[0]
$base = $gpu.Start
$end = $base + $gpu.Length
if (!(Test-ByteSum $base $gpu.Length)) { throw 'Invalid legacy image checksum' }
$npde = $gpu.Header+32
if ($npde+20 -gt $end -or (Read-U32 $npde) -ne 0x4544504E -or
    (Read-U16 ($npde+16)) -ne 0x103C -or (Read-U16 ($npde+18)) -ne 0x8E9A) {
    throw 'Unexpected HP subsystem identity'
}
$uefi = @($images | Where-Object { $_.Start -eq $end -and $_.Type -eq 3 })
if ($uefi.Count -ne 1) { throw 'Missing following UEFI image' }
$headers = @(for ($n=$base; $n+12 -le $end; ++$n) {
    if ($bytes[$n] -eq 255 -and (Read-U16 $n) -eq 0xB8FF -and
        (Read-U32 ($n+2)) -eq 0x00544942) { $n }
})
if ($headers.Count -ne 1) { throw 'Expected one BIT header' }
$bit = $headers[0]
if ((Read-U16 ($bit+6)) -ne 0x100 -or $bytes[$bit+8] -ne 12 -or $bytes[$bit+9] -ne 6 -or
    !(Test-ByteSum $bit 12)) { throw 'Bad BIT header or checksum' }
$tokens = @{}
for ($i=0; $i -lt $bytes[$bit+10]; ++$i) {
    $at = $bit+12+6*$i
    if ($at+6 -gt $end) { throw 'Truncated BIT token' }
    $key = [string][char]$bytes[$at]
    if ($key -cnotin 'P','B') { continue }
    $size = Read-U16 ($at+2)
    $data = $base+(Read-U16 ($at+4))
    if ($tokens.ContainsKey($key) -or $bytes[$at+1] -ne 2 -or $data+$size -gt $end -or
        ($key -ceq 'P' -and $size -lt 48) -or $size -lt 5) { throw 'Unexpected BIT token structure' }
    $tokens[$key] = $data
}
if (!$tokens.P -or !$tokens.B) { throw 'Missing P/B token' }
$v = $tokens.B
$version = '{0:X2}.{1:X2}.{2:X2}.{3:X2}.{4:X2}' -f $bytes[$v+3],$bytes[$v+2],$bytes[$v+1],$bytes[$v],$bytes[$v+4]
if (![Text.Encoding]::ASCII.GetString($bytes,$base,$gpu.Length).Contains("Version $version")) {
    throw 'BIT and version banner disagree'
}
# PERF_PTRS field 12 points past the legacy image; compensate for the intervening UEFI image.
$relative = Read-U32 ($tokens.P+44)
if ($relative -le $gpu.Length -or $relative -ge $bytes.Length) { throw 'Unexpected policy pointer' }
$table = $base+$relative+$uefi[0].Length
if ($table+56 -gt $bytes.Length -or $bytes[$table] -ne 0x40 -or
    $bytes[$table+1] -ne 56 -or $bytes[$table+2] -ne 102) { throw 'Unsupported policy layout' }
$count = $bytes[$table+3]
$index = $bytes[$table+23]
if ($index -ne 2 -or $index -ge $count -or $table+56+102*$count -gt $bytes.Length) {
    throw 'Invalid notebook policy selector or length'
}
$row = $table+56+102*$index
if ($bytes[$row] -ne 1) { throw 'Unexpected policy type' }
$minimum = Read-U32 ($row+13)
$default = Read-U32 ($row+17)
$maximum = Read-U32 ($row+21)
$baseMw = Read-U32 ($row+73)
if (!$minimum -or $minimum -gt $default -or $default -gt $baseMw -or
    $baseMw -gt $maximum -or $maximum -gt 500000) { throw 'Implausible notebook power values' }
$ids = @($images | Where-Object Vendor -eq 0x10DE | ForEach-Object { '{0:X4}' -f $_.Device } | Sort-Object -Unique)
$result = [ordered]@{
    File=$source.Name; Sha256=(Get-FileHash -LiteralPath $source.FullName).Hash
    Vbios=$version; Pci='10DE:2C58'; Subsystem='103C:8E9A'; NvidiaImageDeviceIds=$ids
    LegacyChecksum='OK'; BitHeaderChecksum='OK'; TableVersion='0x40'; Records=$count
    MinimumMw=$minimum; DefaultMw=$default; BaseTgpMw=$baseMw; MaximumMw=$maximum
    MaxMinusBaseMw=$maximum-$baseMw; WithinTable250W=($minimum -le 250000 -and $maximum -ge 250000)
}
if ($BiosPackage) {
    $pkg = Get-Item -LiteralPath $BiosPackage
    $sig = Get-AuthenticodeSignature -LiteralPath $pkg.FullName
    $result.BiosPackage = [ordered]@{Name=$pkg.Name; Version=([string]$pkg.VersionInfo.ProductVersion).Trim()
        Signature=[string]$sig.Status; Signer=$(if($sig.SignerCertificate){$sig.SignerCertificate.Subject})
        Sha256=(Get-FileHash -LiteralPath $pkg.FullName).Hash}
}
if ($CompareLive) {
    $board = Get-ItemProperty -LiteralPath 'HKLM:\HARDWARE\DESCRIPTION\System\BIOS'
    $smi = Join-Path $env:SystemRoot 'System32\nvidia-smi.exe'
    $lines = @(& $smi '--query-gpu=pci.device_id,pci.sub_device_id,driver_version,vbios_version,power.min_limit,power.default_limit,power.max_limit' '--format=csv,noheader,nounits')
    if ($LASTEXITCODE -ne 0 -or $lines.Count -ne 1) { throw 'Need exactly one NVIDIA GPU and successful nvidia-smi query' }
    $f = $lines[0] -split ',\s*'
    if ($f.Count -ne 7 -or $board.BaseBoardProduct -ne '8E9A' -or $f[0] -ne '0x2C5810DE' -or
        $f[1] -ne '0x8E9A103C' -or $f[3] -ne $version) { throw 'ROM / current device identity mismatch' }
    $live = @(foreach ($value in $f[4..6]) { [int]([decimal]::Parse($value,[cultureinfo]::InvariantCulture)*1000) })
    $result.Live = [ordered]@{ Bios=$board.BIOSVersion; Driver=$f[2]; Vbios=$f[3]
        MinimumMw=$live[0]; DefaultMw=$live[1]; MaximumMw=$live[2]
        MatchesTable=($live[0] -eq $minimum -and $live[1] -eq $default -and $live[2] -eq $maximum) }
}
if ($Json) { $result | ConvertTo-Json -Depth 4 } else { [pscustomobject]$result }
