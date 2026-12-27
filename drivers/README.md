# Les 14 blocs matériels du CM1406 : méthode, sources, verdicts

Ce dossier prépare les pilotes Windows 11 ARM64 de l'ASUS CM1406 (MediaTek MT8189)
qui ne sont pas fournis par Windows. Un sous-dossier par bloc, avec un `docs.md`.
L'ordre 1 → 14 est celui demandé ; il va du plus simple au plus complexe.

## Comment chaque `docs.md` est écrit

Cinq questions, toujours dans le même ordre :

1. **Windows fournit-il déjà quelque chose ?** C'est une évaluation, jamais une
   preuve : nous n'avons pas de CM1406 sous Windows pour l'installer. Chaque
   verdict dit comment le vérifier réellement.
2. **Le matériel, tel que nos sources le décrivent** : un tableau
   `élément | valeur | source`. Aucune valeur sans source.
3. **Registres, interruptions, horloges** : même règle. Une valeur introuvable
   s'écrit **à vérifier**, elle ne s'invente pas.
4. **Dépendances** : de quels autres blocs celui-ci dépend pour démarrer.
5. **Verdict** : squelette de code, ou pas de code, et ce qui manque alors.

## Sources

| Étiquette | Fichier | Version | Nature |
|---|---|---|---|
| **P1** | `permuxlinux/permux`, `kernel/dts/mt8189-tarkin*.dtsi/.dts` | `e4b7c847` | DTS Linux d'un CM1406 réel qui démarre. Référence de lecture seule, licence GPL-2.0/MIT : **rien n'en est copié**. |
| **P2** | mêmes dépôt, `docs/architecture.md`, `docs/device.md`, `docs/kernel-and-drivers.md` | `e4b7c847` | Ce que le matériel fait sous Linux, constaté par l'auteur. |
| **U1** | `u-boot/u-boot`, `arch/arm/dts/mt8189.dtsi` | `ece349ade297` | Adresses du SoC. **Tierce partie**, pas la documentation MediaTek, jamais confirmée sur un CM1406. |
| **LM** | `torvalds/linux` (master) | `a79543c10b2022bbe6bc557a4c2f945f3b959e9e` du 2026-12-24 | Pilotes Linux. Servent **uniquement** à comprendre le matériel : ordre d'initialisation, carte des registres. GPL-2.0 : aucun code n'est recopié. |
| **DOSSIER** | `drivers/emmc/hardware.md` de ce dépôt | — | Le travail déjà fait pour l'eMMC (tâche 1). |

P1 est la source la plus fiable : elle vient d'une machine qui démarre. U1 donne
des adresses que P1 ne contient pas, mais rien ne garantit qu'elles soient
exactes sur le CM1406 — le fichier n'est pas maintenu par MediaTek. Quand P1 et
U1 se contredisent, le `docs.md` du bloc le dit au lieu de choisir.

## Le cadre Windows, qui décide de la moitié des verdicts

Sous Linux, un `dts` décrit le matériel et le noyau a des cadres génériques :
horloges (CCF), alimentations (regulator), `pinctrl`, `GPIO`. **Windows n'a
rien de tout cela** :

- Les périphériques sont énumérés par **ACPI** (`_HID`, `_CRS`, `_DSD`,
  `_AEI`), pas par un arbre de description. Le CM1406 est un Chromebook
  (coreboot, pas de firmware UEFI/ACPI pour Windows) : aujourd'hui **aucun**
  de ces 14 blocs n'est décrit pour Windows. C'est le premier obstacle, avant
  même le code du pilote.
- Les horloges et les tensions sont réglées par le **firmware** et par des
  `PowerResource` ACPI, pas par un pilote de type CCF.
- Un contrôleur doit respecter une **classe** Windows pour que le reste du
  système l'utilise : `StorPort` pour le stockage, `SpbCx` pour I2C/SPI,
  `GpioClx` pour le GPIO, `WdfUsbTarget`/`xhci.sys` pour l'USB, `AudioPortCls`
  pour l'audio, `NetAdapterCx`/NDIS pour le Wi-Fi.

