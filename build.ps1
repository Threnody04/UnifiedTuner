#Requires -Version 5.1
[CmdletBinding()]
param(
    [ValidateSet('Release','Debug')][string]$Configuration = 'Release',
    [ValidateSet('Auto','Required','Off')][string]$Signing = 'Auto',
    [switch]$CheckCurrent,
    [switch]$Offline,
    [switch]$List,
    [switch]$KeepDist,
    [switch]$UserModeOnly
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\tools\build-table.ps1"
. "$PSScriptRoot\tools\build-helpers.ps1"
$table = Get-KnownBuildTable "$PSScriptRoot\driver\known_builds.h"
if ($List) {
    $table.Rows | Select-Object Tag, @{n='TimeDateStamp';e={'0x{0:X8}' -f $_.TimeDateStamp}},
        @{n='SizeOfImage';e={'0x{0:X8}' -f $_.SizeOfImage}}
    return
}
if ($CheckCurrent) {
    if ($UserModeOnly) { throw 'CheckCurrent requires a driver build.' }
    $tag = & "$PSScriptRoot\adapt-nvidia-driver.ps1" -PassThru
    if (!$tag -or $tag -notin $table.Rows.Tag) { throw 'Local driver verification failed.' }
}
$msbuild = Find-NvpwrMSBuild
Write-Host "MSBuild: $msbuild"
$vcRoot = Join-Path (Split-Path (Split-Path (Split-Path $msbuild))) 'Microsoft\VC'
$noWdk = !$UserModeOnly -and !(Get-ChildItem "$vcRoot\*\Platforms\x64\PlatformToolsets\WindowsKernelModeDriver10.0" -ErrorAction SilentlyContinue)
if ($noWdk) {
    if ($CheckCurrent -or $Signing -eq 'Required') { throw 'WindowsKernelModeDriver10.0 toolset unavailable.' }
    Write-Warning 'WDK unavailable. Building an isolated GUI/CLI package only.'
    $UserModeOnly = $true
}
$id = (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + [guid]::NewGuid().ToString('N').Substring(0,6)
$work = Join-Path $PSScriptRoot "artifacts\work\$id"
$logs = Join-Path $PSScriptRoot "artifacts\logs\$id"
$package = Join-Path $work 'package'
New-Item -ItemType Directory -Path $package,$logs | Out-Null
Write-Host "Build logs: $logs"

# Ignore legacy project files left by upgrades, as well as old build products.
$projectFiles = @{ app = 'UnifiedTuner.vcxproj'; cli = 'NvpwrCtl.vcxproj'; driver = 'Nvpwr.vcxproj' }
function Copy-NvpwrSources($Component) {
    $dir = New-Item -ItemType Directory -Path "$work\$Component"
    Get-ChildItem -LiteralPath "$PSScriptRoot\$Component" -File |
        Where-Object { $_.Extension -in '.c','.cpp','.h','.hpp','.rc','.ico','.props','.targets' -or
                       $_.Name -eq $projectFiles[$Component] } |
        Copy-Item -Destination $dir.FullName
}
Copy-NvpwrSources shared
$rows = @()
$target = 'user'
if (!$UserModeOnly) {
    $target = 'unified'
    $rows = $table.Rows
    Write-Host "NVIDIA: $($rows.Tag -join ', ')"
    Copy-NvpwrSources driver
    Invoke-NvpwrProject "$work\driver\Nvpwr.vcxproj" $Configuration "$logs\driver.log" -Offline:$Offline
    Copy-Item -LiteralPath "$work\driver\x64\$Configuration\Nvpwr.sys" -Destination $package
    Assert-NvpwrTarget "$package\Nvpwr.sys" $rows $table
    Set-NvpwrSignature $package $Signing
}
foreach ($component in 'app','cli') {
    Copy-NvpwrSources $component
    $project = Join-Path "$work\$component" $projectFiles[$component]
    Invoke-NvpwrProject $project $Configuration "$logs\$component.log"
}
Copy-Item -LiteralPath "$work\app\x64\$Configuration\UnifiedTuner.exe",
    "$work\cli\x64\$Configuration\NvpwrCtl.exe","$PSScriptRoot\collect-debug.ps1",
    "$PSScriptRoot\restart-nvidia-device.ps1","$PSScriptRoot\tools\observe-gpu-power.ps1",
    "$PSScriptRoot\docs\TUNING.zh-CN.md","$PSScriptRoot\docs\START-4.0.zh-CN.md","$PSScriptRoot\docs\PCF-PORTING.zh-CN.md",
    "$PSScriptRoot\docs\GPU-ADAPTATION.zh-CN.md","$PSScriptRoot\docs\HP-PCF-ADAPTATION.zh-CN.md",
    "$PSScriptRoot\tools\test-8e9a-pcf.ps1","$PSScriptRoot\tools\measure-8e9a-tpp.ps1",
    "$PSScriptRoot\tools\collect-pcf-baseline.ps1" -Destination $package

$compiler = "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
& $compiler /nologo /platform:x64 /optimize+ /target:exe /warnaserror+ /reference:System.Management.dll /reference:System.ServiceProcess.dll /reference:System.Windows.Forms.dll "/out:$package\CpuSdk.exe" "$PSScriptRoot\app\CpuSdk.cs"
if ($LASTEXITCODE) { throw 'CPU SDK bridge build failed' }
& "$package\CpuSdk.exe" --selftest
if ($LASTEXITCODE) { throw 'CPU SDK offline checks failed' }
Write-NvpwrManifest $package $target $Configuration $rows $id
$zipName = "UnifiedTuner-$target-x64-$Configuration.zip"
Compress-Archive -Path "$package\*" -DestinationPath "$work\$zipName"
Move-Item -LiteralPath "$work\$zipName" -Destination $package
$hash = (Get-FileHash -LiteralPath "$package\$zipName").Hash
"$hash  $zipName" | Set-Content -LiteralPath "$package\SHA256SUMS.txt" -Encoding ASCII
& "$PSScriptRoot\tests\test-release.ps1" -Directory $package

# Only complete unified Release builds refresh dist. Save the previous release intact.
$dest = "$PSScriptRoot\artifacts\builds\$id"
if (!$KeepDist -and !$UserModeOnly -and $Configuration -eq 'Release') { $dest = "$PSScriptRoot\dist" }
Publish-NvpwrPackage $PSScriptRoot $package $dest $id
Write-Host "Published: $dest\$zipName" -ForegroundColor Green
$actual = (Resolve-Path -LiteralPath $work).Path
if ($actual -eq "$PSScriptRoot\artifacts\work\$id" -and $id -match '^\d{8}-\d{6}-[a-f0-9]{6}$') {
    Remove-Item -LiteralPath $actual -Recurse -Force
}
if ($noWdk) { exit 2 }
exit 0
