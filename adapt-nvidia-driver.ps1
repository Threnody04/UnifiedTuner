#Requires -Version 5.1
<#
.SYNOPSIS
    Adapts NvpwrControl's kernel power backend to the NVIDIA driver installed on
    this machine.

.DESCRIPTION
    Nvpwr.sys resolves the live NVIDIA power-policy objects in three layers
    (see "BUILD-AGNOSTIC RESOLUTION" in driver\driver.c):

      Layer 1  PE identity   (TimeDateStamp + SizeOfImage) must be listed in
                             g_KnownBuilds, otherwise every IOCTL fails closed
                             and the GUI/CLI report "UNSUPPORTED NVIDIA DRIVER"
                             (state WRONG_BUILD, detail NvpwrDetailUnsupportedBuild).
      Layer 2  signature scan  five audited byte patterns must each resolve to
                             exactly one match inside an executable section.
      Layer 3  layout check    four struct offsets encoded as immediates inside
                             those matched instructions must equal the values the
                             driver was compiled with.

    Layer 2 and Layer 3 are build-agnostic: they already work for a driver
    release that only shifts code around. Layer 1 is the only part that needs to
    learn a new release. This script therefore

      1. reads the PE identity of the installed nvlddmkm.sys,
      2. mirrors the driver's own Layer 2 signature resolution and Layer 3 layout
         self-check against that image,
      3. reports whether the pairing is already adapted, and
      4. with -Apply, appends (or corrects) exactly one g_KnownBuilds row and
         nothing else.

    The version table is only written with -Apply, and no offset is ever guessed: if
    a signature stops resolving uniquely or a layout immediate differs from the
    compiled-in value, the adaptation is REFUSED, because in that case a table
    row alone is not sufficient and the anchors/layout need a human audit.

    Optional stages, in order: -Apply, then -Build (rebuild + re-sign the driver
    with the project's own build.ps1), then -Install (create/update the Nvpwr
    kernel service), then -RestartDevice (PnP restart of the NVIDIA display
    device). -Install/-RestartDevice require an elevated prompt.

.PARAMETER DriverPath
    Explicit nvlddmkm.sys. Otherwise use the registered service path and
    compare its file version with nvidia-smi when available.

.PARAMETER Apply
    Insert the checked identity into driver\known_builds.h.

.PARAMETER Tag
    Optional expected version. Must match the selected file.

.PARAMETER PassThru
    Return the registered version to build.ps1 after the static checks.

.PARAMETER Build
    Run build.ps1 (rebuilds GUI/CLI/driver, re-signs Nvpwr.sys, repackages dist).

.PARAMETER Install
    Install or update the Nvpwr demand-start kernel service and point it at
    dist\Nvpwr.sys. Requires TESTSIGNING (Secure Boot off) for the signed test
    driver to load; the script never changes boot configuration.

.PARAMETER RestartDevice
    Run restart-nvidia-device.ps1 -Yes to apply the new driver. The screen can
    go black for a few seconds.

.PARAMETER Force
    Replace an existing row that carries the same TimeDateStamp but a different
    SizeOfImage/Tag.

.PARAMETER Yes
    Skip the confirmation prompt of -Install.

.EXAMPLE
    .\adapt-nvidia-driver.ps1
    Read-only: shows whether the installed NVIDIA build is already supported and
    whether its signatures/layout still match.

.EXAMPLE
    .\adapt-nvidia-driver.ps1 -Apply
    Adapts driver\known_builds.h to the installed NVIDIA build. Rebuild afterwards.

.EXAMPLE
    .\adapt-nvidia-driver.ps1 -Apply -Build -Install -RestartDevice
    Full automatic adaptation, run from an elevated prompt.

.NOTES
    The signature bytes, the four immediates and the compiled-in OFF_* values
    below are mirrors of driver\driver.c. They must be updated together with that
    file; the script refuses to run if the table anchor or the mirrored patterns
    cannot be found in the source.
#>
[CmdletBinding()]
param(
    [string] $DriverPath,
    [ValidatePattern('^[0-9]{3}\.[0-9]{2}$')][string] $Tag,
    [switch] $PassThru,
    [switch] $Apply,
    [switch] $Build,
    [switch] $Install,
    [switch] $RestartDevice,
    [switch] $Force,
    [switch] $Yes
)

$ErrorActionPreference = 'Stop'
$ProgressPreference    = 'SilentlyContinue'
if ($PassThru -and ($Build -or $Install -or $RestartDevice)) { throw 'PassThru cannot deploy.' }

# --- project layout ----------------------------------------------------------

$script:ProjectRoot  = if ($PSScriptRoot) { $PSScriptRoot } else { (Get-Location).Path }
$script:DriverSource = Join-Path $script:ProjectRoot 'driver\known_builds.h'
$script:BuildScript  = Join-Path $script:ProjectRoot 'build.ps1'
$script:DistDir      = Join-Path $script:ProjectRoot 'dist'
$script:DistDriver   = Join-Path $script:DistDir 'Nvpwr.sys'
$script:DistCtl      = Join-Path $script:DistDir 'NvpwrCtl.exe'
$script:RestartScript = Join-Path $script:ProjectRoot 'restart-nvidia-device.ps1'

