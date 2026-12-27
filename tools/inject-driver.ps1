<#
.SYNOPSIS
    Injecte le pilote eMMC de diagnostic dans les images d'une clé de démarrage
    Windows, et active testsigning dans le BCD de cette clé.

.DESCRIPTION
    Le script travaille UNIQUEMENT sur la clé désignée par -DriveLetter :

      1. vérifie que la cible n'est pas le disque système (et refuse sinon) ;
      2. monte sources\boot.wim (index 2 par défaut) dans un dossier temporaire,
         y ajoute le pilote avec DISM, puis démonte en enregistrant ;
      3. fait de même pour sources\install.wim si -IncludeInstallWim est passé ;
      4. active testsigning dans le BCD de la clé ;
      5. en cas d'erreur, démonte l'image SANS enregistrer.

    Ce que le script ne fait jamais : aucune opération de formatage, de
    partitionnement ou d'écriture sur un disque interne. Il n'ouvre que des
    fichiers .wim de la clé, le BCD de la clé, et le magasin de pilotes des
    images montées. Les garde-fous de la section « sécurité » ci-dessous ne
    peuvent pas être désactivés par un commutateur : s'ils échouent, le script
    s'arrête.

    ATTENTION — ce que ce pilote n'est pas : c'est un pilote de DIAGNOSTIC, en
    lecture seule. Il n'expose aucun stockage. Il ne permet PAS à
    l'installateur de Windows de voir l'eMMC, et ne permet donc pas d'installer
    Windows. Voir drivers/emmc/integration.md.

.PARAMETER DriveLetter
    Lettre de la clé (une seule lettre, par exemple E).

.PARAMETER DriverDir
    Dossier du paquet signé : msdc.inf, msdc.sys, msdc.cat.

.PARAMETER BootWimIndex
    Index de l'image dans sources\boot.wim. Défaut 2 (WinPE « setup » des
    images Windows client ; les index réels sont affichés par le script et
    vérifiés avant le montage).

.PARAMETER IncludeInstallWim
    Ajouter aussi le pilote à sources\install.wim.

.PARAMETER InstallWimIndex
    Index de l'image dans sources\install.wim (défaut 1).

.PARAMETER MountRoot
    Dossier de montage temporaire. Par défaut sous %TEMP%, jamais dans le dépôt.

.PARAMETER NoIntegrityChecks
    Active aussi « nointegritychecks » dans le BCD de la clé. Some build
    environments need it when testsigning alone is not enough; it is NOT set by
    default because it weakens code-integrity checks.

.PARAMETER DryRun
    Vérifie tout et affiche le plan, sans monter d'image et sans toucher au BCD.

.NOTES
    État : écrit et analysé syntaxiquement en CI. Le garde-fou « refuse le
    disque système » est exercé en CI sur un vrai volume. Le reste du chemin
    (montage DISM, BCD) n'a JAMAIS été exécuté : il demande une clé de
    démarrage et une image Windows ARM64, et il n'existe aucune preuve de
    fonctionnement à ce jour.
#>

[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidatePattern('^[A-Za-z]$')]
    [string] $DriveLetter,

    [Parameter(Mandatory = $true)]
    [string] $DriverDir,

    [int] $BootWimIndex = 2,
    [switch] $IncludeInstallWim,
    [int] $InstallWimIndex = 1,
    [string] $MountRoot = '',
    [switch] $NoIntegrityChecks,
    [switch] $DryRun
)

$ErrorActionPreference = 'Continue'

function Write-Step {
    param([string] $Message)
    Write-Host ''
    Write-Host "== $Message" -ForegroundColor Cyan
}

function Write-Warn {
    param([string] $Message)
    Write-Host "!! $Message" -ForegroundColor Yellow
}

function Invoke-Native {
    param(
        [Parameter(Mandatory = $true)][string]   $FilePath,
        [Parameter(Mandatory = $true)][string[]] $Arguments
    )
    Write-Verbose ("exécution : {0} {1}" -f $FilePath, ($Arguments -join ' '))
    $output = & $FilePath @Arguments 2>&1
    return [pscustomobject]@{ ExitCode = $LASTEXITCODE; Output = $output }
}