Conséquence : pour la plupart des blocs, la réponse honnête est « pas de code
maintenant », avec la liste précise de ce qui manque. Un squelette n'est écrit
que si les registres, l'interruption et la classe Windows sont tous connus.

## Les 14 blocs

Chaque pilote a **son dossier** sous `drivers/`, et tout ce qui le concerne est
dedans : la fiche `docs.md`, ses notes de matériel, ses sources, ses projets
Visual Studio. Rien n'est éparpillé à la racine du dépôt.

| # | Bloc | Dossier | Windows fournit déjà ? (évaluation) | Code |
|---|---|---|---|---|
| 1 | eMMC (MSDC) | [`emmc/`](emmc/docs.md) — et tout son code : [`diagnostic/`](emmc/diagnostic/) + [`sdport-miniport/`](emmc/sdport-miniport/) | Non : `sdhc.sys` attend un contrôleur SDHCI, le MSDC n'en est pas un | Diagnostic lecture seule + squelette de miniport `sdport`, tous deux compilés en CI |
| 2 | USB, PHY, USB-C | [`usb/`](usb/docs.md) | Partiellement : `xhci.sys` est le pilote standard d'un contrôleur xHCI | Pas de code |
| 3 | Horloges et alimentations | [`clocks-power/`](clocks-power/docs.md) | Non, et Windows n'a pas de cadre pour cela : c'est le rôle du firmware | Pas de code |
| 4 | GPIO et broches | [`gpio/`](gpio/docs.md) | Non : `GpioClx` est un cadre, pas un pilote de contrôleur | Pas de code |
| 5 | PMIC MT6359 | [`pmic-mt6359/`](pmic-mt6359/docs.md) | Non | Pas de code |
| 6 | I2C et SPI | [`i2c-spi/`](i2c-spi/docs.md) | Non : `SpbCx` est un cadre, pas un pilote | Pas de code |
| 7 | EC ChromeOS | [`ec-cros/`](ec-cros/docs.md) | Non | Pas de code |
| 8 | Écran, rétroéclairage, HDMI | [`display/`](display/docs.md) | Non | Pas de code |
| 9 | Audio | [`audio/`](audio/docs.md) | Non | Pas de code |
| 10 | Wi-Fi et Bluetooth | [`wifi-bt/`](wifi-bt/docs.md) | **Oui, probablement** : module M.2 standard, pilote MediaTek pour Windows | Pas de code |
| 11 | Température, fréquence CPU | [`thermal-cpufreq/`](thermal-cpufreq/docs.md) | Non (mais `PEP`/`PSCI` couvrent une partie) | Pas de code |
| 12 | IOMMU | [`iommu/`](iommu/docs.md) | Non | Pas de code |
| 13 | Vidéo et SCP | [`video-scp/`](video-scp/docs.md) | Non | Pas de code |
| 14 | GPU Mali-G57 | [`gpu-mali/`](gpu-mali/docs.md) | Non | Pas de code |

`STATUS.md`, à la racine, tient l'état réel de chacun : documenté / compilé en
CI / testé sur le Chromebook. **Aucun n'est testé sur le Chromebook**, et aucun
ne peut l'être avant que le CM1406 démarre Windows.

## Règles tenues ici

- Aucune adresse, aucun registre, aucune interruption inventés : **à vérifier**
  quand la source manque.
- Aucun code GPL recopié. Les pilotes Linux sont lus pour comprendre, le code
  écrit ici est original.
- Aucun squelette n'écrit dans le matériel : pas de `WRITE_REGISTER_*`.
- Une branche et une revue par pilote. Ce dossier-ci pose la documentation des
  14 blocs d'un coup ; chaque squelette viendra ensuite dans sa propre PR.
