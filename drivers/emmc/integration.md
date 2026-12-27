# Intégration du pilote eMMC dans un Windows 11 ARM64 de test

Ce document décrit comment amener ce pilote jusqu'à une machine de test —
c'est-à-dire jusqu'à **voir s'il se charge et ce qu'il affiche**. Il ne décrit
pas une installation de Windows : voir la section « Limites », qui est la plus
importante du document.

---

## 1. Ce que ce pilote est, et ce qu'il n'est pas

**Ce qu'il est :** un pilote KMDF de **diagnostic en lecture seule** pour le
contrôleur MediaTek MSDC0 (eMMC) du MT8189. Il mappe la fenêtre de registres
déclarée par l'ACPI, journalise les ressources reçues et lit quelques registres.
Il n'écrit aucun registre et n'envoie aucune commande à la carte.

**Ce qu'il n'est pas — à lire avant toute manipulation :**

> **Il ne permet PAS à l'installateur de Windows de voir l'eMMC.**
> Il n'expose aucun stockage, aucun disque, aucun volume. Windows Setup ne
> trouvera donc **aucun disque** avec ce pilote : on ne peut pas installer
> Windows sur l'eMMC avec lui. C'est voulu et c'est cohérent avec la règle
> « aucune écriture sur l'eMMC ».

**Ce qu'il est censé permettre :** prouver, sur la machine réelle, que le
contrôleur est joignable, quelles ressources ACPI il reçoit (adresses,
interruption, ordre des fenêtres mémoire), et dans quel état sont ses registres
au démarrage. C'est l'étape 1 de `roadmap.md`.

---

## 2. Les trois niveaux de preuve

À garder en tête partout dans ce dépôt :

| Niveau | Ce que ça veut dire | Statut actuel |
|---|---|---|
| **Compilé** | le compilateur et l'éditeur de liens ont produit `msdc.sys` (ARM64, KMDF 1.15) | **oui**, CI `success`, 0 erreur / 0 avertissement en `/W4` |
| **Vérifié en CI** | le paquet a été signé avec un certificat de test jetable, le catalogue généré, les scripts analysés, le garde-fou « disque système » exercé sur un vrai volume | **oui** pour la signature et l'analyse de syntaxe ; **non** pour le montage DISM et le BCD |
| **Testé sur le Chromebook** | le pilote a été chargé sur la CM1406 et a produit un journal exploitable | **non — rien n'a jamais été chargé sur la machine** |

Tant que la troisième ligne dit « non », ce pilote ne prouve **rien** sur le
matériel. Il ne prouve pas que l'eMMC répond, ni que le chargeur de démarrage
expose le bon nœud ACPI.

---

## 3. Prérequis

### Sur le PC qui prépare la clé

- Windows x64 avec **Visual Studio 2022** + **WDK 10.0.26100** (outils ARM64).
- PowerShell 5.1 ou plus, session **administrateur** (DISM, bcdedit).
- Outils DISM et bcdedit (inclus dans Windows).

### Sur la clé

- Une clé USB (ou carte SD) d'au moins 8 Gio, **support amovible**.
- Une arborescence de démarrage **Windows 11 ARM64** déjà en place :
  `\sources\boot.wim`, `\sources\install.wim`, `\EFI\Microsoft\Boot\BCD`
  (ou `\Boot\BCD`). Les scripts ne créent **pas** cette arborescence : ils n'en
  préparent pas le support et ne le formatent pas.
- `boot.wim` index 2 = WinPE utilisé par l'installateur (à confirmer : le
  script affiche les index réels et refuse un index absent).

### Sur la machine de test (CM1406)

- **Secure Boot désactivé** — `testsigning` n'a aucun effet sinon.
- Un moyen de restauration connu (le pilote et les scripts n'écrivent pas sur
  l'eMMC, mais la machine doit rester récupérable en cas de fausse manœuvre
  ailleurs).
- Un **canal de lecture du journal** : sans lui, `DbgPrintEx` ne va nulle part.
  C'est l'étape 0 de `roadmap.md` et c'est un préalable, pas un détail.

---

## 4. Étape A — compiler

```bat
msbuild drivers\emmc\diagnostic\msdc.sln /p:Configuration=Release /p:Platform=ARM64 /p:SignMode=Off
```

