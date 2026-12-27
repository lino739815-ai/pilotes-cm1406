<#
.SYNOPSIS
    Signe le paquet du pilote eMMC (msdc) avec un certificat de test jetable.

.DESCRIPTION
    Ordre des opérations — l'ordre compte : le catalogue contient l'empreinte du
    .sys, donc le .sys doit être signé AVANT de générer le .cat.

      1. trouver (ou créer) un certificat auto-signé de signature de code dans
         la boutique personnelle de l'utilisateur courant ;
      2. signer msdc.sys ;
      3. générer msdc.cat avec inf2cat ;
      4. signer msdc.cat ;
      5. afficher l'état Authenticode des deux fichiers, et, sur demande,
         faire confiance au certificat sur CETTE machine.

    Ce que le script ne fait pas : il n'écrit sur aucun volume de disque, il ne
    formate rien, il ne partitionne rien. Il ne touche qu'aux fichiers du
    dossier du paquet, aux boutiques de certificats, et — uniquement si -Trust
    est passé — à la boutique de confiance de la machine locale.

    Aucune clé privée ne sort de la boutique de certificats : la clé est créée
    NON EXPORTABLE et seul le certificat PUBLIC est écrit sur disque (.cer).

.PARAMETER PackageDir
    Dossier contenant msdc.sys et msdc.inf. Par défaut la sortie du projet
    Visual Studio : drivers\emmc\diagnostic\build\ARM64\Release.

.PARAMETER CertSubject
    Sujet du certificat de test. Le même sujet est réutilisé d'une exécution à
    l'autre : le script ne crée pas de doublon.

.PARAMETER PfxPath
    Utiliser un certificat existant (fichier .pfx) au lieu d'en créer un. Le
    fichier doit être HORS du dépôt : c'est une clé privée, elle n'a rien à
    faire dans Git. Le script refuse un chemin situé dans le dépôt.

.PARAMETER PfxPassword
    Mot de passe du .pfx (SecureString). Demandé interactivement si absent.

.PARAMETER OsTargets
    Cibles passées à inf2cat. Le script essaie chaque valeur dans l'ordre et
    s'arrête à la première acceptée par l'inf2cat installé. Format imposé par
    l'outil : <OS>_<release>_<arch>, architecture en dernier — par exemple
    "10_VB_ARM64". « inf2cat /? » sur la machine donne la liste exacte.

.PARAMETER Trust
    Ajoute le certificat public à LocalMachine\Root et
    LocalMachine\TrustedPublisher — nécessaire pour que le pilote se charge sur
    la machine de test. Exige des droits administrateur.

.PARAMETER TimeStampUrl
    Horodatage RFC3161 optionnel. Inutile pour du test signing, utile si le
    certificat doit survivre à son expiration.

.NOTES
    État : écrit, analysé syntaxiquement en CI, et EXÉCUTÉ en CI sur un runner
    GitHub (artifact « msdc-arm64-release-signed »). Jamais exécuté sur le
    CM1406, jamais utilisé pour démarrer quoi que ce soit.
#>

[CmdletBinding()]
param(
    [string]   $PackageDir = '',
    [string]   $CertSubject = 'CN=CM1406 pilot test signing (do not trust)',
    [string]   $PfxPath = '',
    [securestring] $PfxPassword,
    # inf2cat n'accepte que des jetons de la forme <OS>_<release>_<arch>, avec
    # l'architecture EN DERNIER : "10_VB_ARM64", pas "10_ARM64_24H2". Liste
    # relevée dans la sortie de « inf2cat /? » du WDK 10.0.26100 (sonde CI,
    # run 51982433947), du plus récent au plus ancien.
    [string[]] $OsTargets = @('10_VB_ARM64', '10_RS5_ARM64', '10_RS4_ARM64', '10_RS3_ARM64', '10_GE_ARM64', '10_CO_ARM64', '10_NI_ARM64', '10_19H1_ARM64'),
    [switch]   $Trust,
    [string]   $TimeStampUrl = ''
)

$ErrorActionPreference = 'Continue'

# --------------------------------------------------------------------------
# Petits utilitaires
# --------------------------------------------------------------------------

function Write-Step {
    param([string] $Message)
    Write-Host ''
    Write-Host "== $Message" -ForegroundColor Cyan
}