. (Join-Path $script:ProjectRoot 'tools\build-table.ps1')

# Mirrors the compiled-in OFF_* constants of driver\driver.c.
$script:LayoutExpected = [ordered]@{
    MajorPowerRoot = 0x25B0
    RootInit       = 0x3D10
    RootUpper      = 0x3D24
    GlobalGpuTable = 0x0208
}

# Mirrors g_Sig* of driver\driver.c. ImmediateOffset is the byte offset of the
# struct-offset immediate inside the matched instruction, as documented in
# ValidateLayoutImmediates.
$script:Signatures = @(
    [pscustomobject]@{
        Name    = 'GpuRegistryTail'
        Bytes   = [byte[]]@(0x44, 0x8B, 0xD9, 0x4C, 0x8B, 0x88, 0x08, 0x02, 0x00, 0x00)
        Role    = 'locates the function loading the NVIDIA global GPU state'
    }
    [pscustomobject]@{
        Name    = 'UpperLoad'
        Bytes   = [byte[]]@(0x44, 0x8B, 0x8B, 0x24, 0x3D, 0x00, 0x00)
        Role    = 'loads root+0x3D24 (UPPER)'
    }
    [pscustomobject]@{
        Name    = 'F7Record'
        Bytes   = [byte[]]@(0x66, 0xC7, 0x44, 0x24, 0x48, 0xF7, 0x03)
        Role    = 'writes the F7 policy record'
    }
    [pscustomobject]@{
        Name    = 'SetAmount'
        Bytes   = [byte[]]@(0x48, 0x83, 0xEC, 0x38, 0x48, 0x8B, 0x81, 0xB0, 0x25, 0x00, 0x00,
                            0x44, 0x8B, 0xC2, 0x80, 0xB8, 0x10, 0x3D, 0x00, 0x00, 0x00)
        Role    = 'native dynamic-amount setter'
    }
    [pscustomobject]@{
        Name    = 'SetEligibility'
        Bytes   = [byte[]]@(0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x81, 0xB0, 0x25, 0x00, 0x00,
                            0x80, 0xB8, 0x10, 0x3D, 0x00, 0x00, 0x00)
        Role    = 'native eligibility setter + generator'
    }
)

# Keep offline checks in sync with the driver. Refuse a stale script before
# it can register an identity against a different set of compile-time values.
function Assert-NvpwrSourceConsistency {
    $source = [IO.File]::ReadAllText((Join-Path $script:ProjectRoot 'driver\driver.c'))
    $fields = @{
        MajorPowerRoot = 'OFF_MAJOR_POWER_ROOT'
        RootInit = 'OFF_ROOT_INIT'
        RootUpper = 'OFF_ROOT_UPPER'
        GlobalGpuTable = 'OFF_GLOBAL_GPU_TABLE'
    }
    foreach ($key in $fields.Keys) {
        $pattern = '(?m)^#define\s+' + $fields[$key] + '\s+(0x[0-9a-fA-F]+)u\s*$'
        $match = [regex]::Match($source, $pattern)
        if (!$match.Success -or (ConvertFrom-HexU32 $match.Groups[1].Value) -ne $script:LayoutExpected[$key]) {
            throw "Layout definition changed: $key. Review driver and adaptation script together."
        }
    }
    foreach ($sig in $script:Signatures) {
        $name = if ($sig.Name -eq 'SetEligibility') { 'SetElig' } else { $sig.Name }
        $match = [regex]::Match($source, 'g_Sig' + $name + '\[\]\s*=\s*\{([^}]+)\};')
        $expected = ($sig.Bytes | ForEach-Object { '0x{0:X2}' -f $_ }) -join ','
        if (!$match.Success -or ($match.Groups[1].Value -replace '\s','') -ne $expected) {
            throw "Signature definition changed: $name. Review driver and adaptation script together."
        }
    }
}

# --- output helpers ----------------------------------------------------------

function Write-Head { param([string] $Text) Write-Host ''; Write-Host "=== $Text ===" -ForegroundColor Cyan }
function Write-Pass { param([string] $Text) Write-Host $Text -ForegroundColor Green }
function Write-Bad  { param([string] $Text) Write-Host $Text -ForegroundColor Red }
function Write-Warn { param([string] $Text) Write-Host $Text -ForegroundColor Yellow }
function Write-Note { param([string] $Text) Write-Host $Text -ForegroundColor DarkGray }

function Test-Elevated {
    $id = [Security.Principal.WindowsIdentity]::GetCurrent()
    return ([Security.Principal.WindowsPrincipal]::new($id)).IsInRole(
        [Security.Principal.WindowsBuiltInRole]::Administrator)
}

function Format-Hex32 { param([uint32] $Value) return ('0x{0:X8}' -f $Value) }

# Windows PowerShell 5.1 parses the literal 0xFFFFFFFF as the Int32 value -1, and
# converting that to UInt32 throws. Every 32-bit value therefore goes through an
# explicit Int64 conversion.
function ConvertTo-U32 {
    param([Parameter(Mandatory)] $Value)
    return [uint32] ([int64] $Value -band 0xFFFFFFFFL)
}

$script:U32Max = [uint32] 4294967295