Sortie : `drivers\emmc\diagnostic\build\ARM64\Release\` avec `msdc.sys`, `msdc.inf`, `msdc.cat`.

Sans signature, ce paquet ne s'installera nulle part : DISM refuse un paquet
sans catalogue, et le noyau refuse un pilote non signé.

## 5. Étape B — signer avec un certificat de test

```powershell
powershell -ExecutionPolicy Bypass -File tools\sign-driver.ps1
```

Par défaut le script prend `drivers\emmc\diagnostic\build\ARM64\Release`, crée (une seule fois) un
certificat auto-signé de signature de code dans `Cert:\CurrentUser\My`, signe
`msdc.sys`, génère `msdc.cat` avec **inf2cat**, signe `msdc.cat`, et exporte le
**certificat public** (`msdc-testsigning.cer`) à côté du paquet.

Options utiles :

| Option | Effet |
|---|---|
| `-PackageDir <dossier>` | paquet à signer (utile pour un artefact téléchargé depuis la CI) |
| `-Trust` | ajoute le certificat à `LocalMachine\Root` et `LocalMachine\TrustedPublisher` — **nécessaire sur la machine de test** |
| `-PfxPath <fichier>` / `-PfxPassword` | réutiliser un certificat existant, **hors du dépôt** (le script refuse un chemin dans le dépôt) |
| `-OsTargets 10_VB_ARM64` | forcer une cible inf2cat précise (format `<OS>_<release>_<arch>`, architecture en dernier ; `inf2cat /?` donne la liste) |

Garanties :

- la clé privée est créée **non exportable** et ne quitte jamais la boutique de
  certificats ; seul le certificat public est écrit sur disque ;
- aucun fichier de clé privée n'est jamais produit, donc rien à ignorer avec
  `.gitignore` — et **aucun fichier Windows n'est versionné** dans ce dépôt.

## 6. Étape C — injecter dans la clé

```powershell
powershell -ExecutionPolicy Bypass -File tools\inject-driver.ps1 `
    -DriveLetter E `
    -DriverDir drivers\emmc\diagnostic\build\ARM64\Release `
    -BootWimIndex 2
```

Ajouter aussi `install.wim` :

```powershell
    -IncludeInstallWim -InstallWimIndex 1
```

Voir le plan sans rien faire :

```powershell
    -DryRun
```

Le script, dans cet ordre :

1. **refuse** la lettre du disque système et tout disque qui n'est pas
   `USB` / `SD` / `MMC` (contrôles non contournables, sans commutateur
   d'outrepassement) ;
2. affiche les index réellement présents dans chaque `.wim` et refuse un index
   absent ;
3. monte `boot.wim` (puis `install.wim` si demandé) dans `%TEMP%\cm1406-inject`,
   ajoute le pilote avec `Add-WindowsDriver -ForceUnsigned`, vérifie qu'il
   apparaît bien dans le magasin de l'image, puis démonte **en enregistrant** ;
4. en cas d'erreur : démonte **sans enregistrer** (l'image reste intacte) ;
5. active `testsigning` dans le **BCD de la clé** (`bcdedit /store …`), puis
   relit le BCD et signale si `testsigning Yes` n'y apparaît pas.

Ce que le script ne fait jamais : aucune opération de formatage, de
partitionnement, ou d'écriture sur un disque interne. Il n'ouvre que les `.wim`
de la clé, le BCD de la clé et le magasin de pilotes des images montées.

## 7. Étape D — démarrer et regarder

1. Démarrer la CM1406 sur la clé (Secure Boot désactivé).
2. Vérifier que le mode test est actif : filigrane en bas à droite du bureau, ou
   dans WinPE `bcdedit /enum {current}` doit montrer `testsigning Yes`.
3. Vérifier que le paquet est présent dans l'image :

   ```bat
   pnputil /enum-drivers
   dir X:\Windows\INF\oem*.inf
   ```

4. Chercher le nœud ACPI réel du contrôleur — **c'est la valeur qui manque au
   `.inf`** :

   ```bat
   pnputil /enum-devices /connected /ids
   ```

   La ligne concernant le contrôleur eMMC donne le `_HID`/`_CID` réel. À
   comparer avec `ACPI\CMWN0001` déclaré dans `drivers/emmc/diagnostic/msdc.inf` : ce dernier n'a
   **jamais** été vérifié.
5. Pour charger le pilote à la main dans WinPE (utile pour un essai ponctuel) :

   ```bat
   drvload E:\chemin\vers\msdc.inf
   ```

6. Le journal : `DbgPrintEx` n'écrit **nulle part** sans débogueur. Tant que le
   canal de l'étape 0 de `roadmap.md` (IOCTL de diagnostic ou KDNET) n'existe
   pas, un chargement réussi ne se distingue pas d'un chargement muet.

## 8. Limites (honnêtes)

1. **Aucun disque exposé.** L'installateur Windows ne verra pas l'eMMC. Ce
   pilote ne permet pas d'installer Windows, ni de lire/écrire des données.
2. **Pas d'accès aux données.** Le pilote ne parle pas le protocole MMC : il ne
   lit aucun secteur. La lecture PIO est l'étape 3 de `roadmap.md`.
