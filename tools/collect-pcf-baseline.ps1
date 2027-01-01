#Requires -Version 5.1
# PCF porting inventory. Metadata only, no HP method calls or power changes.
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = if ((Split-Path $PSScriptRoot -Leaf) -eq 'tools' -and (Test-Path -LiteralPath "$PSScriptRoot\..\app\pcf_session.h")) { Split-Path $PSScriptRoot } else { $PSScriptRoot }
$k = Get-ItemProperty -LiteralPath 'HKLM:\HARDWARE\DESCRIPTION\System\BIOS'
$board = ([string]$k.BaseBoardProduct -replace '[^A-Za-z0-9_-]','_').Trim('_')
if (!$board) { $board = 'unknown' }
$tag = Get-Date -Format 'yyyyMMdd-HHmmss-fff'
$out = Join-Path $root "artifacts\porting\$board\$tag"
$null = New-Item -ItemType Directory -Path $out
$k | Select-Object SystemManufacturer,SystemProductName,SystemSKU,BaseBoardProduct,BIOSVersion |
    ConvertTo-Json | Set-Content -LiteralPath "$out\platform.json" -Encoding UTF8
try {
    $adapters = @(Get-CimInstance Win32_VideoController | Where-Object { $_.PNPDeviceID -like 'PCI\*' } |
        Select-Object Name,DriverVersion,@{Name='PCI';Expression={($_.PNPDeviceID -split '\\')[1]}})
    ConvertTo-Json -InputObject $adapters | Set-Content -LiteralPath "$out\display.json" -Encoding UTF8
} catch { 'Display inventory unavailable' | Set-Content "$out\display-unavailable.txt" }
try {
    $hp = Get-CimClass -Namespace root\wmi -ClassName hpqBIntM -ErrorAction Stop
    $names = @($hp.CimClassMethods | ForEach-Object { $_.Name })
    [pscustomobject]@{ReadMethod=($names -contains 'hpqBIOSInt4');SetMethod=($names -contains 'hpqBIOSInt0');Names=$names} |
        ConvertTo-Json | Set-Content "$out\hp-methods.json" -Encoding UTF8
} catch {
    @($_.Exception.HResult,$_.CategoryInfo.Category.ToString()) | Set-Content "$out\hp-query-error.txt"
}
try {
    $inputClass = Get-CimClass -Namespace root\wmi -ClassName hpqBDataIn -ErrorAction Stop
    $fields = @($inputClass.CimClassProperties | Select-Object Name,@{Name='Type';Expression={$_.CimType.ToString()}})
    ConvertTo-Json -InputObject $fields | Set-Content "$out\hp-input.json" -Encoding UTF8
} catch {
    @($_.Exception.HResult,$_.CategoryInfo.Category.ToString()) | Set-Content "$out\hp-input-error.txt"
}
$smi = Join-Path $env:SystemRoot 'System32\nvidia-smi.exe'
if (Test-Path -LiteralPath $smi) {
    foreach ($f in 'name','pci.bus_id','driver_version','vbios_version','power.min_limit','power.default_limit','power.max_limit','power.limit','enforced.power.limit') {
        try {
            $v = @(& $smi "--query-gpu=index,$f" '--format=csv,noheader,nounits' 2>&1)
            if ($LASTEXITCODE -ne 0 -or !$v.Count) { $v = @('UNAVAILABLE') }
        } catch { $v = @('UNAVAILABLE') }
        $v | Set-Content -LiteralPath "$out\$f.txt" -Encoding UTF8
    }
} else { 'Missing System32 nvidia-smi.exe' | Set-Content "$out\smi-unavailable.txt" }
$out
