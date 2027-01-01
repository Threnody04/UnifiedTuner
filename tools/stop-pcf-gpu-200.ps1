#Requires -Version 5.1
# Requests release from the existing live process only. Never runs a setter.
[CmdletBinding()]param()
$ErrorActionPreference='Stop'
$folder=Join-Path $PSScriptRoot '..\artifacts\telemetry'
$stop=Join-Path $folder 'pcf200-keep.stop'
$reports=@(Get-ChildItem -LiteralPath $folder -Filter 'pcf200-Keep200-*.json' | Where-Object Name -Match '^pcf200-Keep200-\d{8}-\d{6}-\d+\.json$' | Sort-Object Name -Descending)
if(!$reports.Count){throw 'No manual session on record.'}
$file=$reports[0]
if($file.Length -eq 0 -and !(Test-Path -LiteralPath $stop)){
    [IO.File]::Open($stop,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None).Dispose()
}
$deadline=(Get-Date).AddSeconds(18)
do{
    Start-Sleep -Milliseconds 400
    $file.Refresh()
}while($file.Length -eq 0 -and (Get-Date) -lt $deadline)
if(!$file.Length){throw 'No release report yet. Do not assume the request was released.'}
Start-Sleep -Milliseconds 250
$r=Get-Content -LiteralPath $file.FullName -Raw|ConvertFrom-Json
$r|Select-Object Attempted,SetRc,ReleaseAttempted,ReleaseRc,ReleaseMs,RestoredValues,EndReason,Error
if($r.Attempted -and (!$r.ReleaseAttempted -or $r.ReleaseRc -ne 0 -or !$r.RestoredValues)){throw 'Check live limits. Release not confirmed.'}
