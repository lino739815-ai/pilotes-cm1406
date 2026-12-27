# pilotes-cm1406

Pilotes Windows 11 ARM64 pour l'ASUS Chromebook CM1406 (Google *tarkin*,
MediaTek MT8189, eMMC 128 Go, démarrage Depthcharge).

Le dépôt principal — chaîne de démarrage, chargeur, restauration — vit ailleurs
(`lino739815-ai/WINDOWS-on-cm1406`). Ici : **uniquement** les pilotes.

##  Organisation : un dossier par pilote

Tout ce qui concerne un pilote est **dans son dossier** sous `drivers/` : la
fiche, les notes de matériel, les projets Visual Studio, le code. Rien n'est
éparpillé à la racine.

```
drivers/
  README.md                     index des 14 blocs + sources épinglées
  emmc/                         bloc 1 — le seul qui ait du code
    docs.md                     fiche du bloc (Windows fournit-il ? verdict ?)
    hardware.md                 adresses, IRQ, horloges, alimentations, broches
    bus-driver-choice.md        pourquoi sdport et pas Storport
    sdport-contract.md          ce que le WDK impose à un miniport sdport
    integration.md              amener le pilote sur une machine de test
    roadmap.md                  feuille de route du pilote
    diagnostic/                 msdc.c/.inf/.vcxproj/.sln — diagnostic lecture seule
    sdport-miniport/            msdcport.c/.inf/.vcxproj/.sln — squelette inerte
  usb/ clocks-power/ gpio/ pmic-mt6359/ i2c-spi/ ec-cros/
  display/ audio/ wifi-bt/ thermal-cpufreq/ iommu/ video-scp/ gpu-mali/
                                un docs.md par bloc, aucun code
AUDIT.md  STATUS.md  loader-questions.md  README.md   à la racine : l'état et les demandes
tools/                                              scripts de signature, d'injection, de vérification
```

##  Ce qu'il y a

| Fichier | Rôle |
|---|---|
| `drivers/emmc/diagnostic/msdc.c` | pilote KMDF du contrôleur eMMC MediaTek MSDC0 (étape 1 : diagnostic en lecture seule) |
| `drivers/emmc/diagnostic/msdc.inf` | paquet d'installation du pilote |
| `drivers/emmc/diagnostic/msdc.vcxproj`, `drivers/emmc/diagnostic/msdc.sln` | projet Visual Studio 2022 + WDK, ARM64 |
| `drivers/emmc/hardware.md` | adresses, interruption, horloges, alimentations, broches — **avec la source de chaque valeur** |
| `drivers/emmc/roadmap.md` | feuille de route : 400 kHz, identification, lecture PIO, miniport, écriture, DMA |
| `.github/workflows/emmc-driver-wdk.yml` | compilation avec le WDK, signature par certificat de test, artefacts, analyse des scripts |
| `tools/sign-driver.ps1` | certificat de test jetable, signature de `msdc.sys`, `inf2cat`, signature de `msdc.cat` |
| `tools/inject-driver.ps1` | injection dans `boot.wim` / `install.wim` d'une clé et `testsigning` dans le BCD de la clé |
| `drivers/emmc/integration.md` | comment amener le pilote à une machine de test : prérequis, étapes, limites |
| `AUDIT.md` | audit du 2026-12-27 : chaque valeur revérifiée dans sa source, fautes de code, contradictions, et ce qui en a été corrigé |
| `loader-questions.md` | le message à envoyer au chargeur de démarrage (amorçage USB, canal de traces, tables ACPI, horloges et alimentations de l'eMMC), et ce que chaque réponse débloque |
| `drivers/emmc/bus-driver-choice.md` | `sdport`, `Storport` ou autre ? comparaison du contrat `sdport` (16 fonctions, 11 opérations de bus) avec `mtk-sd.c`, incompatibilités, verdict et réserves |
| `drivers/emmc/sdport-contract.md` | le contrat `sdport` lu dans le WDK : PIO seul possible, une seule fenêtre de registres déjà mappée, champs de `SDPORT_CAPABILITIES` |
| `drivers/emmc/sdport-miniport/` | **squelette** de miniport `sdport` (`msdcport.c`, `.inf`, projet WDM ARM64) : compile en CI, n'accède à aucun registre, **ne pilote rien** |
| `tools/probe-sdport.ps1` | relit `sdport.h` sur une machine avec le WDK et n'en écrit qu'un résumé (l'en-tête n'est pas dans le dépôt) |
| `STATUS.md` | état réel des **14** blocs matériels : documenté / compilé en CI / testé sur le Chromebook |
| `drivers/` | un dossier par bloc, avec un `docs.md` : Windows fournit-il déjà quelque chose, valeurs et sources, registres, dépendances, verdict — et, pour l'eMMC, le code lui-même |
| `tools/check_docs.py` | vérifie la forme de cette documentation (14 lignes dans `STATUS.md`, cinq sections par `docs.md`, une source citée, aucun accès en écriture dans un squelette) |

## Les 14 blocs matériels (tâche 3)

Ordre demandé, un dossier par bloc dans `drivers/` : eMMC, USB/PHY/USB-C,
horloges et alimentations, GPIO, PMIC MT6359, I2C et SPI, EC ChromeOS, écran et
HDMI, audio, Wi-Fi et Bluetooth, température et fréquence CPU, IOMMU, vidéo et
SCP, GPU Mali-G57.

**Ce qui existe :** 14 `docs.md` avec, pour chaque bloc, la question « Windows
fournit-il déjà quelque chose ? », les valeurs et leur source, les registres
connus, les dépendances et un verdict explicite. **Un seul bloc a du code**
(l'eMMC, en lecture seule). Les 13 autres ont un verdict « pas de code
maintenant » avec la liste précise de ce qui manque — le plus souvent
l'interruption du contrôleur, sa carte de registres, ou une description ACPI.

**Ce qui n'existe pas :** aucun pilote testé sur la machine, et aucun pilote
capable de faire démarrer Windows sur un CM1406. Le préalable n'est pas un
pilote mais une description du matériel que Windows sache lire. `STATUS.md` le
dit ligne par ligne, sans arrondi.

## État, sans embellissement

**Ce qui est prouvé.** Le pilote compile et se lie pour ARM64 : workflow
`emmc driver (WDK, ARM64)`, conclusion `success`, `0 Error(s)` / `0 Warning(s)`
en `/W4`, sortie `msdc.sys` (+ `msdc.inf`, `msdc.cat`). Voir l'onglet *Actions*
et l'artefact `msdc-arm64-release`. Trois corrections ont été nécessaires pour
y arriver, toutes visibles dans l'historique : MSBuild 64 bits (le WDK 26100 ne
fournit plus `x86\InfVerif.dll`), décoration TargetOSVersion sur la section
modèles (InfVerif erreur 1199, à cause de `DIRID 13`), et `SignMode=Off` en CI
(aucun certificat).

Le paquet est aussi **signé par un certificat de test jetable** en CI et
publié dans l'artefact `msdc-arm64-release-signed` (`msdc.sys` signé,
`msdc.cat` généré par inf2cat puis signé, certificat public) ; les scripts
PowerShell sont analysés syntaxiquement, un garde-fou vérifie leur encodage,
aucun ne contient de commande de formatage ou de partitionnement, et le
garde-fou « refuse le disque système » de `tools/inject-driver.ps1` est exercé
en CI sur un vrai volume. Le détail est dans `drivers/emmc/integration.md` §10.