function Test-Administrator {
    return ([Security.Principal.WindowsPrincipal] [Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
        [Security.Principal.WindowsBuiltInRole]::Administrator)
}

# --------------------------------------------------------------------------
# SÉCURITÉ — ces contrôles ne se contournent pas
# --------------------------------------------------------------------------

# The safety checks below use the Storage module (Get-Volume, Get-Partition,
# Get-Disk). Without it the first call dies with a CommandNotFoundException in
# the middle of the guard rails, which reads like a broken guard. Say it plainly
# instead (audit A-17).
foreach ($applet in @('Get-Volume', 'Get-Partition', 'Get-Disk')) {
    if (-not (Get-Command $applet -ErrorAction SilentlyContinue)) {
        throw ("refus : la commande '$applet' est absente de cette session (module Storage non charge ?). " +
               "Les garde-fous de ce script en dependent : lancez-le depuis une session Windows PowerShell complete.")
    }
}

$targetLetter = $DriveLetter.ToUpperInvariant()
$targetDrive = $targetLetter + ':'
$systemDrive = $env:SystemDrive.ToUpperInvariant()
$systemDriveLetter = $systemDrive.Substring(0, 1)

Write-Step 'sécurité : la cible est-elle le disque système ?'

if ($targetDrive -eq $systemDrive) {
    throw "refus : $targetDrive est la lettre du disque système de ce PC ($systemDrive). Le script ne travaille que sur une clé."
}
if ($targetLetter -eq $systemDriveLetter) {
    throw "refus : $targetDrive correspond au disque système ($systemDrive)."
}

$volume = Get-Volume -DriveLetter $targetLetter -ErrorAction SilentlyContinue
if (-not $volume) {
    throw "refus : aucun volume sur $targetDrive (lettre inexistante ou non montée)."
}

$partition = Get-Partition -DriveLetter $targetLetter -ErrorAction SilentlyContinue
if (-not $partition) {
    throw "refus : impossible de lire la partition de $targetDrive."
}

$disk = Get-Disk -Number $partition.DiskNumber -ErrorAction SilentlyContinue
if (-not $disk) {
    throw "refus : impossible de lire le disque n°$($partition.DiskNumber)."
}

$systemPartition = Get-Partition -DriveLetter $systemDriveLetter -ErrorAction SilentlyContinue
$systemDiskNumber = -1
if ($systemPartition) { $systemDiskNumber = $systemPartition.DiskNumber }

if ($disk.IsSystem -or $disk.IsBoot) {
    throw "refus : le disque n°$($disk.Number) porte le système ou le démarrage de ce PC."
}
if ($disk.Number -eq $systemDiskNumber) {
    throw "refus : le disque n°$($disk.Number) est le disque système."
}
if ($disk.BusType -notin @('USB', 'SD', 'MMC')) {
    throw "refus : le disque n°$($disk.Number) est de type '$($disk.BusType)', pas une clé USB/carte SD. Ce script ne touche qu'à un support amovible."
}

Write-Host "cible acceptée : $targetDrive (disque n°$($disk.Number), bus $($disk.BusType), volume $($volume.FileSystemType))"
if ($volume.FileSystemType -ne 'FAT32') {
    Write-Warn "le volume n'est pas en FAT32 : au démarrage UEFI, la partition de démarrage doit être en FAT32. À vérifier sur la clé."
}

if (-not (Test-Administrator)) {
    throw 'refus : ce script exige des droits administrateur (DISM, bcdedit).'
}

# --------------------------------------------------------------------------
# Paquet du pilote
# --------------------------------------------------------------------------

Write-Step 'paquet du pilote'
$DriverDir = [System.IO.Path]::GetFullPath($DriverDir)
foreach ($name in @('msdc.inf', 'msdc.sys')) {
    $path = Join-Path $DriverDir $name
    if (-not (Test-Path $path)) { throw "fichier manquant dans le paquet : $path" }
}

$catPath = Join-Path $DriverDir 'msdc.cat'
if (-not (Test-Path $catPath)) {
    throw "msdc.cat absent : signez d'abord le paquet (tools\sign-driver.ps1). DISM refuse un paquet sans catalogue."
}

$sysSignature = Get-AuthenticodeSignature -FilePath (Join-Path $DriverDir 'msdc.sys')
Write-Host "signature de msdc.sys : $($sysSignature.Status)"
if ($null -eq $sysSignature.SignerCertificate) {
    throw 'msdc.sys n''est pas signé : lancez tools\sign-driver.ps1 avant l''injection.'
}

# --------------------------------------------------------------------------
# Images
# --------------------------------------------------------------------------

Write-Step 'images présentes sur la clé'
$bootWim = "$targetDrive\sources\boot.wim"
$installWim = "$targetDrive\sources\install.wim"

if (-not (Test-Path $bootWim)) { throw "introuvable : $bootWim" }

$bootImages = Get-WindowsImage -ImagePath $bootWim
$bootImages | ForEach-Object { Write-Host ("  boot.wim  index {0} : {1}" -f $_.ImageIndex, $_.ImageName) }
$bootIndexes = $bootImages | Select-Object -ExpandProperty ImageIndex
if ($bootIndexes -notcontains $BootWimIndex) {
    throw "boot.wim ne contient pas d'index $BootWimIndex (index disponibles : $($bootIndexes -join ', '))."
}

if ($IncludeInstallWim) {
    if (-not (Test-Path $installWim)) { throw "introuvable : $installWim" }
    $installImages = Get-WindowsImage -ImagePath $installWim
    $installImages | ForEach-Object { Write-Host ("  install.wim  index {0} : {1}" -f $_.ImageIndex, $_.ImageName) }
    $installIndexes = $installImages | Select-Object -ExpandProperty ImageIndex
    if ($installIndexes -notcontains $InstallWimIndex) {
        throw "install.wim ne contient pas d'index $InstallWimIndex (index disponibles : $($installIndexes -join ', '))."
    }
}

# --------------------------------------------------------------------------
# BCD de la clé
# --------------------------------------------------------------------------

Write-Step 'BCD de la clé'
$bcdCandidates = @(
    "$targetDrive\EFI\Microsoft\Boot\BCD",
    "$targetDrive\Boot\BCD"
)
$bcdPath = $null
foreach ($candidate in $bcdCandidates) {
    if (Test-Path $candidate) { $bcdPath = $candidate; break }
}
if (-not $bcdPath) {
    throw "aucun BCD trouvé sur $targetDrive (ni $($bcdCandidates[0]) ni $($bcdCandidates[1])). Clé créée par un autre outil ?"
}
Write-Host "BCD : $bcdPath"

$secureBootState = 'inconnu'
try {
    $secureBootState = if (Confirm-SecureBootUEFI) { 'activé' } else { 'désactivé' }
} catch {
    $secureBootState = 'non disponible (démarrage non UEFI ou cmdlet absent)'
}
Write-Host "Secure Boot sur CE PC : $secureBootState"
if ($secureBootState -eq 'activé') {
    Write-Warn "testsigning ne prend effet que si Secure Boot est désactivé sur la machine de test."
}

# --------------------------------------------------------------------------
# Plan / exécution
# --------------------------------------------------------------------------

$mountBase = $MountRoot
if (-not $mountBase) { $mountBase = Join-Path $env:TEMP 'cm1406-inject' }
$mountBase = [System.IO.Path]::GetFullPath($mountBase)

$plan = @(
    [pscustomobject]@{ Step = 'monter boot.wim';               Detail = "index $BootWimIndex -> $mountBase\boot" },
    [pscustomobject]@{ Step = 'ajouter le pilote à boot.wim';   Detail = "Add-WindowsDriver $DriverDir" },
    [pscustomobject]@{ Step = 'démonter boot.wim';              Detail = "enregistrer (ou abandonner en cas d'erreur)" }
)
if ($IncludeInstallWim) {
    $plan += [pscustomobject]@{ Step = 'monter install.wim';    Detail = "index $InstallWimIndex -> $mountBase\install" }
    $plan += [pscustomobject]@{ Step = 'ajouter le pilote à install.wim'; Detail = "Add-WindowsDriver $DriverDir" }
    $plan += [pscustomobject]@{ Step = 'démonter install.wim';  Detail = "enregistrer (ou abandonner en cas d'erreur)" }
}
$plan += [pscustomobject]@{ Step = 'testsigning';               Detail = "bcdedit /store $bcdPath /set {default} testsigning on" }
if ($NoIntegrityChecks) {
    $plan += [pscustomobject]@{ Step = 'nointegritychecks';     Detail = "bcdedit /store $bcdPath /set {default} nointegritychecks on" }
}

Write-Step 'plan'
for ($i = 0; $i -lt $plan.Count; $i++) {
    Write-Host ("  {0}. {1} — {2}" -f ($i + 1), $plan[$i].Step, $plan[$i].Detail)
}

if ($DryRun) {
    Write-Host ''
    Write-Host 'mode -DryRun : rien n''a été monté, rien n''a été modifié.'
    return
}

# --------------------------------------------------------------------------

function Add-DriverToImage {
    param(
        [Parameter(Mandatory = $true)][string] $ImagePath,
        [Parameter(Mandatory = $true)][int]    $ImageIndex,
        [Parameter(Mandatory = $true)][string] $MountPath,
        [Parameter(Mandatory = $true)][string] $PackageDirectory
    )

    $mounted = $false
    try {
        New-Item -Path $MountPath -ItemType Directory -Force | Out-Null

        Write-Host "montage de $ImagePath (index $ImageIndex) vers $MountPath"
        Mount-WindowsImage -ImagePath $ImagePath -Index $ImageIndex -Path $MountPath -ErrorAction Stop | Out-Null
        $mounted = $true

        Write-Host "ajout du pilote $PackageDirectory"
        Add-WindowsDriver -Path $MountPath -Driver $PackageDirectory -Recurse -ForceUnsigned -ErrorAction Stop | ForEach-Object {
            Write-Host ("  ajouté : {0} ({1})" -f $_.Driver, $_.ClassName)
        }

        $staged = Get-WindowsDriver -Path $MountPath -All -ErrorAction Stop |
            Where-Object { $_.Driver -like '*msdc*' -or $_.OriginalFileName -like '*msdc*' }
        if (-not $staged) {
            throw "le pilote n'apparaît pas dans le magasin de l'image après Add-WindowsDriver."
        }
        $staged | ForEach-Object { Write-Host ("  présent : {0}" -f $_.Driver) }

        Write-Host "démontage en enregistrant"
        Dismount-WindowsImage -Path $MountPath -Save -ErrorAction Stop | Out-Null
        $mounted = $false
    } catch {
        if ($mounted) {
            Write-Warn "erreur : démontage SANS enregistrer (l'image reste comme avant)"
            try {
                Dismount-WindowsImage -Path $MountPath -Discard -ErrorAction Stop | Out-Null
            } catch {
                Write-Warn "le démontage d'abandon a échoué aussi : $($_.Exception.Message)"
            }
        }
        throw
    } finally {
        if (Test-Path $MountPath) {
            $leftover = Get-ChildItem -Path $MountPath -Force -ErrorAction SilentlyContinue
            if (-not $leftover) { Remove-Item -Path $MountPath -Force -Recurse -ErrorAction SilentlyContinue }
        }
    }
}

Write-Step "injection dans boot.wim (index $BootWimIndex)"
Add-DriverToImage -ImagePath $bootWim -ImageIndex $BootWimIndex `
    -MountPath (Join-Path $mountBase 'boot') -PackageDirectory $DriverDir

if ($IncludeInstallWim) {
    Write-Step "injection dans install.wim (index $InstallWimIndex)"
    Add-DriverToImage -ImagePath $installWim -ImageIndex $InstallWimIndex `
        -MountPath (Join-Path $mountBase 'install') -PackageDirectory $DriverDir
}

