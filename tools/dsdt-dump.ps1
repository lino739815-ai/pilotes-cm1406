# tools/dsdt-dump.ps1 - Extraire et analyser le DSDT du CM1406 sous Windows.
#
# Le miniport Mali et les pilotes display/backlight ont besoin des _HID et
# _CRS (fenetres MMIO, IRQ, GPIO) exposes par le firmware UEFI du tarkin.
# Ce script les sauvegarde et cherche les noeuds graphiques.
#
# Usage : powershell -ExecutionPolicy Bypass -File tools\dsdt-dump.ps1
#         (admin requis)

$ErrorActionPreference = "Stop"
$outDir = Join-Path $PSScriptRoot "..\out\dsdt"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

Write-Host "1) Extraction des tables ACPI..."
try {
    acpidump.exe -b -t DSDT -n DSDT -f "$outDir\dsdt.raw"
} catch {
    Write-Warning "acpidump.exe introuvable (installe via WPT/WDK). Tentative WMI."
}

$dsdtPath = "$outDir\dsdt.raw"
if (-not (Test-Path $dsdtPath)) {
    Write-Warning "Pas de dsdt.raw ; essayez 'acpidump' (Windows SDK) ou iasl."
} else {
    Write-Host "2) Decompile en DSL..."
    try { iasl.exe -d "$dsdtPath" } catch { Write-Warning "iasl.exe introuvable (acpica.org)." }
}

$dslPath = "$outDir\dsdt.dsl"
if (Test-Path $dslPath) {
    Write-Host "3) Recherche des noeuds graphiques..."
    $patterns = @{
        "GPU Mali (0x9093)"      = "MTK9093|M9093|9093"
        "GPU bloc MMIO 0x13000000" = "0x13000000"
        "mfgcfg 0x13fbf000"      = "0x13fbf000"
        "OVL0 0x14002000"        = "0x14002000"
        "RDMA0 0x14006000"       = "0x14006000"
        "DVO0 0x14017000"        = "0x14017000"
        "eDP TX 0x11b70000"      = "0x11b70000"
        "disp PWM 0x1100e000"    = "0x1100e000"
        "GIC SPI GPU job (271+32=303)" = "0x12F"
    }
    $report = @()
    foreach ($k in $patterns.Keys) {
        $hits = (Select-String -Path $dslPath -Pattern $patterns[$k] -AllMatches).Count
        $report += [pscustomobject]@{ Bloc = $k; Occurrences = $hits }
        Write-Host ("   {0,-30} {1}" -f $k, $hits)
    }
    $report | Format-Table | Out-String | Set-Content "$outDir\graphics-nodes.txt"

    Write-Host "4) _HID exposes :"
    Select-String -Path $dslPath -Pattern '_HID.*VEN_MTK|_HID.*"MTK' |
        ForEach-Object { Write-Host ("   " + $_.Line.Trim()) }
    Write-Host "Resultats dans $outDir"
} else {
    Write-Warning "Decompilation indisponible : installer iasl et re-executer."
}
