# pilotes-cm1406

Pilotes Windows 11 ARM64 pour l'ASUS Chromebook CM1406 (Google *tarkin*,
MediaTek MT8189, eMMC 128 Go, démarrage Depthcharge).

Le dépôt principal — chaîne de démarrage, chargeur, restauration — vit ailleurs
(`lino739815-ai/WINDOWS-on-cm1406`). Ici : **uniquement** les pilotes.

## Ce qu'il y a

| Fichier | Rôle |
|---|---|
| `emmc/msdc.c` | pilote KMDF du contrôleur eMMC MediaTek MSDC0 (étape 1 : diagnostic en lecture seule) |
| `emmc/msdc.inf` | paquet d'installation du pilote |
| `emmc/msdc.vcxproj`, `emmc/msdc.sln` | projet Visual Studio 2022 + WDK, ARM64 |
| `emmc/docs.md` | adresses, interruption, horloges, alimentations, broches — **avec la source de chaque valeur** |
| `emmc/roadmap.md` | feuille de route : 400 kHz, identification, lecture PIO, miniport, écriture, DMA |
| `.github/workflows/emmc-driver-wdk.yml` | compilation du pilote avec le WDK sur `windows-2022` |

## État, sans embellissement

- Le pilote **n'a jamais été chargé ni exécuté sur la machine**. Il n'a même pas
  encore été compilé au moment où ces lignes sont écrites : le résultat de la CI
  est la seule preuve de compilation, et il est visible dans l'onglet *Actions*.
- Il est **en lecture seule** : il mappe la fenêtre de registres du contrôleur,
  journalise ce qu'il lit, et n'écrit **aucun** registre, n'envoie **aucune**
  commande à la carte.
- L'identifiant matériel `ACPI\CMWN0001` du `.inf` **n'est pas vérifié** : il
  vient du premier jet. Tant qu'il n'est pas confronté aux tables ACPI de la
  machine, un « périphérique non trouvé » ne sera pas un bug du pilote.
- Huit valeurs sont explicitement marquées « à vérifier » dans `emmc/docs.md`
  §8 (fréquence d'horloge source, GSI, domaine d'alimentation, port FIFO, etc.).
  Aucune n'a été complétée par une supposition.

## Compiler

Prérequis : Visual Studio 2022 (charge de travail C++), outils de build MSVC
**ARM64**, Windows Driver Kit 10.0.26100 (avec son extension Visual Studio).

En local :

```
msbuild emmc\msdc.sln /p:Configuration=Release /p:Platform=ARM64 /p:SignMode=Off
```

En CI : le workflow `emmc driver (WDK, ARM64)` fait la même chose sur un runner
`windows-2022`, vérifie que `msdc.sys` est produit, lance `infverif` à titre
informatif, et publie l'artefact `msdc-arm64-release`.

Un build vert ne signifie **pas** que le pilote fonctionne. Voir le contrat de
preuve en tête de `emmc/roadmap.md`.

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

Les versions épinglées exactes sont dans `emmc/docs.md` §1.
