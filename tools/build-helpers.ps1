function Find-NvpwrMSBuild {
    # WHERE/WHY: the original project used only one vswhere query. On some Visual
    # Studio 18/Preview installations that query returns nothing even though MSBuild
    # is installed. Keep vswhere as the first choice, then fall back to the known
    # VS layout and finally a constrained recursive search.
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $msbuild = $null

    if(Test-Path $vswhere) {
        $msbuild = (& $vswhere -latest -products * -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' |
            Select-Object -First 1)
    }

    if(-not $msbuild) {
        $known = @(
            "$env:ProgramFiles\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe",
            "$env:ProgramFiles\Microsoft Visual Studio\18\BuildTools\MSBuild\Current\Bin\MSBuild.exe",
            "$env:ProgramFiles\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe",
            "$env:ProgramFiles\Microsoft Visual Studio\2022\BuildTools\MSBuild\Current\Bin\MSBuild.exe"
        )
        $msbuild = $known | Where-Object { Test-Path $_ } | Select-Object -First 1
    }

    if(-not $msbuild -and (Test-Path "$env:ProgramFiles\Microsoft Visual Studio")) {
        $msbuild = Get-ChildItem "$env:ProgramFiles\Microsoft Visual Studio" -Filter MSBuild.exe -Recurse -ErrorAction SilentlyContinue |
            Where-Object { $_.FullName -match '\\MSBuild\\Current\\Bin\\MSBuild\.exe$' } |
            Select-Object -First 1 -ExpandProperty FullName
    }

    if(-not $msbuild){ $msbuild = (Get-Command MSBuild.exe -ErrorAction SilentlyContinue).Source }
    if(-not $msbuild){ throw 'MSBuild not found. Install Visual Studio/Build Tools with MSBuild.' }

    return $msbuild
}
function Invoke-NvpwrProject {
    param($Project, $Configuration, $Log, [switch]$Offline)
    $options = @('/nologo','/nr:false','/v:minimal','/p:Platform=x64',"/p:Configuration=$Configuration",
        '/p:SignMode=Off',"/flp:logfile=$Log;verbosity=normal;encoding=UTF-8")
    if ($Project -like '*\Nvpwr.vcxproj') {
        $options += '/restore'
        if ($Offline) {
            $cache = if ($env:NUGET_PACKAGES) { $env:NUGET_PACKAGES } else { "$env:USERPROFILE\.nuget\packages" }
            if (!(Test-Path -LiteralPath $cache)) { throw "NuGet cache not found: $cache" }
            $options += "/p:RestoreSources=$cache"
        }
    }
    & $msbuild $Project @options | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "MSBuild failed ($LASTEXITCODE). See $Log" }
}

function Set-NvpwrSignature {
    param($Package, $Mode)
    if ($Mode -eq 'Off') { return }
    $now = Get-Date
    $cert = Get-ChildItem Cert:\CurrentUser\My -CodeSigningCert |
        Where-Object { $_.Subject -eq 'CN=NvpwrControl Test Driver 2026' -and $_.HasPrivateKey -and
            $_.NotBefore -le $now -and $_.NotAfter -gt $now } |
        Sort-Object NotAfter -Descending | Select-Object -First 1
    $kits = [Environment]::GetFolderPath('ProgramFilesX86')
    $tool = Get-ChildItem "$kits\Windows Kits\10\bin\*\x64\signtool.exe" -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending | Select-Object -First 1
    if (!$cert -or !$tool) {
        if ($Mode -eq 'Required') { throw 'Project test certificate with private key or SignTool missing.' }
        Write-Warning 'No usable test certificate or SignTool. Packaging an unsigned driver.'
        return
    }
    $sys = Join-Path $Package 'Nvpwr.sys'
    & $tool.FullName sign /fd sha256 /s My /sha1 $cert.Thumbprint $sys | Out-Host
    if ($LASTEXITCODE) { throw 'SignTool failed.' }
    $signature = Get-AuthenticodeSignature -LiteralPath $sys
    if ($signature.SignerCertificate.Thumbprint -ne $cert.Thumbprint -or
        $signature.Status -notin 'Valid','NotTrusted') { throw "Invalid signature: $($signature.Status)" }
    [IO.File]::WriteAllBytes("$Package\NvpwrTest.cer", $cert.RawData)
}