function Invoke-Native {
    <# Lance un exécutable, renvoie code de sortie + sortie texte. #>
    param(
        [Parameter(Mandatory = $true)][string]   $FilePath,
        [Parameter(Mandatory = $true)][string[]] $Arguments
    )
    Write-Verbose ("exécution : {0} {1}" -f $FilePath, ($Arguments -join ' '))
    $output = & $FilePath @Arguments 2>&1
    $code = $LASTEXITCODE
    return [pscustomobject]@{ ExitCode = $code; Output = $output }
}

function Get-RepoRoot {
    <# Racine du dépôt, pour pouvoir refuser d'y déposer une clé privée. #>
    try {
        $root = & git -C $PSScriptRoot rev-parse --show-toplevel 2>$null
        if ($LASTEXITCODE -eq 0 -and $root) { return ([string]$root).Trim() }
    } catch {
        # git absent : on retombe sur le dossier parent de tools\
    }
    return [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
}

function Get-KitRoot {
    <# Racine du Windows Kits (SDK/WDK) d'après le registre. #>
    $keys = @(
        'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots',
        'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows Kits\Installed Roots'
    )
    foreach ($key in $keys) {
        $value = (Get-ItemProperty -Path $key -Name 'KitsRoot10' -ErrorAction SilentlyContinue).KitsRoot10
        if ($value) { return $value }
    }
    return $null
}

function Resolve-KitTool {
    <# Cherche un outil du kit : bin\<version>\<arch>\<outil>.exe, version la plus récente d'abord. #>
    param(
        [Parameter(Mandatory = $true)][string] $KitRoot,
        [Parameter(Mandatory = $true)][string] $ToolName
    )
    $binRoot = Join-Path $KitRoot 'bin'
    if (-not (Test-Path $binRoot)) { return $null }

    $versions = Get-ChildItem -Path $binRoot -Directory -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match '^10\.' } |
        Sort-Object -Property Name -Descending

    foreach ($version in $versions) {
        foreach ($arch in @('x64', 'x86')) {
            $candidate = Join-Path $version.FullName (Join-Path $arch ($ToolName + '.exe'))
            if (Test-Path $candidate) { return $candidate }
        }
    }
    return $null
}

function Get-TestCertificate {
    <#
        Renvoie un certificat de signature de code avec clé privée :
        - depuis un .pfx si -PfxPath est fourni ;
        - sinon un certificat existant correspondant au sujet ;
        - sinon un certificat auto-signé neuf (clé non exportable).
    #>
    param(
        [Parameter(Mandatory = $true)][string] $Subject,
        [string] $PfxFile,
        [securestring] $PfxPassword,
        [string] $RepoRoot
    )

    if ($PfxFile) {
        $full = [System.IO.Path]::GetFullPath($PfxFile)
        if ($full.StartsWith($RepoRoot, [System.StringComparison]::OrdinalIgnoreCase)) {
            throw "refus : '$full' est dans le dépôt. Une clé privée ne va pas dans Git."
        }
        if (-not (Test-Path $full)) { throw "fichier .pfx introuvable : $full" }

        $password = $PfxPassword
        if (-not $password) { $password = Read-Host -AsSecureString "Mot de passe du .pfx" }

        Write-Host "import du certificat depuis $full"
        return Import-PfxCertificate -FilePath $full -CertStoreLocation 'Cert:\CurrentUser\My' -Password $password
    }

    # Pas de paramètre dynamique -CodeSigningCert ici : il n'existe que si le
    # fournisseur de certificats est chargé, et son absence produit une erreur
    # de liaison de paramètre peu claire. On filtre sur l'usage étendu.
    $existing = Get-ChildItem -Path 'Cert:\CurrentUser\My' -ErrorAction SilentlyContinue |
        Where-Object {
            $_.Subject -eq $Subject -and
            $_.HasPrivateKey -and
            $_.NotAfter -gt (Get-Date).AddDays(7) -and
            @($_.EnhancedKeyUsageList | Where-Object { $_.FriendlyName -match 'Code Signing' }).Count -gt 0
        } |
        Sort-Object -Property NotAfter -Descending |
        Select-Object -First 1

    if ($existing) {
        Write-Host "certificat existant réutilisé : $($existing.Thumbprint)"
        return $existing
    }

    Write-Host 'création d''un certificat auto-signé de signature de code (clé non exportable)'
    return New-SelfSignedCertificate `
        -Type CodeSigningCert `
        -Subject $Subject `
        -CertStoreLocation 'Cert:\CurrentUser\My' `
        -KeyUsage DigitalSignature `
        -KeyAlgorithm RSA `
        -KeyLength 2048 `
        -KeyExportPolicy NonExportable `
        -NotAfter (Get-Date).AddYears(2)
}

