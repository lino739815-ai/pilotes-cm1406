<#
.SYNOPSIS
    Fails the build if a source file performs a hardware WRITE.

.DESCRIPTION
    This repository's rule: a skeleton or a diagnostic driver must not write to
    a register or an I/O port unless it is explicitly reviewed and announced.

    The eMMC diagnostic (drivers/emmc/diagnostic/msdc.c) is described everywhere as "read only":
    it maps the controller window and prints what it reads. That promise was
    only a comment until now. This script makes it a check.

    Why only writes and not reads: a diagnostic is allowed to read registers,
    that is its whole purpose. What it must never do is change the state of the
    machine.

    Comments are stripped before scanning, because the sources talk about the
    forbidden primitives in order to say they do not use them. A mention in a
    comment is not a call.

    The script also proves it can fail: it scans a throw-away line that does
    contain a write, and refuses to report success if that line goes unnoticed.

.PARAMETER Path
    File or directory to scan.

.PARAMETER Include
    File patterns to scan when -Path is a directory. Default: *.c and *.h.

.PARAMETER Forbidden
    Substrings that must not appear in code. Default: the register and port
    write primitives of the Windows kernel.

.PARAMETER Quiet
    Do not print the per-file summary.

.NOTES
    Pure ASCII on purpose: Windows PowerShell 5.1 decodes a .ps1 without a BOM
    as ANSI, and the CI refuses a non-ASCII script without a BOM.
#>

[CmdletBinding()]
param(
    [string]   $Path = '.',
    [string[]] $Include = @('*.c', '*.h'),
    [string[]] $Forbidden = @('WRITE_REGISTER_', 'WRITE_PORT_'),
    [switch]   $Quiet
)

$ErrorActionPreference = 'Stop'

function Get-CodeOnly {
    <#
        Removes // and /* */ comments from a block of lines, keeping the line
        count so that a reported line number is the real one.
    #>
    param([string[]] $Lines)

    $code = New-Object System.Collections.Generic.List[string]
    $inBlock = $false

    foreach ($line in $Lines) {
        $clean = ''
        $i = 0
        while ($i -lt $line.Length) {
            if ($inBlock) {
                $close = $line.IndexOf('*/', $i)
                if ($close -lt 0) { $i = $line.Length; break }
                $inBlock = $false
                $i = $close + 2
            }
            else {
                $open = $line.IndexOf('/*', $i)
                $slashes = $line.IndexOf('//', $i)
                if ($slashes -ge 0 -and ($open -lt 0 -or $slashes -lt $open)) {
                    $clean += $line.Substring($i, $slashes - $i)
                    $i = $line.Length
                    break
                }
                if ($open -lt 0) {
                    $clean += $line.Substring($i)
                    $i = $line.Length
                    break
                }
                $clean += $line.Substring($i, $open - $i)
                $inBlock = $true
                $i = $open + 2
            }
        }
        $code.Add($clean)
    }

    return $code
}

function Find-ForbiddenInFile {
    param(
        [string]   $File,
        [string[]] $Words
    )

    $lines = Get-Content -LiteralPath $File
    $code = Get-CodeOnly -Lines $lines
    $hits = New-Object System.Collections.Generic.List[object]

    for ($n = 0; $n -lt $code.Count; $n++) {
        foreach ($word in $Words) {
            if ($code[$n].IndexOf($word, [System.StringComparison]::Ordinal) -ge 0) {
                $hits.Add([pscustomobject]@{ Line = ($n + 1); Word = $word; Text = $lines[$n].Trim() })
            }
        }
    }

    return $hits
}

# --------------------------------------------------------------------------
# Files to scan
# --------------------------------------------------------------------------

if (-not (Test-Path $Path)) {
    throw "path not found: $Path"
}

$files = @()
if (Test-Path $Path -PathType Leaf) {
    $files = @(Get-Item -LiteralPath $Path)
}
else {
    foreach ($pattern in $Include) {
        $files += @(Get-ChildItem -LiteralPath $Path -Recurse -File -Filter $pattern -ErrorAction SilentlyContinue)
    }
}

if ($files.Count -eq 0) {
    throw "no file matched $($Include -join ', ') under $Path - a guard that scans nothing proves nothing"
}

# --------------------------------------------------------------------------
# Self-test: the same scanner must catch a real write, and must ignore a
# comment that merely names it.
# --------------------------------------------------------------------------

$probeDir = Join-Path ([System.IO.Path]::GetTempPath()) ('readonly-guard-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $probeDir -Force | Out-Null
try {
    $positive = Join-Path $probeDir 'positive.c'
    @(
        'void f(void) {',
        '    WRITE_REGISTER_ULONG((PULONG)0, 1);',
        '}'
    ) | Set-Content -LiteralPath $positive -Encoding ASCII

    $negative = Join-Path $probeDir 'negative.c'
    @(
        '/* this file never calls WRITE_REGISTER_ULONG */',
        'void g(void) {',
        '    /* WRITE_PORT_ULONG is named here on purpose */',
        '    ULONG x = READ_REGISTER_ULONG((PULONG)0);',
        '}'
    ) | Set-Content -LiteralPath $negative -Encoding ASCII

    $caught = Find-ForbiddenInFile -File $positive -Words $Forbidden
    if ($caught.Count -eq 0) {
        throw 'self-test failed: the guard does not catch a real WRITE_REGISTER_ULONG line'
    }

    $ignored = Find-ForbiddenInFile -File $negative -Words $Forbidden
    if ($ignored.Count -ne 0) {
        throw 'self-test failed: the guard flags a mention inside a comment'
    }

    Write-Host 'self-test: a real write is caught, a comment mentioning it is not'
}
finally {
    Remove-Item -LiteralPath $probeDir -Recurse -Force -ErrorAction SilentlyContinue
}

# --------------------------------------------------------------------------
# Real scan
# --------------------------------------------------------------------------

$total = 0
foreach ($file in $files) {
    $hits = Find-ForbiddenInFile -File $file.FullName -Words $Forbidden
    if ($hits.Count -eq 0) {
        if (-not $Quiet) { Write-Host ("  {0}: no hardware write" -f $file.Name) }
        continue
    }

    foreach ($hit in $hits) {
        $total++
        Write-Host ("::error file={0},line={1}::{2} is a hardware write; this file must stay read-only" -f $file.Name, $hit.Line, $hit.Word)
        Write-Host ("    {0}" -f $hit.Text)
    }
}

if ($total -gt 0) {
    throw ("{0} hardware write(s) found in {1} file(s)" -f $total, $files.Count)
}

Write-Host ("checked {0} file(s): no hardware write" -f $files.Count)