# --- PE reader + signature scanner -------------------------------------------
#
# Kept in C# for one reason: a 110 MB image is scanned byte-wise and a pure
# PowerShell loop over it is minutes of work instead of milliseconds.
#
# The section walk reproduces ForEachSection() in driver\driver.c: virtual size
# (falling back to raw size), clamped to SizeOfImage, executable flag from
# IMAGE_SCN_MEM_EXECUTE. One documented difference: the driver scans the MAPPED
# image, this scans the FILE, so a pattern that lies in a section tail that has
# no raw data on disk would be visible to the driver but not here. Those tails
# are zero-filled in the mapping and never contain code, so this cannot turn an
# unsupported build into a supported one; it can only be more conservative.

$script:PeHelperSource = @'
using System;
using System.Collections.Generic;

public sealed class NvpwrPatternHit
{
    public string Name;
    public int Matches;
    public string Section;
    public uint Rva;
}

public sealed class NvpwrPeImage
{
    public byte[] Bytes;
    public uint TimeDateStamp;
    public uint SizeOfImage;
    public uint SizeOfHeaders;
    public ushort Machine;
    public int SectionCount;

    private int sectionTableOffset;

    public static NvpwrPeImage Load(string path)
    {
        NvpwrPeImage img = new NvpwrPeImage();
        img.Bytes = System.IO.File.ReadAllBytes(path);
        byte[] f = img.Bytes;
        if (f.Length < 0x40 || f[0] != 0x4D || f[1] != 0x5A)
            throw new InvalidOperationException("not an MZ image");
        int e = BitConverter.ToInt32(f, 0x3C);
        if (e <= 0 || e + 24 > f.Length || BitConverter.ToUInt32(f, e) != 0x00004550u)
            throw new InvalidOperationException("not a PE image");
        img.Machine = BitConverter.ToUInt16(f, e + 4);
        img.SectionCount = BitConverter.ToInt16(f, e + 6);
        img.TimeDateStamp = BitConverter.ToUInt32(f, e + 8);
        int optSize = BitConverter.ToInt16(f, e + 20);
        int optOff = e + 24;
        if (optOff + 68 > f.Length)
            throw new InvalidOperationException("truncated optional header");
        ushort magic = BitConverter.ToUInt16(f, optOff);
        if (magic != 0x20B)
            throw new InvalidOperationException("not a PE32+ (64-bit) image");
        img.SizeOfImage = BitConverter.ToUInt32(f, optOff + 56);
        img.SizeOfHeaders = BitConverter.ToUInt32(f, optOff + 60);
        img.sectionTableOffset = optOff + optSize;
        if (img.SectionCount <= 0 || img.SectionCount > 96)
            throw new InvalidOperationException("implausible section count");
        return img;
    }

    public bool TryRvaToOffset(uint rva, out int offset)
    {
        offset = -1;
        byte[] f = Bytes;
        for (int i = 0; i < SectionCount; i++)
        {
            int o = sectionTableOffset + (i * 40);
            if (o + 40 > f.Length) return false;
            uint vsize = BitConverter.ToUInt32(f, o + 8);
            uint va = BitConverter.ToUInt32(f, o + 12);
            uint rsize = BitConverter.ToUInt32(f, o + 16);
            uint rawptr = BitConverter.ToUInt32(f, o + 20);
            uint size = (vsize != 0) ? vsize : rsize;
            if (size > SizeOfImage - Math.Min(va, SizeOfImage)) size = SizeOfImage - va;
            uint fileSize = Math.Min(size, rsize);
            if (rva >= va && rva < va + fileSize)
            {
                offset = (int)(rawptr + (rva - va));
                return offset >= 0 && offset < f.Length;
            }
        }
        return false;
    }

    public bool RvaInImage(uint rva)
    {
        if (rva == 0 || rva >= SizeOfImage) return false;
        byte[] f = Bytes;
        for (int i = 0; i < SectionCount; i++)
        {
            int o = sectionTableOffset + (i * 40);
            uint vsize = BitConverter.ToUInt32(f, o + 8);
            uint va = BitConverter.ToUInt32(f, o + 12);
            uint rsize = BitConverter.ToUInt32(f, o + 16);
            uint size = (vsize != 0) ? vsize : rsize;
            if (rva >= va && rva < va + size) return true;
        }
        return false;
    }

    public uint ReadU32(uint rva)
    {
        int off;
        if (!TryRvaToOffset(rva, out off)) return 0xFFFFFFFFu;
        return BitConverter.ToUInt32(Bytes, off);
    }

