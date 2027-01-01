#Requires -Version 5.1
# Legacy check entry point. Never stage or clear a value from this script.
[CmdletBinding()]
param([ValidateSet('Check')][string]$Action='Check')
$ErrorActionPreference='Stop'
$reader=Join-Path $PSScriptRoot '..\artifacts\8E9A-Recovery-v2\tools\recover-8e9a-200.ps1'
if((Get-FileHash $reader).Hash -ne 'FA3E557CB676F382D0267D209C8BA3B2079FE3311D1239D7A37A2CDD9FFE0555'){throw 'Recovery reader changed'}
& $reader -Action Check