#Requires -Version 5.1
param([string]$Directory = "$PSScriptRoot\..\dist")
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\..\tools\build-table.ps1"
. "$PSScriptRoot\..\tools\build-helpers.ps1"
$Directory = (Resolve-Path -LiteralPath $Directory).Path
$manifest = Get-Content -LiteralPath "$Directory\manifest.json" -Raw -Encoding UTF8 | ConvertFrom-Json
$names = @($manifest.files.name)
if ($manifest.target -notin 'unified','user' -or $manifest.configuration -notin 'Debug','Release') { throw 'Unknown package.' }
$required = @('UnifiedTuner.exe','NvpwrCtl.exe','restart-nvidia-device.ps1','collect-debug.ps1')
if ($manifest.projectVersion -match '^(4\.[3456]\.\d+)-') {
    $version = [version]$Matches[1]
    if ($version -ge [version]'4.6.2') { $required += 'CpuSdk.exe' }
    if ($version -ge [version]'4.3.1') {
        $required += @('test-8e9a-pcf.ps1','measure-8e9a-tpp.ps1')
    }
    $required += @('START-4.0.zh-CN.md','observe-gpu-power.ps1')
    $required += 'TUNING.zh-CN.md'
    if ((Get-Content -LiteralPath "$Directory\START-4.0.zh-CN.md" -Raw -Encoding UTF8).Contains('PCF-PORTING.zh-CN.md')) {
        $required += 'PCF-PORTING.zh-CN.md'
        if ((Get-Content -LiteralPath "$Directory\START-4.0.zh-CN.md" -Raw -Encoding UTF8).Contains('GPU-ADAPTATION.zh-CN.md')) {
            $required += @('GPU-ADAPTATION.zh-CN.md','HP-PCF-ADAPTATION.zh-CN.md','collect-pcf-baseline.ps1')
        }
    }
    if ((Get-Item -LiteralPath "$Directory\UnifiedTuner.exe").VersionInfo.FileVersion -ne "$version.0") {
        throw "$version GUI version mismatch"
    }
}
if ($manifest.target -eq 'unified') {
    $required += 'Nvpwr.sys'
    $table = Get-KnownBuildTable "$PSScriptRoot\..\driver\known_builds.h"
    if ($manifest.nvidia.Count -ne $table.Rows.Count) { throw 'Build count mismatch.' }
    foreach ($row in $table.Rows) {
        $entry = @($manifest.nvidia | Where-Object version -eq $row.Tag)
        if ($entry.Count -ne 1 -or $entry[0].timeDateStamp -ne ('0x{0:X8}' -f $row.TimeDateStamp) -or
            $entry[0].sizeOfImage -ne ('0x{0:X8}' -f $row.SizeOfImage)) { throw "Identity mismatch: $($row.Tag)" }
    }
    Assert-NvpwrTarget "$Directory\Nvpwr.sys" $table.Rows $table
    if ($manifest.signatureStatus -ne 'NotSigned') {
        $required += 'NvpwrTest.cer'
        $signature = Get-AuthenticodeSignature -LiteralPath "$Directory\Nvpwr.sys"
        if ($signature.Status -notin 'Valid','NotTrusted' -or
            [Convert]::ToBase64String([IO.File]::ReadAllBytes("$Directory\NvpwrTest.cer")) -ne [Convert]::ToBase64String($signature.SignerCertificate.RawData)) {
            throw "Signing certificate mismatch or invalid signature: $($signature.Status)"
        }
    }
}
if (Compare-Object $required $names) { throw 'Unexpected file list.' }
$hashes = @{}
foreach ($file in $manifest.files) {
    $item = Get-Item -LiteralPath "$Directory\$($file.name)"
    $hashes[$file.name] = (Get-FileHash -LiteralPath $item.FullName).Hash
    if ($item.Length -ne $file.bytes -or $hashes[$file.name] -ne $file.sha256) { throw "Changed file: $($file.name)" }
}
$hashes['manifest.json'] = (Get-FileHash -LiteralPath "$Directory\manifest.json").Hash
$zipName = "UnifiedTuner-$($manifest.target)-x64-$($manifest.configuration).zip"
$hash = (Get-FileHash -LiteralPath "$Directory\$zipName").Hash
if ((Get-Content -LiteralPath "$Directory\SHA256SUMS.txt" -Raw).Trim() -ne "$hash  $zipName") { throw 'ZIP checksum mismatch.' }
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [IO.Compression.ZipFile]::OpenRead("$Directory\$zipName")
try {
    if (Compare-Object @($hashes.Keys) @($zip.Entries.FullName)) { throw 'Unexpected ZIP contents.' }
    foreach ($entry in $zip.Entries) {
        $stream = $entry.Open()
        try {
            if ((Get-FileHash -InputStream $stream).Hash -ne $hashes[$entry.FullName]) { throw "Changed ZIP entry: $($entry.FullName)" }
        } finally { $stream.Dispose() }
    }
} finally { $zip.Dispose() }
Write-Host "Verified: $zipName ($hash)" -ForegroundColor Green
