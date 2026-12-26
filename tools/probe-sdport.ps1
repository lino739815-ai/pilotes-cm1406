<#
.SYNOPSIS
    Finds sdport.h in an installed Windows Driver Kit and writes a summary of
    the parts a miniport driver needs.

.DESCRIPTION
    The contract of an SD port miniport lives in the WDK header sdport.h, which
    is not published on the web. This script reads it on a machine that has the
    WDK and writes a short summary: the structures a miniport fills, the bus
    operation and request types, the transfer methods, and the helper
    prototypes the port offers.

    The header itself is NOT copied into the repository: only names, field
    names, types and short signatures are written, into a file the caller
    chooses (a CI artifact, not a tracked file).

.PARAMETER OutputFile
    Where to write the summary. Default: sdport-summary.txt in the current
    directory.

.PARAMETER IncludeRoot
    Root to search, for example "C:\Program Files (x86)\Windows Kits\10\Include".
    Default: that directory, then the same path under $env:ProgramFiles.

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

    if ($Explicit) {
        return @($Explicit)
    }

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
# structures (such as the Supported bitfield) are kept whole.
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

# A typedef block can end with several names, for example
# "} SDPORT_CAPABILITIES, *PSDPORT_CAPABILITIES;". Returns all of them, without
# the pointer stars.
function Get-BlockNames {
    param([string]$Block)

    $match = [regex]::Match($Block, '\}([^;]*);\s*$')
    if (-not $match.Success) { return @() }

    $names = @()
    foreach ($part in ($match.Groups[1].Value -split ',')) {
        $name = $part.Trim().TrimStart('*').Trim()
        if ($name) { $names += $name }
    }
    return $names
}

function Get-Lines {
    param([string]$Text, [string]$Pattern, [int]$Context = 2)

    $lines = $Text -split "`n"
    $wanted = @()
    for ($i = 0; $i -lt $lines.Length; $i++) {
        if ($lines[$i] -match $Pattern) {
            $from = [Math]::Max(0, $i - $Context)
            $to = [Math]::Min($lines.Length - 1, $i + $Context)
            $wanted += ($lines[$from..$to] -join "`n")
        }
    }
    return $wanted
}

$roots = Get-IncludeRoots -Explicit $IncludeRoot
$headers = Find-SdportHeaders -Roots $roots

$report = New-Object System.Collections.ArrayList
[void]$report.Add('# sdport.h summary (generated, not part of the repository)')
[void]$report.Add('')
[void]$report.Add("date: $(Get-Date -Format o)")
[void]$report.Add("searched: $($roots -join '; ')")

if ($headers.Count -eq 0) {
    [void]$report.Add('')
    [void]$report.Add('RESULT: sdport.h not found. The WDK is missing or the include root is different.')
    $report -join "`n" | Set-Content -LiteralPath $OutputFile -Encoding UTF8
    Write-Host "sdport.h not found; summary written to $OutputFile"
    exit 2
}

$wanted = @(
    'SDPORT_INITIALIZATION_DATA',
    'SDPORT_CAPABILITIES',
    'SDPORT_BUS_OPERATION',
    'SDPORT_BUS_OPERATION_TYPE',
    'SDPORT_REQUEST',
    'SDPORT_COMMAND',
    'SDPORT_REQUEST_TYPE',
    'SDPORT_TRANSFER_METHOD',
    'SDPORT_TRANSFER_TYPE',
    'SDPORT_RESPONSE_TYPE'
)

foreach ($header in $headers) {
    $text = Get-Content -LiteralPath $header.FullName -Raw
    [void]$report.Add('')
    [void]$report.Add("## $($header.FullName)")
    [void]$report.Add("bytes: $($header.Length)")
    [void]$report.Add('')

    $blocks = Get-TypedefBlocks -Text $text
    [void]$report.Add("typedef blocks found: $($blocks.Count)")
    [void]$report.Add('')

    [void]$report.Add('### every typedef name in this header')
    foreach ($block in $blocks) {
        [void]$report.Add("- $((Get-BlockNames -Block $block) -join ', ')")
    }
    [void]$report.Add('')

    foreach ($name in $wanted) {
        $match = $blocks | Where-Object { (Get-BlockNames -Block $_) -contains $name } | Select-Object -First 1
        if ($match) {
            [void]$report.Add("### $name")
            [void]$report.Add('```c')
            [void]$report.Add($match.Trim())
            [void]$report.Add('```')
            [void]$report.Add('')
        }
        else {
            [void]$report.Add("### $name : absent")
            [void]$report.Add('')
        }
    }

    [void]$report.Add('### helper prototypes offered by the port')
    [void]$report.Add('```c')
    foreach ($name in @('SdPortInitialize', 'SdPortCompleteRequest', 'SdPortReadRegister', 'SdPortWriteRegister', 'SdPortWait')) {
        $hit = Get-Lines -Text $text -Pattern ("\b" + $name) -Context 8
        foreach ($chunk in $hit) { [void]$report.Add($chunk); [void]$report.Add('---') }
    }
    [void]$report.Add('```')
    [void]$report.Add('')

    [void]$report.Add('### transfer methods, PIO and DMA (comments included)')
    [void]$report.Add('```c')
    foreach ($chunk in (Get-Lines -Text $text -Pattern 'PIO|Pio|SgDma|ScatterGather|DmaDescriptorSize|VirtualBase|PhysicalBase|MmMapIoSpace' -Context 1)) {
        [void]$report.Add($chunk)
        [void]$report.Add('---')
    }
    [void]$report.Add('```')
    [void]$report.Add('')
}

$reportText = $report -join "`n"
$reportText | Set-Content -LiteralPath $OutputFile -Encoding UTF8
Write-Host "summary written to $OutputFile ($($reportText.Length) characters)"
Write-Host "headers found: $($headers.Count)"
