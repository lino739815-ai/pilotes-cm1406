<#
.SYNOPSIS
    Crée un certificat de test jetable et signe un pilote graphique CM1406.
.PARAMETER Path
    Dossier contenant le .sys et le .inf (ex. drivers/gpu-mali/wddm).
#>
param(
    [Parameter(Mandatory = $true)]
    [string]$Path
)

$ErrorActionPreference = 'Stop'

$sys = Get-ChildItem -Path $Path -Filter '*.sys' | Select-Object -First 1
$inf = Get-ChildItem -Path $Path -Filter '*.inf' | Select-Object -First 1
if (-not $sys -or -not $inf) {
    throw "Attendu .sys et .inf dans $Path"
}

$certName = 'CM1406-Graphics-Test'
$cert = Get-ChildItem Cert:\LocalMachine\My | Where-Object { $_.Subject -eq "CN=$certName" } | Select-Object -First 1
if (-not $cert) {
    $cert = New-SelfSignedCertificate -Type CodeSigningCert `
        -Subject "CN=$certName" -CertStoreLocation Cert:\LocalMachine\My
}

$root = $cert.Thumbprint
& signtool sign /sha1 $root /fd sha256 $sys.FullName
& inf2cat /driver:$Path /os:11_ARM64
$cat = Join-Path $Path ($inf.BaseName + '.cat')
& signtool sign /sha1 $root /fd sha256 $cat

Write-Host "Signé : $($sys.Name), $(Split-Path $cat -Leaf)"