# --------------------------------------------------------------------------
# 0. Vérifications d'entrée
# --------------------------------------------------------------------------

if (-not $PackageDir) {
    $PackageDir = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\drivers\emmc\diagnostic\build\ARM64\Release'))
}
$PackageDir = [System.IO.Path]::GetFullPath($PackageDir)

$sysPath = Join-Path $PackageDir 'msdc.sys'
$infPath = Join-Path $PackageDir 'msdc.inf'
$catPath = Join-Path $PackageDir 'msdc.cat'
$cerPath = Join-Path $PackageDir 'msdc-testsigning.cer'

foreach ($required in @($sysPath, $infPath)) {
    if (-not (Test-Path $required)) {
        throw "fichier manquant : $required — compilez d'abord (msbuild drivers\emmc\diagnostic\msdc.sln /p:Configuration=Release /p:Platform=ARM64 /p:SignMode=Off)."
    }
}
if ((Get-Item $sysPath).Length -lt 4096) {
    throw "msdc.sys ne fait que $((Get-Item $sysPath).Length) octets : ce n'est pas un binaire valide, le build a échoué."
}

# Le fournisseur de certificats (lecture de Cert:) vient du module
# Microsoft.PowerShell.Security. Selon la façon dont le script est lancé (par
# exemple depuis une session PowerShell 7 qui transmet son PSModulePath), il
# peut manquer : on le charge explicitement, puis on vérifie.
if (-not (Get-PSDrive -Name Cert -ErrorAction SilentlyContinue)) {
    Import-Module -Name Microsoft.PowerShell.Security -ErrorAction SilentlyContinue
}
if (-not (Get-PSDrive -Name Cert -ErrorAction SilentlyContinue)) {
    throw ("le fournisseur de certificats 'Cert:' est absent de cette session " +
           "(PSModulePath incomplet ?). Lancez le script depuis une session Windows PowerShell normale.")
}

$kitRoot = Get-KitRoot
if (-not $kitRoot) { throw 'Windows Kits introuvable (clé KitsRoot10 absente du registre). WDK installé ?' }

$signTool = Resolve-KitTool -KitRoot $kitRoot -ToolName 'signtool'
$inf2cat   = Resolve-KitTool -KitRoot $kitRoot -ToolName 'inf2cat'
if (-not $signTool) { throw "signtool.exe introuvable sous $kitRoot\bin" }
if (-not $inf2cat)  { throw "inf2cat.exe introuvable sous $kitRoot\bin" }

Write-Host ("PowerShell  : {0} ({1} bits)" -f $PSVersionTable.PSVersion, $(if ([Environment]::Is64BitProcess) { 64 } else { 32 }))
Write-Host "paquet      : $PackageDir"
Write-Host "signtool    : $signTool"
Write-Host "inf2cat     : $inf2cat"

# --------------------------------------------------------------------------
# 1. Certificat
# --------------------------------------------------------------------------

Write-Step '1/5 certificat de test'
$repoRoot = Get-RepoRoot
$certificate = Get-TestCertificate -Subject $CertSubject -PfxFile $PfxPath -PfxPassword $PfxPassword -RepoRoot $repoRoot
if (-not $certificate) { throw 'aucun certificat obtenu.' }

Write-Host "sujet       : $($certificate.Subject)"
Write-Host "empreinte   : $($certificate.Thumbprint)"
Write-Host "expire le   : $($certificate.NotAfter)"

# Certificat public seulement : sert à faire confiance au certificat sur la
# machine de test, et ne permet pas de signer.
Export-Certificate -Cert $certificate -FilePath $cerPath -Type CERT -Force | Out-Null
Write-Host "certificat public exporté : $cerPath"

# --------------------------------------------------------------------------
# 2. Signature de msdc.sys
# --------------------------------------------------------------------------

Write-Step '2/5 signature de msdc.sys (doit précéder la création du .cat)'
$signArguments = @('sign', '/v', '/fd', 'sha256', '/sha1', $certificate.Thumbprint, '/s', 'My', '/ph')
if ($TimeStampUrl) { $signArguments += @('/tr', $TimeStampUrl, '/td', 'sha256') }
$signArguments += $sysPath

$result = Invoke-Native -FilePath $signTool -Arguments $signArguments
$result.Output | ForEach-Object { Write-Host $_ }
if ($result.ExitCode -ne 0) { throw "signtool a échoué sur msdc.sys (code $($result.ExitCode))." }

