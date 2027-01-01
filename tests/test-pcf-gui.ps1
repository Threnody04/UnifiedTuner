#Requires -Version 5.1
[CmdletBinding()]
param([switch]$Live200,[switch]$CheckRecovery,[switch]$Tray)
if($Tray -and ($Live200 -or $CheckRecovery)){throw 'Tray test does not support hardware writes'}
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
. "$root\tools\build-helpers.ps1"
$msbuild=Find-NvpwrMSBuild
$base=Join-Path $root 'artifacts\tests\pcf'
if($Tray){$base=Join-Path $root 'artifacts\tests\tray'}
$dir=Join-Path $base 'app'
foreach($component in 'app','shared'){
    $dest=Join-Path $base $component
    $null=New-Item -ItemType Directory -Force -Path $dest
    Get-ChildItem "$root\$component" -File | Where-Object Extension -in '.cpp','.h','.hpp','.rc','.ico' | Copy-Item -Destination $dest -Force
}
Copy-Item "$PSScriptRoot\pcf-gui.cpp" -Destination $dir -Force
$proj=[IO.File]::ReadAllText("$root\app\UnifiedTuner.vcxproj").Replace('Include="main.cpp"','Include="pcf-gui.cpp"').Replace('>Windows</SubSystem>','>Console</SubSystem>').Replace('RequireAdministrator','AsInvoker').Replace('>UnifiedTuner<','>TestPowerGui<')
if($Tray){
    Copy-Item "$PSScriptRoot\tray-gui.cpp" -Destination $dir -Force
    $proj=$proj.Replace('Include="pcf-gui.cpp"','Include="tray-gui.cpp"').Replace('<ClCompile Include="pcf_session.cpp"/>','')
    if($proj.Contains('pcf_session.cpp') -or !$proj.Contains('tray-gui.cpp')){throw 'Tray test must use the isolated stub'}
}
[IO.File]::WriteAllText("$dir\TestPowerGui.vcxproj",$proj,[Text.UTF8Encoding]::new($false))
Invoke-NvpwrProject "$dir\TestPowerGui.vcxproj" Release "$dir\build.log"
$exe="$dir\x64\Release\TestPowerGui.exe"
if($Live200 -or $CheckRecovery){
    $option=if($CheckRecovery){'--check-recovery'}else{'--live-200'}
    $p=Start-Process -FilePath $exe -ArgumentList $option -WorkingDirectory $dir -WindowStyle Hidden -Verb RunAs -Wait -PassThru
    $code=$p.ExitCode
    if($CheckRecovery){Get-Content "$dir\recovery-pcf.log"}else{Get-Content "$dir\live-pcf.log"}
}else{
    Push-Location $dir
    try{ & $exe; $code=$LASTEXITCODE; if($Tray){Get-Content "$dir\check-tray.log"}else{Get-Content "$dir\check-pcf.log"} }finally{Pop-Location}
}
if($code -ne 0){throw "Power GUI test failed ($code)"}