3. **`testsigning` n'est pas une configuration de production.** Le certificat
   de test doit être approuvé sur la machine, et Secure Boot doit être
   désactivé. Rien de tout cela ne convient à un usage normal.
4. **ARM64 uniquement.** Le paquet est construit pour ARM64 ; il ne s'installera
   pas sur x64.
5. **Dépendance au runtime KMDF de l'image.** Si l'image WinPE ne contient pas
   le runtime KMDF attendu (le build lie contre KMDF 1.15), le pilote ne se
   chargera pas. À vérifier dans l'image montée ; **non vérifié à ce jour**.
6. **Dépendance à l'ACPI du chargeur de démarrage.** Si le nœud du contrôleur
   n'est pas exposé avec le bon `_HID`, le paquet ne s'associera jamais au
   périphérique. Ce n'est pas un bug du pilote.
7. **Horloges et alimentations.** Si le chargeur laisse MSDC0 sans horloge ou
   sans alimentation, les lectures peuvent échouer ou bloquer. Rien dans ce
   dépôt ne les active (voir `hardware.md` §4 et §5).
8. **Aucun test réel.** Aucun de ces scripts n'a été exécuté contre une vraie
   clé de démarrage, et le pilote n'a jamais été chargé sur la CM1406.

## 9. Retour arrière

Rien n'est écrit sur le disque interne de la machine :

- pour annuler l'injection : reconstruire la clé, ou monter l'image et retirer
  le pilote (`Remove-WindowsDriver`), ou simplement réécrire `boot.wim` depuis
  l'ISO d'origine ;
- pour annuler `testsigning` sur la clé :
  `bcdedit /store E:\EFI\Microsoft\Boot\BCD /set {default} testsigning off` ;
- pour annuler la confiance accordée au certificat sur le PC de préparation :
  supprimer le certificat de `LocalMachine\Root` et
  `LocalMachine\TrustedPublisher` (sujet contenu dans `msdc-testsigning.cer`).

## 10. Ce que la CI vérifie, exactement

Workflow `.github/workflows/emmc-driver-wdk.yml` :

| Étape | Ce qu'elle prouve | Constat |
|---|---|---|
| `Build (KMDF, ARM64, Release)` | le code compile et se lie (0 erreur, 0 avertissement en `/W4`) | `msdc.sys` 14 336 octets, KMDF 1.15 |
| `Sign with a throw-away test certificate` | `tools/sign-driver.ps1` **s'exécute** de bout en bout | code de sortie 0, PowerShell 5.1 (64 bits), cible inf2cat `10_VB_ARM64` |
| `Check the signed package` | le binaire et le catalogue portent bien une signature | `msdc.sys` 16 240 octets (signature ajoutée), `msdc.cat` 2 417 octets, signataire `CN=CM1406 pilot test signing (do not trust)` |
| artefact `msdc-arm64-release-signed` | le paquet signé existe réellement (`.sys`, `.inf`, `.cat`, `.cer` public) | 9 461 octets compressés |
| `Syntax check every PowerShell script` | chaque `.ps1` est analysé par le parseur, sans erreur | `sign-driver.ps1` 1 585 jetons, `inject-driver.ps1` 1 628 jetons |
| `Encoding guard` | chaque script non-ASCII commence par un BOM UTF-8 | `sign-driver.ps1`, `inject-driver.ps1` : BOM présent |
| `No destructive storage command in the scripts` | aucun appel de formatage ou de partitionnement dans `tools/*.ps1` | 0 occurrence |
| `The injector refuses the system drive` | `tools/inject-driver.ps1` s'arrête avec une erreur et un message de refus | refus de `C:` confirmé, code 1 |
| `The injector rejects a malformed drive letter` | les paramètres sont validés avant toute action | `ZZ` refusé, code 1 |

Deux remarques de terrain, apprises en CI :

- **`Get-AuthenticodeSignature` renvoie `UnknownError`, et c'est normal.** Le
  certificat est auto-signé et le runner ne lui fait pas confiance. Sur la
  machine de test, après `sign-driver.ps1 -Trust`, l'état doit devenir `Valid`.
  Ce qui compte dans la CI, c'est la présence d'un certificat signataire — et un
  fichier non signé n'en a aucun.
- **Les scripts doivent rester en UTF-8 avec BOM.** Windows PowerShell 5.1 lit
  un `.ps1` sans BOM comme de l'ANSI : les accents et les tirets cadratins
  deviennent des octets invalides et le parseur s'arrête sur une ligne
  parfaitement correcte. C'est arrivé (run #3 de la CI), et le garde-fou
  d'encodage désormais en place l'interdit.

Ce que la CI **ne** vérifie pas : le montage DISM réel, l'écriture du BCD, le
démarrage de la machine, le chargement du pilote, la lecture des registres,
le chemin complet de `tools/inject-driver.ps1` au-delà de ses refus.