**Ce qui n'est pas prouvé.** Le pilote **n'a jamais été chargé ni exécuté sur la
machine**. Il n'a jamais lu un seul registre du contrôleur réel, jamais été
associé au périphérique (`ACPI\CMWN0001` n'est pas vérifié), et il ne prouve
rien sur le fonctionnement de l'eMMC. Les scripts d'injection n'ont jamais
tourné contre une vraie clé de démarrage : seul le refus du disque système est
exercé en CI.

**Attention :** ce pilote est un diagnostic. Il n'expose aucun stockage et
**ne permet pas à l'installateur Windows de voir l'eMMC**. Voir
`drivers/emmc/integration.md`.
- Il est **en lecture seule** : il mappe la fenêtre de registres du contrôleur,
  journalise ce qu'il lit, et n'écrit **aucun** registre, n'envoie **aucune**
  commande à la carte.
- L'identifiant matériel `ACPI\CMWN0001` du `.inf` **n'est pas vérifié** : il
  vient du premier jet. Tant qu'il n'est pas confronté aux tables ACPI de la
  machine, un « périphérique non trouvé » ne sera pas un bug du pilote.
- Huit valeurs sont explicitement marquées « à vérifier » dans `drivers/emmc/hardware.md`
  §8 (fréquence d'horloge source, GSI, domaine d'alimentation, port FIFO, etc.).
  Aucune n'a été complétée par une supposition.

## Compiler

Prérequis : Visual Studio 2022 (charge de travail C++), outils de build MSVC
**ARM64**, Windows Driver Kit 10.0.26100 (avec son extension Visual Studio).

En local :

```
msbuild drivers\emmc\diagnostic\msdc.sln /p:Configuration=Release /p:Platform=ARM64 /p:SignMode=Off
```

En CI : le workflow `emmc driver (WDK, ARM64)` fait la même chose sur un runner
`windows-2022`, vérifie que `msdc.sys` est produit, lance `infverif` à titre
informatif, et publie l'artefact `msdc-arm64-release`.

Un build vert ne signifie **pas** que le pilote fonctionne. Voir le contrat de
preuve en tête de `drivers/emmc/roadmap.md`.

## Règles du dépôt

1. Aucune adresse, aucun registre, aucune valeur inventée : chaque fait a une
   source nommée, sinon il est écrit « à vérifier ».
2. Ne jamais affirmer qu'un code compile, fonctionne ou démarre sans preuve
   (sortie de compilation, journal d'exécution sur la machine).
3. Les pilotes Linux (`drivers/mmc/host/mtk-sd.c`) et les device trees servent à
   **comprendre le matériel**. Aucun code GPL n'est recopié dans un pilote de ce
   dépôt sans décision explicite sur la licence.
4. Aucune écriture sur l'eMMC, aucune modification du firmware.

## Références

- `permuxlinux/permux` (Linux fonctionnel sur cette machine), en particulier
  `kernel/dts/mt8189-tarkin-full.dts` (nœud `&mmc0`) et `scripts/verify-image.sh`.
- `drivers/mmc/host/mtk-sd.c` du noyau Linux (GPL-2.0).
- Device tree MT8189 de `u-boot` (`arch/arm/dts/mt8189.dtsi`), recopié du noyau.

Les versions épinglées exactes sont dans `drivers/emmc/hardware.md` §1.
