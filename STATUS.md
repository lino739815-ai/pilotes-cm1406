# État des pilotes Windows 11 ARM64 du CM1406

Dernière mise à jour : 2026-12-26. Ce tableau est le seul endroit qui dit la
vérité sur l'avancement ; les `docs.md` expliquent le pourquoi.

## Ce que veulent dire les colonnes

| Colonne | Signification exacte |
|---|---|
| **Documenté** | `drivers/<bloc>/docs.md` existe, chaque valeur a une source, les valeurs introuvables sont marquées **à vérifier**. |
| **Code** | Ce qui existe dans ce dépôt : rien, un squelette, ou le diagnostic eMMC. |
| **Compilé en CI** | Un `.sys` a réellement été produit par un run vert, avec son `.cat`. Preuve : artefacts d'un run GitHub Actions. |
| **Testé sur le Chromebook** | Le pilote a été **chargé sur un CM1406 réel** et a fait quelque chose de visible. **Aucun pilote n'est dans ce cas.** |

« Compilé » ne veut pas dire « fonctionne » : aucun de ces pilotes n'a jamais
tourné, et le CM1406 ne démarre pas Windows aujourd'hui.

## Les 14 blocs

| # | Bloc | Documenté | Code | Compilé en CI | Testé sur le Chromebook | Ce qui bloque en premier |
|---|---|---|---|---|---|---|
| 1 | eMMC (MSDC) | oui — `emmc/docs.md` + `drivers/emmc/docs.md` | diagnostic lecture seule, `emmc/msdc.c` | **oui** (run 51983456919) | non | pas de description ACPI ; pilote volontairement limité à la lecture |
| 2 | USB, PHY, USB-C | oui — `drivers/usb/docs.md` | aucun | — | non | contrôleur Type-C non documenté (ni adresse ni IRQ) |
| 3 | Horloges et alimentations | oui — `drivers/clocks-power/docs.md` | aucun (et aucun n'est utile) | — | non | rôle du firmware, pas d'un pilote Windows |
| 4 | GPIO et broches | oui — `drivers/gpio/docs.md` | aucun | — | non | offsets de registre par fonction inconnus |
| 5 | PMIC MT6359 | oui — `drivers/pmic-mt6359/docs.md` | aucun | — | non | pas de cadre « regulator » sous Windows |
| 6 | I2C et SPI | oui — `drivers/i2c-spi/docs.md` | aucun | — | non | IRQ des contrôleurs inconnues |
| 7 | EC ChromeOS | oui — `drivers/ec-cros/docs.md` | aucun | — | non | interface hôte SoC ↔ EC inconnue |
| 8 | Écran, rétroéclairage, HDMI | oui — `drivers/display/docs.md` | aucun | — | non | registres `mmsys`/`dsi0` + paramètres du panneau |
| 9 | Audio | oui — `drivers/audio/docs.md` | aucun | — | non | adresse de base de l'AFE et son IRQ |
| 10 | Wi-Fi et Bluetooth | oui — `drivers/wifi-bt/docs.md` | aucun (pilote du fabricant attendu) | — | non | pont PCIe non décrit ; pilote ARM64 MediaTek à confirmer |
| 11 | Température, fréquence CPU | oui — `drivers/thermal-cpufreq/docs.md` | aucun | — | non | bases LVTS + valeurs de calibration (efuse) |
| 12 | IOMMU | oui — `drivers/iommu/docs.md` | aucun | — | non | hors de portée d'un pilote KMDF |
| 13 | Vidéo et SCP | oui — `drivers/video-scp/docs.md` | aucun | — | non | dépend de l'IOMMU, firmware SCP indisponible |
| 14 | GPU Mali-G57 | oui — `drivers/gpu-mali/docs.md` | aucun | — | non | pas de documentation publique de programmation |

## Bilan chiffré, sans arrondi flatteur

- **14 / 14** blocs documentés.
- **1 / 14** avec du code compilé en CI (l'eMMC, en lecture seule).
- **0 / 14** testés sur le Chromebook.
- **0** pilote capable de faire démarrer Windows sur cette machine.

## L'ordre qui aurait du sens (différent de l'ordre demandé)

L'ordre 1 → 14 est un ordre de préparation documentaire. Pour un vrai portage,
la dépendance impose autre chose, et le tableau « Ce qui bloque » le montre :

1. **firmware** : sans description ACPI du matériel, aucun pilote Windows ne
   sera instancié, quel qu'il soit. C'est le préalable non négociable.
2. **bloc 10 (Wi-Fi)** : sans réseau, rien ne s'installe.
3. **bloc 2 (USB)** : clavier/souris externes et clés USB pour installer.
4. **bloc 7 (EC)** : batterie, charge, extinction propre.
5. **bloc 1 (eMMC)** : installation sur le stockage interne.
6. le reste (affichage, audio, etc.) après.

## Ce que ce dépôt ne prétend pas

- Aucune valeur de registre n'est devinée : les trous sont écrits **à vérifier**.
- Aucun code GPL n'est recopié : les pilotes Linux (P1, LM) servent à comprendre.
- Aucun script de ce dépôt n'écrit sur un disque interne (voir `tools/`).
- Aucune clé privée, aucun fichier Windows : voir `.gitignore` et la CI.