    public List<NvpwrPatternHit> Scan(byte[][] patterns, string[] names)
    {
        List<NvpwrPatternHit> result = new List<NvpwrPatternHit>();
        for (int p = 0; p < patterns.Length; p++)
        {
            NvpwrPatternHit hit = new NvpwrPatternHit();
            hit.Name = names[p];
            hit.Matches = 0;
            hit.Rva = 0;
            hit.Section = null;
            result.Add(hit);
        }

        byte[] f = Bytes;
        for (int i = 0; i < SectionCount; i++)
        {
            int o = sectionTableOffset + (i * 40);
            if (o + 40 > f.Length) break;
            string name = System.Text.Encoding.ASCII.GetString(f, o, 8).TrimEnd('\0');
            uint vsize = BitConverter.ToUInt32(f, o + 8);
            uint va = BitConverter.ToUInt32(f, o + 12);
            uint rsize = BitConverter.ToUInt32(f, o + 16);
            uint rawptr = BitConverter.ToUInt32(f, o + 20);
            uint chars = BitConverter.ToUInt32(f, o + 36);
            bool exec = (chars & 0x20000000u) != 0;
            if (!exec || rawptr == 0 || rsize == 0) continue;
            if (rawptr >= f.Length) continue;
            long avail = f.Length - rawptr;
            long size = Math.Min((vsize != 0) ? vsize : rsize, rsize);
            if (size > avail) size = avail;

            for (int p = 0; p < patterns.Length; p++)
            {
                byte[] pat = patterns[p];
                if (pat.Length == 0 || pat.Length > size) continue;
                for (long j = 0; j + pat.Length <= size; j++)
                {
                    if (f[rawptr + j] != pat[0]) continue;
                    bool ok = true;
                    for (int k = 1; k < pat.Length; k++)
                    {
                        if (f[rawptr + j + k] != pat[k]) { ok = false; break; }
                    }
                    if (!ok) continue;
                    result[p].Matches++;
                    if (result[p].Matches == 1)
                    {
                        result[p].Rva = va + (uint)j;
                        result[p].Section = name;
                    }
                }
            }
        }
        return result;
    }
}
'@

function Add-PeHelper {
    if ('NvpwrPeImage' -as [type]) { return }
    Add-Type -TypeDefinition $script:PeHelperSource -Language CSharp -ErrorAction Stop
}

function Get-DriverImagePath {
    param([string] $Explicit)

    if ($Explicit) {
        if (-not (Test-Path -LiteralPath $Explicit)) {
            throw "driver image not found: $Explicit"
        }
        return (Resolve-Path -LiteralPath $Explicit).Path
    }

    function ConvertTo-LocalPath([string] $p) {
        if (-not $p) { return $null }
        $v = $p.Trim('"')
        $v = $v -replace '^\\\?\?\\', ''
        $v = $v -replace '^\\SystemRoot\\', "$env:SystemRoot\"
        $v = $v -replace '^System32\\', "$env:SystemRoot\System32\"
        return $v
    }

    $candidates = New-Object System.Collections.Generic.List[string]
    $service = Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\nvlddmkm' -ErrorAction SilentlyContinue
    if ($service.ImagePath) {
        $registered = ConvertTo-LocalPath $service.ImagePath
        if (Test-Path -LiteralPath $registered -PathType Leaf) { return $registered }
    }
    try {
        foreach ($svc in @(Get-CimInstance -ClassName Win32_SystemDriver -Filter "Name='nvlddmkm'" -ErrorAction Stop)) {
            $local = ConvertTo-LocalPath $svc.PathName
            if ($local) { $candidates.Add($local) }
        }
    } catch {
        Write-Note "  (kernel-service image path not readable: $($_.Exception.Message))"
    }

    $candidates.Add((Join-Path $env:SystemRoot 'System32\drivers\nvlddmkm.sys'))
    foreach ($c in $candidates) {
        if (Test-Path -LiteralPath $c) {
            $item = Get-Item -LiteralPath $c
            if ($item.Length -gt 1MB) { return $item.FullName }
        }
    }
    throw 'nvlddmkm.sys was not found. Pass -DriverPath explicitly.'
}

function Get-InstalledDriverVersion {
    param([string] $ImagePath)

    $smi = Get-Command nvidia-smi.exe -ErrorAction SilentlyContinue
    if (-not $smi) {
        $smi = Get-Command nvidia-smi -ErrorAction SilentlyContinue
    }
    if ($smi) {
        try {
            $out = & $smi.Source --query-gpu=driver_version --format=csv,noheader 2>$null
            if ($LASTEXITCODE -eq 0 -and $out) {
                $v = @($out)[0].Trim()
                if ($v) { return [pscustomobject]@{ Version = $v; Source = 'nvidia-smi' } }
            }
        } catch { }
    }

    $vi = (Get-Item -LiteralPath $ImagePath).VersionInfo
    if ($vi.FileVersion) {
        return [pscustomobject]@{ Version = $vi.FileVersion; Source = 'nvlddmkm.sys file version' }
    }
    return [pscustomobject]@{ Version = $null; Source = $null }
}

