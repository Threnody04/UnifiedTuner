$script:TableAnchor = 'static const NVPWR_KNOWN_BUILD g_KnownBuilds[] = {'
$script:RowPattern  = '^\s*\{\s*(0x[0-9A-Fa-f]{8})u\s*,\s*(0x[0-9A-Fa-f]{8})u\s*,\s*L"(?<tag>[^"]*)"\s*\}(?<comma>,?)\s*(?<comment>/\*.*\*/)?\s*$'

function ConvertFrom-HexU32 {
    param([string] $Text)
    return [uint32] ([int64] [Convert]::ToUInt32($Text, 16))
}

function Get-KnownBuildTable {
    param([string] $Path)

    if (-not (Test-Path -LiteralPath $Path)) {
        throw "driver source not found: $Path"
    }
    # Read as explicit UTF-8: Windows PowerShell 5.1 decodes BOM-less files with
    # the active ANSI code page, which corrupts the em dashes in the comments and
    # would write that corruption back on save.
    $lines = @([IO.File]::ReadAllLines($Path, [Text.Encoding]::UTF8))
    $anchorIndex = -1
    for ($i = 0; $i -lt $lines.Count; $i++) {
        if ($lines[$i].Contains($script:TableAnchor)) { $anchorIndex = $i; break }
    }
    if ($anchorIndex -lt 0) {
        throw "the g_KnownBuilds table was not found in $Path. The script mirrors that layout; verify the source before adapting."
    }

    $endIndex = -1
    for ($i = $anchorIndex + 1; $i -lt $lines.Count; $i++) {
        if ($lines[$i] -match '^\s*\};') { $endIndex = $i; break }
    }
    if ($endIndex -lt 0) {
        throw "the g_KnownBuilds table in $Path is not terminated by '};'."
    }

    $rows = New-Object System.Collections.Generic.List[object]
    for ($i = $anchorIndex + 1; $i -lt $endIndex; $i++) {
        $line = $lines[$i]
        if ($line -match $script:RowPattern) {
            $rows.Add([pscustomobject]@{
                LineIndex     = $i
                TimeDateStamp = ConvertFrom-HexU32 $Matches[1]
                SizeOfImage   = ConvertFrom-HexU32 $Matches[2]
                Tag           = $Matches['tag']
                HasComma      = ($Matches['comma'] -eq ',')
                Raw           = $line
            })
            continue
        }
        if ($line.Trim() -eq '') { continue }
        throw ("unparsed line inside the g_KnownBuilds table (line {0}): {1}" -f ($i + 1), $line.Trim())
    }

    if (!$rows.Count) { throw "Empty build table: $Path" }
    foreach ($row in $rows) {
        if ($row.Tag -notmatch '^[0-9]{3}\.[0-9]{2}$' -or
            @($rows | Where-Object Tag -eq $row.Tag).Count -ne 1 -or
            @($rows | Where-Object TimeDateStamp -eq $row.TimeDateStamp).Count -ne 1) {
            throw "Invalid or duplicate build identity: $($row.Raw)"
        }
        if ($row -ne $rows[-1] -and !$row.HasComma) { throw "Missing separator after $($row.Tag)" }
    }
    return [pscustomobject]@{
        Path        = $Path
        Lines       = $lines
        AnchorIndex = $anchorIndex
        EndIndex    = $endIndex
        Rows        = $rows
    }
}
