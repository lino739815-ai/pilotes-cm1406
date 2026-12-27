<#
.SYNOPSIS
    Finds sdport.h in an installed Windows Driver Kit and writes a summary of
    the parts a miniport driver needs.

.DESCRIPTION
    The contract of an SD port miniport lives in the WDK header sdport.h, which
    is not published on the web. This script reads it on a machine that has the
    WDK and writes a short summary: every structure and enum, the aliases and
    function-pointer types, and the helper prototypes the port offers.

    The header itself is NOT copied into the repository: the summary is written
    to a file the caller chooses (a CI artifact or a throw-away issue comment).

.PARAMETER OutputFile
    Where to write the summary. Default: sdport-summary.txt.

.PARAMETER IncludeRoot
    Root to search. Default: the Windows Kits 10 include directory.

.EXAMPLE
    ./tools/probe-sdport.ps1 -OutputFile "$env:RUNNER_TEMP/sdport-summary.txt"
#>
[CmdletBinding()]
param(
    [string]$OutputFile = 'sdport-summary.txt',
    [string]$IncludeRoot = ''
)

$ErrorActionPreference = 'Stop'

function Get-IncludeRoots {
    param([string]$Explicit)

    if ($Explicit) { return @($Explicit) }

    $roots = @()
    if (${env:ProgramFiles(x86)}) {
        $roots += (Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\Include')
    }
    if ($env:ProgramFiles) {
        $roots += (Join-Path $env:ProgramFiles 'Windows Kits\10\Include')
    }
    return $roots
}

function Find-SdportHeaders {
    param([string[]]$Roots)

    $found = @()
    foreach ($root in $Roots) {
        if (-not (Test-Path -LiteralPath $root)) { continue }
        $found += @(Get-ChildItem -LiteralPath $root -Recurse -Filter 'sdport.h' -File -ErrorAction SilentlyContinue)
    }
    return $found
}

# Splits the header into typedef blocks by walking the braces, so nested
# structures (the Supported bitfield, the Parameters union) are kept whole.
function Get-TypedefBlocks {
    param([string]$Text)

    $blocks = New-Object System.Collections.ArrayList
    $index = 0
    while (($index = $Text.IndexOf('typedef', $index)) -ge 0) {
        $open = $Text.IndexOf('{', $index)
        if ($open -lt 0) { break }

        $depth = 0
        $cursor = $open
        while ($cursor -lt $Text.Length) {
            $char = $Text[$cursor]
            if ($char -eq '{') { $depth++ }
            elseif ($char -eq '}') {
                $depth--
                if ($depth -eq 0) { break }
            }
            $cursor++
        }

        $end = $Text.IndexOf(';', $cursor)
        if ($end -lt 0) { break }

        [void]$blocks.Add($Text.Substring($index, $end - $index + 1))
        $index = $end + 1
    }
    return $blocks
}

# A block can end with several names, "} SDPORT_CAPABILITIES, *PSDPORT_CAPABILITIES;".
function Get-BlockNames {
    param([string]$Block)

    $close = $Block.LastIndexOf('}')
    if ($close -lt 0) { return @() }
    $tail = $Block.Substring($close + 1).Trim()
    if ($tail.EndsWith(';')) { $tail = $tail.Substring(0, $tail.Length - 1) }

    $names = @()
    foreach ($part in ($tail -split ',')) {
        $name = $part.Trim()
        while ($name.StartsWith('*')) { $name = $name.Substring(1).Trim() }
        if ($name) { $names += $name }
    }
    return $names
}

# Typedefs without braces: scalar aliases and function pointers.
function Get-SimpleTypedefs {
    param([string]$Text)

    $lines = $Text -replace "`r", '' -split "`n"
    $result = @()
    $buffer = ''
    foreach ($line in $lines) {
        $trimmed = $line.Trim()
        if ($trimmed -eq '') { if (-not $buffer) { continue } else { continue } }

        if ($buffer -eq '') {
            if (-not $trimmed.StartsWith('typedef')) { continue }
            if ($trimmed.Contains('{')) { continue }
            $buffer = $trimmed
        }
        else {
            $buffer = $buffer + ' ' + $trimmed
        }

        if ($buffer.EndsWith(';')) {
            $result += ($buffer -replace '\s+', ' ')
            $buffer = ''
        }
    }
    return $result
}

# Prints a named helper with the following lines, enough for a full prototype.
function Get-NamedChunks {
    param([string]$Text, [string]$Name, [int]$Following = 9)

    $lines = $Text -replace "`r", '' -split "`n"
    $chunks = @()
    for ($i = 0; $i -lt $lines.Length; $i++) {
        if ($lines[$i].Contains($Name)) {
            $to = [Math]::Min($lines.Length - 1, $i + $Following)
            $chunks += ($lines[$i..$to] -join "`n")
        }
    }
    return $chunks
}

$report = New-Object System.Collections.ArrayList
[void]$report.Add('# sdport.h summary (generated, not part of the repository)')
[void]$report.Add('')
[void]$report.Add("date: $(Get-Date -Format o)")

try {
    $roots = Get-IncludeRoots -Explicit $IncludeRoot
    [void]$report.Add("searched: $($roots -join '; ')")

    $headers = Find-SdportHeaders -Roots $roots
    if ($headers.Count -eq 0) {
        [void]$report.Add('')
        [void]$report.Add('RESULT: sdport.h not found. The WDK is missing or the include root is different.')
        $report -join "`n" | Set-Content -LiteralPath $OutputFile -Encoding UTF8
        Write-Host "sdport.h not found; summary written to $OutputFile"
        exit 2
    }

    foreach ($header in $headers) {
        $text = Get-Content -LiteralPath $header.FullName -Raw
        [void]$report.Add('')
        [void]$report.Add("## $($header.FullName)")
        [void]$report.Add("bytes: $($header.Length)")
        [void]$report.Add('')

        $blocks = Get-TypedefBlocks -Text $text
        [void]$report.Add("typedef blocks found: $($blocks.Count)")
        [void]$report.Add('')

        foreach ($block in $blocks) {
            $names = (Get-BlockNames -Block $block) -join ', '
            [void]$report.Add("### $names")
            [void]$report.Add('```c')
            [void]$report.Add(($block -replace "`r", '').Trim())
            [void]$report.Add('```')
            [void]$report.Add('')
        }

        [void]$report.Add('### typedefs without braces (aliases and function pointers)')
        [void]$report.Add('```c')
        foreach ($line in (Get-SimpleTypedefs -Text $text)) { [void]$report.Add($line) }
        [void]$report.Add('```')
        [void]$report.Add('')

        [void]$report.Add('### helpers offered by the port')
        [void]$report.Add('```c')
        foreach ($name in @('SdPortInitialize', 'SdPortCompleteRequest', 'SdPortReadRegister', 'SdPortWriteRegister', 'SdPortWait', 'SdPortGetSlotCount')) {
            foreach ($chunk in (Get-NamedChunks -Text $text -Name $name)) {
                [void]$report.Add($chunk)
                [void]$report.Add('---')
            }
        }
        [void]$report.Add('```')
    }
}
catch {
    [void]$report.Add('')
    [void]$report.Add("RESULT: the probe failed: $($_.Exception.Message)")
    [void]$report.Add($_.ScriptStackTrace)
    $report -join "`n" | Set-Content -LiteralPath $OutputFile -Encoding UTF8
    Write-Host "probe failed, summary written to $OutputFile"
    throw
}

$text = $report -join "`n"
$text | Set-Content -LiteralPath $OutputFile -Encoding UTF8
Write-Host "summary written to $OutputFile ($($text.Length) characters)"
