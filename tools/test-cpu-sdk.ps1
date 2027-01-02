#Requires -Version 5.1
#Requires -RunAsAdministrator
# Run manually from Windows PowerShell. Requires a locally installed Intel XTU.
# SDK initialization can discard its own proposal buffer. Close the Intel UI first.
[CmdletBinding()]
param()
$ErrorActionPreference='Stop'
$report=Join-Path $PSScriptRoot '..\artifacts\tests\cpu-sdk'
$null=New-Item -ItemType Directory -Force -Path $report
$log=Join-Path $report 'probe.txt'
Set-Content -LiteralPath $log -Encoding UTF8 -Value (Get-Date -Format 's')
function Add-Result([string]$line) {
    Add-Content -LiteralPath $log -Value $line -Encoding UTF8
    Write-Output $line
}
try {
    $hp=& "$PSScriptRoot\read-8e9a-cpu.ps1"
    Add-Result ($hp|ConvertTo-Json -Compress)
} catch {Add-Result "HP query unavailable: $($_.Exception.Message)"}
try {
    $base=Join-Path $env:ProgramFiles 'Intel\Intel(R) Extreme Tuning Utility\Client'
    $sdk=Join-Path $base 'IntelOverclockingSDK.dll'
    $common=Join-Path $base 'XtuCommon.dll'
    foreach ($path in $sdk,$common) {
        $sig=Get-AuthenticodeSignature -LiteralPath $path
        if ($sig.Status -ne 'Valid' -or $sig.SignerCertificate.Subject -notmatch 'CN=Intel Corporation,' -or
            (Get-Item -LiteralPath $path).VersionInfo.FileVersion -ne '10.0.1.248') {throw 'Unverified SDK version or signature'}
    }
    if ((Get-Service XtuService).Status -ne 'Running') {throw 'XTU service not running'}
    if (Get-Process -Name 'PerfTune*','XtuUI*','XTUCLI*' -ErrorAction SilentlyContinue) {throw 'Close XTU client first'}
    $exe=Join-Path $report 'XtuCheck.exe'
    & "$env:SystemRoot\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /platform:x64 /target:exe "/out:$exe" "/reference:$sdk" "/reference:$common" "$PSScriptRoot\XtuCheck.cs"
    if($LASTEXITCODE){throw 'Compilation failed'}
    $stdout=Join-Path $report 'sdk.txt'
    $stderr=Join-Path $report 'error.txt'
    Add-Result 'Starting Intel SDK enumeration'
    $start=New-Object System.Diagnostics.ProcessStartInfo
    $start.FileName=$exe
    $start.WorkingDirectory=$base
    $start.CreateNoWindow=$true
    $start.UseShellExecute=$false
    $start.RedirectStandardOutput=$true
    $start.RedirectStandardError=$true
    $task=[Diagnostics.Process]::Start($start)
    $outText=$task.StandardOutput.ReadToEndAsync()
    $errText=$task.StandardError.ReadToEndAsync()
    if(!$task.WaitForExit(80000)){ Stop-Process -InputObject $task; throw 'SDK timeout' }
    $task.WaitForExit()
    [IO.File]::WriteAllText($stdout,$outText.Result)
    [IO.File]::WriteAllText($stderr,$errText.Result)
    Add-Result $outText.Result
    Add-Result $errText.Result
    Add-Result "Intel exit code $($task.ExitCode)"
    exit $task.ExitCode
} catch {Add-Result "Probe error: $($_.Exception.Message)";exit 1}