# --------------------------------------------------------------------------
# testsigning dans le BCD de la clé
# --------------------------------------------------------------------------

Write-Step 'activation de testsigning dans le BCD de la clé'
$bcdArguments = @('/store', $bcdPath, '/set', '{default}', 'testsigning', 'on')
$result = Invoke-Native -FilePath 'bcdedit.exe' -Arguments $bcdArguments
$result.Output | ForEach-Object { Write-Host $_ }
if ($result.ExitCode -ne 0) { throw "bcdedit a échoué (code $($result.ExitCode))." }

if ($NoIntegrityChecks) {
    $bcdArguments = @('/store', $bcdPath, '/set', '{default}', 'nointegritychecks', 'on')
    $result = Invoke-Native -FilePath 'bcdedit.exe' -Arguments $bcdArguments
    $result.Output | ForEach-Object { Write-Host $_ }
    if ($result.ExitCode -ne 0) { throw "bcdedit a échoué sur nointegritychecks (code $($result.ExitCode))." }
}

Write-Step 'relecture du BCD'
$result = Invoke-Native -FilePath 'bcdedit.exe' -Arguments @('/store', $bcdPath, '/enum', '{default}')
$result.Output | ForEach-Object { Write-Host $_ }
if ($result.ExitCode -ne 0) { throw "bcdedit /enum a échoué (code $($result.ExitCode))." }

$bcdText = ($result.Output | Out-String)
if ($bcdText -notmatch 'testsigning\s+Yes') {
    Write-Warn "« testsigning Yes » n'apparaît pas dans le BCD relu : à vérifier manuellement."
}

Write-Host ''
Write-Host 'injection terminée.'
Write-Host 'Rappel : le pilote injecté est un pilote de diagnostic en lecture seule.'
Write-Host 'Il ne donne PAS à l''installateur Windows accès à l''eMMC. Voir drivers/emmc/integration.md.'
