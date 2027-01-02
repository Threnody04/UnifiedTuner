param([switch]$ReadOnlyProbe)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
. "$root\tools\build-helpers.ps1"
$msbuild=Find-NvpwrMSBuild
$dir=Join-Path $root 'artifacts\tests\user-power'
$null=New-Item -ItemType Directory -Force -Path $dir
Copy-Item -LiteralPath "$root\app\user_power.h","$root\app\pcf_session.h","$root\app\user_power.cpp","$PSScriptRoot\user-power.cpp" -Destination $dir -Force
$project="$dir\UserPowerTest.vcxproj"
$template=[IO.File]::ReadAllText("$root\cli\NvpwrCtl.vcxproj")
[IO.File]::WriteAllText($project,$template.Replace('nvpwrctl.cpp"/>','user-power.cpp"/><ClCompile Include="user_power.cpp"/>').Replace('NvpwrCtl','UserPowerTest'))
Invoke-NvpwrProject $project Release "$dir\build.log"
if ($ReadOnlyProbe) { & "$dir\x64\Release\UserPowerTest.exe" probe }
else { & "$dir\x64\Release\UserPowerTest.exe" }
if ($LASTEXITCODE) { throw 'User power checks failed.' }
