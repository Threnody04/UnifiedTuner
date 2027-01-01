# Compile the real request boundary against simulated operations and a lock counter.
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
. "$root\tools\build-helpers.ps1"
$msbuild=Find-NvpwrMSBuild
$dir=Join-Path $root 'artifacts\tests\policy'
$null=New-Item -ItemType Directory -Force -Path $dir
Copy-Item -LiteralPath "$root\shared\nvpwr_ioctl.h","$root\driver\policy_request.h","$PSScriptRoot\policy-request.cpp" -Destination $dir -Force
$project="$dir\PolicyTest.vcxproj"
$template=[IO.File]::ReadAllText("$root\cli\NvpwrCtl.vcxproj")
[IO.File]::WriteAllText($project,$template.Replace('nvpwrctl.cpp','policy-request.cpp').Replace('NvpwrCtl','PolicyTest'))
Invoke-NvpwrProject $project Release "$dir\build.log"
& "$dir\x64\Release\PolicyTest.exe"
if ($LASTEXITCODE) { throw 'Policy request simulation failed.' }