function Get-AdaptationVerdict {
    param(
        [object] $Image,
        [object] $Table
    )

    $layout = [ordered]@{}
    $layout['MajorPowerRoot'] = ConvertTo-U32 ($Image.ReadU32($script:SetAmountRva + 7))
    $layout['RootInit']       = ConvertTo-U32 ($Image.ReadU32($script:SetAmountRva + 16))
    $layout['RootUpper']      = ConvertTo-U32 ($Image.ReadU32($script:UpperLoadRva + 3))
    $layout['GlobalGpuTable'] = ConvertTo-U32 ($Image.ReadU32($script:GpuRegistryTailRva + 6))

    $layoutOk = $true
    foreach ($k in $script:LayoutExpected.Keys) {
        if ($layout[$k] -ne (ConvertTo-U32 $script:LayoutExpected[$k])) { $layoutOk = $false }
    }

    $signaturesOk = $true
    foreach ($sig in $script:SignatureResults) {
        if ($sig.Matches -ne 1) { $signaturesOk = $false }
    }
    if ($is621 -and ($byName['TableAccess'].Rva -ne $script:GpuRegistryTailRva + 10 -or
        $byName['PolicyLookup'].Rva + 0x17A -ne $byName['F7Record'].Rva)) { $signaturesOk = $false }
    if (-not $Image.RvaInImage($script:GpuGlobalRva)) { $signaturesOk = $false }

    $row = $null
    foreach ($r in $Table.Rows) {
        if ($r.TimeDateStamp -eq $Image.TimeDateStamp) { $row = $r; break }
    }

    return [pscustomobject]@{
        Layout         = $layout
        LayoutOk       = $layoutOk
        SignaturesOk   = $signaturesOk
        ExistingRow    = $row
        RowMatches     = ($null -ne $row -and $row.SizeOfImage -eq $Image.SizeOfImage)
        Compatible     = ($signaturesOk -and $layoutOk)
    }
}

function Resolve-AdaptTag {
    param([string] $Explicit, [object] $Version)

    if ($Explicit) { return $Explicit }
    if ($Version -and $Version.Version) {
        $v = $Version.Version
        # NVIDIA encodes "617.42" as file version 32.0.16.1742, i.e. the last two
        # fields concatenated minus their leading digit. Only used as a fallback:
        # nvidia-smi already reports the marketing version.
        if ($v -match '^\d+\.\d+\.(\d+)\.(\d+)$') {
            $tail = $Matches[1] + $Matches[2]
            if ($tail -match '^1(\d{5})$') {
                return ('{0}.{1}' -f $Matches[1].Substring(0, 3), $Matches[1].Substring(3))
            }
        }
        return $v
    }
    return 'unknown'
}