function Assert-NvpwrTarget {
    param($Path, $Expected, $Table)
    $bytes = [IO.File]::ReadAllBytes($Path)
    $pe = [BitConverter]::ToInt32($bytes, 60)
    if ([BitConverter]::ToUInt32($bytes, $pe) -ne 0x4550 -or
        [BitConverter]::ToUInt16($bytes, $pe + 4) -ne 0x8664 -or
        [BitConverter]::ToUInt16($bytes, $pe + 92) -ne 1) { throw "Expected a native x64 PE: $Path" }
    $strings = [Text.Encoding]::Unicode.GetString($bytes)
    $hex = [BitConverter]::ToString($bytes)
    foreach ($row in $Table.Rows) {
        $identity = [BitConverter]::ToString([BitConverter]::GetBytes($row.TimeDateStamp) + [BitConverter]::GetBytes($row.SizeOfImage))
        $wanted = $row.Tag -in $Expected.Tag
        if ($strings.Contains($row.Tag + [char]0) -ne $wanted -or $hex.Contains($identity) -ne $wanted) {
            throw "Unexpected embedded version set for $($row.Tag): $Path"
        }
    }
}

function Write-NvpwrManifest {
    param($Package, $Target, $Configuration, $Rows, $BuildId)
    $sys = Join-Path $Package 'Nvpwr.sys'
    $signing = 'N/A'
    if (Test-Path -LiteralPath $sys) {
        $signature = Get-AuthenticodeSignature -LiteralPath $sys
        $signing = $signature.Status.ToString()
    }
    $manifest = [ordered]@{
        projectVersion = (Get-Content "$PSScriptRoot\..\VERSION.txt" -Raw).Trim()
        buildId = $BuildId
        createdUtc = [DateTime]::UtcNow.ToString('o')
        configuration = $Configuration
        platform = 'x64'
        target = $Target
        nvidia = @(foreach ($r in $Rows) {
            [ordered]@{version=$r.Tag; timeDateStamp=('0x{0:X8}' -f $r.TimeDateStamp); sizeOfImage=('0x{0:X8}' -f $r.SizeOfImage)}
        })
        signatureStatus = $signing
        files = @(Get-ChildItem -LiteralPath $Package -File | Sort-Object Name | ForEach-Object {
            [ordered]@{name=$_.Name; bytes=$_.Length; sha256=(Get-FileHash -LiteralPath $_.FullName).Hash}
        })
    }
    $manifest | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath "$Package\manifest.json" -Encoding UTF8
}

function Publish-NvpwrPackage($Root, $Package, $Destination, $Id) {
    $backup = Join-Path $Root "artifacts\history\$Id"
    if ($Package -ne "$Root\artifacts\work\$Id\package" -or
        $Id -notmatch '^\d{8}-\d{6}-[a-f0-9]{6}$' -or
        $Destination -notin "$Root\dist","$Root\artifacts\builds\$Id") { throw 'Invalid publication path.' }
    foreach ($dir in @($Root,"$Root\artifacts","$Root\artifacts\history","$Root\artifacts\builds",
                       "$Root\artifacts\work","$Root\artifacts\work\$Id",$Package,$Destination)) {
        if ((Test-Path -LiteralPath $dir) -and ((Get-Item -LiteralPath $dir).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Refusing to move a linked directory: $dir"
        }
    }
    $previous = Test-Path -LiteralPath $Destination
    if ($previous) {
        if ($Destination -ne "$Root\dist" -or (Test-Path -LiteralPath $backup)) { throw 'Output collision.' }
        if ((Test-Path -LiteralPath "$Destination\NvpwrTest.cer") -and !(Test-Path -LiteralPath "$Package\NvpwrTest.cer")) {
            throw "Cannot replace test-signed dist with an unsigned build. Output retained at $Package."
        }
        $null = [IO.Directory]::CreateDirectory((Split-Path $backup))
        [IO.Directory]::Move($Destination, $backup)
    }
    try {
        $null = [IO.Directory]::CreateDirectory((Split-Path $Destination))
        [IO.Directory]::Move($Package, $Destination)
    } catch {
        if ($previous -and !(Test-Path -LiteralPath $Destination)) { [IO.Directory]::Move($backup, $Destination) }
        throw
    }
}