# --------------------------------------------------------------------------
# 3. Catalogue
# --------------------------------------------------------------------------

Write-Step '3/5 génération du catalogue avec inf2cat'
$catOk = $false
$usedOs = $null
$lastOutput = $null

foreach ($os in $OsTargets) {
    $result = Invoke-Native -FilePath $inf2cat -Arguments @("/driver:$PackageDir", "/os:$os", '/verbose')
    if ($result.ExitCode -eq 0) {
        $catOk = $true
        $usedOs = $os
        $lastOutput = $result.Output
        break
    }
    $lastOutput = $result.Output
    Write-Host "inf2cat : cible $os refusée, essai suivant"
}

if (-not $catOk) {
    $lastOutput | ForEach-Object { Write-Host $_ }
    Write-Host 'cibles essayées : ' + ($OsTargets -join ', ')
    Write-Host 'la liste acceptée par cet inf2cat est dans la sortie de : inf2cat /?'
    throw 'inf2cat a échoué pour toutes les cibles OS essayées.'
}

Write-Host "cible acceptée : $usedOs"
if (-not (Test-Path $catPath)) { throw "inf2cat n'a pas produit $catPath." }

# --------------------------------------------------------------------------
# 4. Signature du catalogue
# --------------------------------------------------------------------------

Write-Step '4/5 signature de msdc.cat'
$signArguments = @('sign', '/v', '/fd', 'sha256', '/sha1', $certificate.Thumbprint, '/s', 'My')
if ($TimeStampUrl) { $signArguments += @('/tr', $TimeStampUrl, '/td', 'sha256') }
$signArguments += $catPath

$result = Invoke-Native -FilePath $signTool -Arguments $signArguments
$result.Output | ForEach-Object { Write-Host $_ }
if ($result.ExitCode -ne 0) { throw "signtool a échoué sur msdc.cat (code $($result.ExitCode))." }

# --------------------------------------------------------------------------
# 5. Vérification et confiance locale optionnelle
# --------------------------------------------------------------------------

Write-Step '5/5 vérification'
$sysSignature = Get-AuthenticodeSignature -FilePath $sysPath
$catSignature = Get-AuthenticodeSignature -FilePath $catPath
Write-Host "msdc.sys : $($sysSignature.Status)  ($($sysSignature.StatusMessage))"
Write-Host "msdc.cat : $($catSignature.Status)"

if ($Trust) {
    $isAdmin = ([Security.Principal.WindowsPrincipal] [Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
        [Security.Principal.WindowsBuiltInRole]::Administrator)
    if (-not $isAdmin) { throw '-Trust exige des droits administrateur.' }

    Write-Host 'ajout du certificat à LocalMachine\Root et LocalMachine\TrustedPublisher'
    Import-Certificate -FilePath $cerPath -CertStoreLocation 'Cert:\LocalMachine\Root' | Out-Null
    Import-Certificate -FilePath $cerPath -CertStoreLocation 'Cert:\LocalMachine\TrustedPublisher' | Out-Null

    $sysSignature = Get-AuthenticodeSignature -FilePath $sysPath
    $catSignature = Get-AuthenticodeSignature -FilePath $catPath
    Write-Host "msdc.sys : $($sysSignature.Status)"
    Write-Host "msdc.cat : $($catSignature.Status)"
}

$packageFiles = Get-ChildItem -Path $PackageDir -File |
    Where-Object { $_.Extension -in @('.sys', '.inf', '.cat', '.cer') } |
    Sort-Object -Property Name

Write-Host ''
Write-Host 'paquet :'
foreach ($file in $packageFiles) {
    Write-Host ('  {0,8}  {1}' -f $file.Length, $file.Name)
}

# Un certificat auto-signé non approuvé donne un état autre que "Valid" : c'est
# attendu et ce n'est pas une erreur du script. En revanche, si le fichier n'a
# aucune signature du tout, quelque chose s'est mal passé.
if ($sysSignature.SignerCertificate -eq $null) { throw 'msdc.sys ne porte aucune signature après signtool.' }
if ($catSignature.SignerCertificate -eq $null) { throw 'msdc.cat ne porte aucune signature après signtool.' }

Write-Host ''
Write-Host 'fait. Pour injecter dans une clé de démarrage :'
Write-Host ("  powershell -ExecutionPolicy Bypass -File tools\inject-driver.ps1 -DriveLetter <lettre> -DriverDir `"$PackageDir`" -BootWimIndex 2")