function Write-RowLine {
    param([uint32] $TimeDateStamp, [uint32] $SizeOfImage, [string] $Tag, [bool] $Trailing)

    $tail = if ($Trailing) { ',' } else { '' }
    return ('    {{ {0}u, {1}u, L"{2}" }}{3} /* auto-adapted by adapt-nvidia-driver.ps1 */' -f `
        (Format-Hex32 $TimeDateStamp), (Format-Hex32 $SizeOfImage), $Tag, $tail)
}

function Save-DriverSource {
    param([string] $Path, [string[]] $Lines)

    # Validate the replacement before publishing it.
    $text = ($Lines -join "`n") + "`n"
    $encoding = New-Object System.Text.UTF8Encoding($false)
    $tmp = "$Path.$([guid]::NewGuid()).tmp"
    try {
        [IO.File]::WriteAllText($tmp, $text, $encoding)
        $null = Get-KnownBuildTable $tmp
        [IO.File]::Replace($tmp, $Path, "$tmp.bak")
        [IO.File]::Delete("$tmp.bak")
    } finally {
        if (Test-Path -LiteralPath $tmp) { [IO.File]::Delete($tmp) }
    }
}

function Invoke-Adaptation {
    param(
        [object] $Table,
        [object] $Image,
        [object] $Verdict,
        [string] $Tag,
        [bool]   $Force
    )

    $lines = $Table.Lines
    $existing = $Verdict.ExistingRow

    if ($existing -and $existing.SizeOfImage -eq $Image.SizeOfImage -and $existing.Tag -eq $Tag) {
        Write-Pass ("driver\known_builds.h already carries {0} -> {1} ({2})" -f `
            (Format-Hex32 $Image.TimeDateStamp), $existing.Tag, (Format-Hex32 $existing.SizeOfImage))
        return [pscustomobject]@{ Changed = $false; Line = $existing.LineIndex + 1; Row = $existing.Raw }
    }

    if ($existing -and -not $Force) {
        throw ("a row with TimeDateStamp {0} already exists with tag '{1}' and SizeOfImage {2}. " -f `
            (Format-Hex32 $Image.TimeDateStamp), $existing.Tag, (Format-Hex32 $existing.SizeOfImage)) +
              'Re-run with -Force to replace it.'
    }

    $newLine = Write-RowLine -TimeDateStamp $Image.TimeDateStamp -SizeOfImage $Image.SizeOfImage `
        -Tag $Tag -Trailing $false

    if ($existing) {
        # Keep the trailing-comma convention of the table: the last entry has none.
        $newLine = Write-RowLine -TimeDateStamp $Image.TimeDateStamp -SizeOfImage $Image.SizeOfImage `
            -Tag $Tag -Trailing $existing.HasComma
        $lines[$existing.LineIndex] = $newLine
        $changedIndex = $existing.LineIndex
        Write-Warn ("replaced row {0}: {1}" -f ($existing.LineIndex + 1), $existing.Raw.Trim())
    } else {
        # The new row is appended last, so the previous last row now needs a comma.
        $lastRow = $Table.Rows[$Table.Rows.Count - 1]
        if ($lastRow -and -not $lastRow.HasComma) {
            $lines[$lastRow.LineIndex] = $lastRow.Raw -replace '\}(\s*(?:/\*.*\*/)?\s*)$', '},$1'
        }
        $lines = @(
            $lines[0..($Table.EndIndex - 1)]
            $newLine
            $lines[$Table.EndIndex..($lines.Count - 1)]
        )
        $changedIndex = $Table.EndIndex
    }

    Save-DriverSource -Path $Table.Path -Lines $lines

    Write-Pass ("driver\known_builds.h updated at line {0}:" -f ($changedIndex + 1))
    Write-Host ("  " + $newLine.Trim()) -ForegroundColor Green
    return [pscustomobject]@{ Changed = $true; Line = $changedIndex + 1; Row = $newLine.Trim() }
}

function Invoke-BuildStep {
    if (-not (Test-Path -LiteralPath $script:BuildScript)) {
        throw "build.ps1 not found at $script:BuildScript"
    }
    Write-Head 'Rebuild (build.ps1)'
    Write-Note 'MSVC + WDK, then re-sign Nvpwr.sys with the project test certificate.'
    & $script:BuildScript -Signing Required
    if ($LASTEXITCODE -ne 0) {
        Write-Bad "build.ps1 exited with code $LASTEXITCODE"
        throw 'build failed'
    }
    Write-Pass 'build.ps1 completed'
}

function Get-NvpwrService {
    return Get-Service -Name 'Nvpwr' -ErrorAction SilentlyContinue
}

function Invoke-InstallStep {
    param([bool] $AssumeYes)

    if (-not (Test-Elevated)) { throw '-Install requires an elevated PowerShell.' }
    if (-not (Test-Path -LiteralPath $script:DistDriver)) {
        throw "dist\Nvpwr.sys not found. Run -Build first."
    }

    $imagePath = '\??\' + (Resolve-Path -LiteralPath $script:DistDriver).Path
    $svc = Get-NvpwrService

    Write-Head 'Nvpwr kernel service'
    if ($svc) {
        Write-Note ("existing: {0} / {1}" -f $svc.Status, $svc.StartType)
    } else {
        Write-Note 'existing: none'
    }
    Write-Note "image   : $imagePath"

    if (-not $AssumeYes) {
        $answer = Read-Host 'Install/update this demand-start kernel service now? Type INSTALL to continue'
        if ($answer -cne 'INSTALL') {
            Write-Warn 'Install step skipped.'
            return
        }
    }

    if (-not $svc) {
        New-Service -Name 'Nvpwr' -BinaryPathName $imagePath -DisplayName 'Nvpwr GPU Power Control' `
            -StartupType Demand -ErrorAction Stop | Out-Null
        Write-Pass 'service created'
    } else {
        if ($svc.Status -ne 'Stopped') {
            Stop-Service -Name 'Nvpwr' -Force -ErrorAction SilentlyContinue
            Start-Sleep -Milliseconds 500
        }
        & sc.exe config Nvpwr binPath= $imagePath | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "sc.exe config failed with code $LASTEXITCODE" }
        Write-Pass 'service image path updated'
    }

    $bootOptions = (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control' -Name SystemStartOptions -ErrorAction SilentlyContinue).SystemStartOptions
    if ($bootOptions -notmatch 'TESTSIGNING') {
        Write-Warn 'TESTSIGNING is not enabled (SystemStartOptions has no TESTSIGNING).'
        Write-Warn 'Nvpwr.sys is a test-signed development driver; it will not load until Secure Boot is'
        Write-Warn 'disabled in UEFI and "bcdedit /set testsigning on" is applied, followed by a reboot.'
    }

    try {
        Start-Service -Name 'Nvpwr' -ErrorAction Stop
        Write-Pass 'service started'
    } catch {
        Write-Warn ("service did not start: {0}" -f $_.Exception.Message)
        Write-Warn 'Reboot (or -RestartDevice) and retry; the driver must load before any IOCTL works.'
    }
}

function Invoke-RestartStep {
    if (-not (Test-Elevated)) { throw '-RestartDevice requires an elevated PowerShell.' }
    if (-not (Test-Path -LiteralPath $script:RestartScript)) {
        throw "restart-nvidia-device.ps1 not found at $script:RestartScript"
    }
    Write-Head 'NVIDIA PnP restart'
    & $script:RestartScript -Yes
    if ($LASTEXITCODE -ne 0) {
        Write-Warn "restart-nvidia-device.ps1 exited with code $LASTEXITCODE"
    }
}

function Show-CtlStatus {
    if (-not (Test-Path -LiteralPath $script:DistCtl)) { return }
    Write-Head 'NvpwrCtl status'
    try {
        & $script:DistCtl status
    } catch {
        Write-Warn ("NvpwrCtl status could not run: {0}" -f $_.Exception.Message)
    }
}

# --- main --------------------------------------------------------------------

Write-Head 'NvpwrControl - NVIDIA driver adaptation'
Write-Note "project    : $script:ProjectRoot"

if (-not (Test-Path -LiteralPath $script:DriverSource)) {
    throw "driver\known_builds.h not found at $script:DriverSource. Run this script from the project root."
}

Assert-NvpwrSourceConsistency
Add-PeHelper

$imagePath = Get-DriverImagePath -Explicit $DriverPath
$image = [NvpwrPeImage]::Load($imagePath)
$vi = (Get-Item -LiteralPath $imagePath).VersionInfo
$version = [pscustomobject]@{ Version = ('{0}.{1}.{2}.{3:D4}' -f $vi.FileMajorPart, $vi.FileMinorPart, $vi.FileBuildPart, $vi.FilePrivatePart); Source = 'file' }
$fileTag = Resolve-AdaptTag -Version $version
if (!$DriverPath) {
    $running = Get-InstalledDriverVersion -ImagePath $imagePath
    if ($running.Source -eq 'nvidia-smi' -and $running.Version -ne $fileTag) {
        throw "Loaded version $($running.Version) differs from disk version $fileTag."
    }
}
if ($Tag -and $Tag -ne $fileTag) { throw "Tag $Tag differs from file version $fileTag." }
$tag = $fileTag
if ($tag -notmatch '^[0-9]{3}\.[0-9]{2}$') { throw 'Unrecognized NVIDIA file version.' }

if ($image.Machine -ne 0x8664) {
    throw ("nvlddmkm.sys is not x64 (machine 0x{0:X4}); the driver only resolves the x64 image." -f $image.Machine)
}

Write-Note ("driver     : {0}" -f $imagePath)
if ($version.Version) {
    Write-Note ("version    : NVIDIA {0}  (from {1})" -f $version.Version, $version.Source)
}
Write-Note ("PE identity: TimeDateStamp={0}  SizeOfImage={1}  sections={2}" -f `
    (Format-Hex32 $image.TimeDateStamp), (Format-Hex32 $image.SizeOfImage), $image.SectionCount)

$table = Get-KnownBuildTable -Path $script:DriverSource
Write-Note ("known list : {0}" -f (($table.Rows | ForEach-Object { $_.Tag }) -join ', '))

# A separate audited profile is selected by the same two PE fields as in ValidateBuild.
$profile = [IO.File]::ReadAllText((Join-Path $script:ProjectRoot 'driver\layout_621.h'))
function Get-ProfileConstant([string]$Name) {
    $m = [regex]::Match($profile, "(?m)^#define\s+KMD621_$Name\s+(0x[0-9a-fA-F]+)u\s*$")
    if (!$m.Success) { throw "Missing profile constant $Name" }
    return ConvertFrom-HexU32 $m.Groups[1].Value
}
$is621 = $image.TimeDateStamp -eq (Get-ProfileConstant TIMESTAMP) -and $image.SizeOfImage -eq (Get-ProfileConstant SIZE)
if (($tag -eq '621.47') -ne $is621) { throw '621.47 file version and PE identity disagree.' }
if ($is621) {
    $script:LayoutExpected.MajorPowerRoot = Get-ProfileConstant MAJOR
    $script:LayoutExpected.RootInit = Get-ProfileConstant INIT
    $script:LayoutExpected.RootUpper = Get-ProfileConstant UPPER
    $script:Signatures = @($script:Signatures | Where-Object Name -in 'GpuRegistryTail','F7Record')
    foreach ($name in 'UpperLoad','SetAmount','SetEligibility','PolicyLookup','TableAccess') {
        $m = [regex]::Match($profile, "g_621$name\[\]\s*=\s*\{([^}]+)\};")
        if (!$m.Success) { throw "Missing 621.47 signature $name" }
        $bytes = [byte[]]@($m.Groups[1].Value.Split(',') | ForEach-Object { [Convert]::ToByte($_.Trim(),16) })
        $script:Signatures += [pscustomobject]@{Name=$name; Bytes=$bytes}
    }
}

# Layer 2: resolve the audited signatures the same way the driver does.
Write-Head 'Layer 2 - signature resolution (mirrors ScanImageForPattern)'
$patternList = New-Object 'System.Collections.Generic.List[byte[]]'
$nameList = New-Object 'System.Collections.Generic.List[string]'
foreach ($sig in $script:Signatures) {
    $patternList.Add([byte[]] $sig.Bytes)
    $nameList.Add([string] $sig.Name)
}
$patterns = $patternList.ToArray()
$names = $nameList.ToArray()
$hits = $image.Scan($patterns, $names)
$script:SignatureResults = $hits
$byName = @{}
foreach ($h in $hits) { $byName[$h.Name] = $h }

$script:GpuRegistryTailRva = $byName['GpuRegistryTail'].Rva
$script:UpperLoadRva       = $byName['UpperLoad'].Rva
$script:SetAmountRva       = $byName['SetAmount'].Rva
foreach ($h in $hits) {
    $state = 'unique'
    if ($h.Matches -eq 0) { $state = 'NOT FOUND' }
    elseif ($h.Matches -gt 1) { $state = 'AMBIGUOUS' }
    $section = '-'
    if ($null -ne $h.Section -and $h.Section -ne '') { $section = $h.Section }
    $line = "{0,-16} {1,-8} {2}  matches={3}  {4}" -f $h.Name, $section, (Format-Hex32 $h.Rva), $h.Matches, $state
    if ($h.Matches -eq 1) { Write-Pass $line } else { Write-Bad $line }
}

# The driver decodes the RIP-relative displacement of the global-state load out
# of the live image, exactly like ResolveGpuRegistry().
$script:GpuGlobalRva = [uint32]0
if ($byName['GpuRegistryTail'].Matches -eq 1 -and $byName['GpuRegistryTail'].Rva -ge 7) {
    $tailRva = ($byName['GpuRegistryTail']).Rva
    $fnRva = $tailRva - 7
    $off = 0
    if ($image.TryRvaToOffset($fnRva, [ref]$off)) {
        $b = $image.Bytes
        if ($b[$off] -eq 0x48 -and $b[$off + 1] -eq 0x8B -and $b[$off + 2] -eq 0x05) {
            $disp = [BitConverter]::ToInt32($b, $off + 3)
            $target = [int64]$tailRva + [int64]$disp
            if ($target -gt 0 -and $target -le 0xFFFFFFFFL) { $script:GpuGlobalRva = ConvertTo-U32 $target }
        }
    }
}
if ($script:GpuGlobalRva -ne 0 -and $image.RvaInImage($script:GpuGlobalRva)) {
    Write-Pass ("global GPU state  RVA {0}  (resolved from the RIP-relative load)" -f (Format-Hex32 $script:GpuGlobalRva))
} else {
    Write-Bad  'global GPU state  RVA could not be resolved (or is outside the image)'
}

# Layer 3: the compiled-in offsets must equal the live instruction immediates.
Write-Head 'Layer 3 - layout immediates (mirrors ValidateLayoutImmediates)'
$verdict = Get-AdaptationVerdict -Image $image -Table $table

$labels = [ordered]@{
    MajorPowerRoot = @('Major power root', 'SetAmount disp32 at +7')
    RootInit       = @('Root init',        'SetAmount disp32 at +16')
    RootUpper      = @('Root UPPER',       'F7UpperLoad disp32 at +3')
    GlobalGpuTable = @('Global GPU table', 'GpuRegistry tail disp32 at +6')
}
foreach ($k in $script:LayoutExpected.Keys) {
    $live = ConvertTo-U32 $verdict.Layout[$k]
    $built = ConvertTo-U32 $script:LayoutExpected[$k]
    $liveText = if ($live -eq $script:U32Max) { 'unreadable' } else { Format-Hex32 $live }
    $line = "{0,-17} live {1,-11} built {2}  {3}" -f $labels[$k][0], $liveText, (Format-Hex32 $built), $labels[$k][1]
    if ($live -eq $built) { Write-Pass $line } else { Write-Bad $line }
}

# Verdict ---------------------------------------------------------------------

Write-Head 'Verdict'
if (-not $verdict.Compatible) {
    Write-Bad 'INCOMPATIBLE - a build-table row alone is not sufficient.'
    if (-not $verdict.SignaturesOk) {
        Write-Bad 'At least one audited signature no longer resolves to exactly one match.'
    }
    if (-not $verdict.LayoutOk) {
        Write-Bad 'At least one struct offset immediate differs from the compiled-in OFF_* value.'
    }
    Write-Note 'Do not add a row for this build. The anchors and the OFF_* constants in'
    Write-Note 'driver\driver.c must be re-audited for this NVIDIA release first.'
    exit 2
}

Write-Pass 'COMPATIBLE - the audited signatures and the field layout still match this NVIDIA build.'
Write-Note 'Layer 2 and Layer 3 are build-agnostic; only the Layer 1 PE identity needs a row.'

if ($verdict.RowMatches -and $verdict.ExistingRow.Tag -eq $tag) {
    Write-Pass ("already adapted: {0} -> {1}" -f (Format-Hex32 $image.TimeDateStamp), $verdict.ExistingRow.Tag)
} elseif ($verdict.ExistingRow) {
    Write-Warn ("listed with a different identity: tag '{0}', SizeOfImage {1}" -f `
        $verdict.ExistingRow.Tag, (Format-Hex32 $verdict.ExistingRow.SizeOfImage))
} else {
    Write-Warn ("NOT LISTED - this is why the GUI/CLI report 'UNSUPPORTED NVIDIA DRIVER'")
    Write-Note ("expected row: {{ {0}u, {1}u, L`"{2}`" }}," -f `
        (Format-Hex32 $image.TimeDateStamp), (Format-Hex32 $image.SizeOfImage), $tag)
}

$adaptResult = $null
if ($Apply) {
    Write-Head 'Adaptation'
    if (-not $verdict.Compatible) { throw 'refusing to adapt an incompatible build' }
    $adaptResult = Invoke-Adaptation -Table $table -Image $image -Verdict $verdict -Tag $tag -Force:$Force
} elseif (!$verdict.RowMatches) {
    Write-Note ''
    Write-Note 'Read-only run. Re-run with -Apply to write the row into driver\known_builds.h.'
}

if (!$Apply -and (!$verdict.RowMatches -or $verdict.ExistingRow.Tag -ne $tag)) {
    if ($PassThru -or $Build -or $Install -or $RestartDevice) {
        throw "Unregistered version $tag. Review the check and run with -Apply first."
    }
    return
}
if ($PassThru) { return $tag }
if ($Build) { Invoke-BuildStep }
if ($Install) { Invoke-InstallStep -AssumeYes:$Yes }
if ($RestartDevice) { Invoke-RestartStep }
if ($Install -or $RestartDevice) { Show-CtlStatus }
if (!$Build -and !$Install -and !$RestartDevice) {
    Write-Note 'Unified build: .\build.ps1'
}
