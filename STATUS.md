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
| 1 | eMMC (MSDC) | oui — `emmc/docs.md`, `drivers/emmc/docs.md`, **cadre `sdport`** (`emmc/bus-driver-choice.md`) et **contrat lu dans le WDK** (`emmc/sdport-contract.md`) | diagnostic KMDF lecture seule (`emmc/msdc.c`) **et** squelette de miniport `sdport` (`sdport-miniport/`) : compile, **ne lit ni n'écrit aucun registre**, ne fait donc rien | **oui** (diagnostic) et **oui** (squelette : workflow `sdport miniport skeleton`, run 51989267843 vert — `msdcport.sys`, 5 632 octets) | non | la description ACPI ; puis le PIO réel, le DMA, et les détails fins (priorité du réglage de phase, FIFO en 8 bits, HS400) |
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
- **1 / 14** avec du code compilé en CI : l'eMMC, en deux morceaux — un
  diagnostic KMDF en lecture seule, et un **squelette** de miniport `sdport`
  qui ne fait rien (aucun accès registre, ni lecture ni écriture).
- **0 / 14** testés sur le Chromebook.
- **0** pilote capable de faire démarrer Windows sur cette machine.

## L'ordre qui aurait du sens (différent de l'ordre demandé)

L'ordre 1 → 14 est un ordre de **préparation documentaire**. Pour un vrai
portage, il faut distinguer deux questions différentes — c'est là que la
première version de ce tableau se trompait en mettant le Wi-Fi avant l'USB.

### Question A — que faut-il **obtenir** d'abord, pour avoir un Windows utilisable ?

1. **firmware** : sans description ACPI du matériel, aucun pilote Windows ne
   sera instancié, quel qu'il soit. Préalable non négociable.
2. **bloc 2 (USB / xHCI)** : c'est le seul chemin pour **installer** Windows
   (démarrage du support d'installation en USB). Il est aussi le moins coûteux :
   `xhci.sys` est inbox, seul le « glue » MediaTek (IPPC, PHY, réveil) manque.
3. **bloc 1 (eMMC)** : **avant le Wi-Fi et avant l'EC**, parce que sans lui
   l'installation est **impossible** : Windows n'a nulle part où s'installer.
   Une clé USB ne remplace pas le stockage interne (pas de Windows To Go sur
   cette plateforme, et rien ne survivrait au retrait de la clé). C'est aussi le
   seul bloc dont le cadre soit tranché (`sdport`) et le seul déjà outillé
   (compilation, signature, CI), donc celui dont le code peut réellement
   exister : le mettre après le réseau serait attendre un prétexte.
4. **bloc 10 (Wi-Fi)** : sans réseau, rien d'autre ne s'installe — mais **après**
   l'USB et l'eMMC, car :
   - pour installer le pilote Wi-Fi, il faut déjà démarrer l'installateur (USB) ;
   - il faut aussi une cible d'installation (eMMC) ;
   - le module Wi-Fi ne dépend **pas** du travail USB : il est sur **PCIe**
     (`mt7925e`), et son Bluetooth USB n'est pas nécessaire pour installer.
     L'ancienne formulation « le Wi-Fi avant l'USB » confondait « pas de réseau,
     rien ne s'installe » avec une dépendance matérielle, qui n'existe pas.
5. **bloc 7 (EC)** : batterie, charge, extinction propre — utile au quotidien,
   mais on peut installer Windows sans savoir lire la batterie.
6. le reste (affichage, audio, etc.) après.

### Question B — dans quel ordre **écrire** du code ?

1. **bloc 1 (eMMC)** : c'est le seul bloc dont le cadre soit tranché
   (`sdport`, voir `emmc/bus-driver-choice.md`) et le seul déjà outillé
   (compilation, signature, CI). Les deux réserves de la première analyse sont
   levées — le PIO est documenté (`MSDC_TXDATA 0x18`, `MSDC_RXDATA 0x1c`) et la
   seconde fenêtre de registres est facultative (`PAD_TUNE0 0xf0` fait le même
   travail) et le contrat `sdport` est lu dans le WDK. Un squelette de miniport
   existe donc déjà : il compile, il ne touche à rien. Premier jalon de code
   réel : **PIO en lecture** (capacités + `IssueRequest`), puis le DMA.

   Une réserve est apparue en compilant : `ApiValidator` refuse
   `sdport.sys!SdPortInitialize`, DDI absente de `UniversalDDIs\arm64`. Un
   miniport `sdport` n'est **pas un pilote Universel** ; la question de la
   signature (voie non-Universelle) reste ouverte, voir
   `emmc/sdport-contract.md` § 5.
2. **bloc 7 (EC)**, puis **bloc 8 (écran)** et **bloc 9 (audio)** : ce sont les
   blocs dont on connaît le plus de choses utiles (`mt8189-reg.h` pour l'audio,
   le protocole ChromeOS EC pour la batterie).
3. **blocs 12 à 14 (IOMMU, vidéo, GPU)** : hors de portée à court terme, et sans
   eux Windows fonctionne (plus lentement).

Le Wi-Fi (bloc 10) n'apparaît pas dans la question B : il n'y a **rien à
écrire** si le pilote du fabricant fonctionne.

## Ce que ce dépôt ne prétend pas

- Aucune valeur de registre n'est devinée : les trous sont écrits **à vérifier**.
- Aucun code GPL n'est recopié : les pilotes Linux (P1, LM) servent à comprendre.
- Aucun script de ce dépôt n'écrit sur un disque interne (voir `tools/`).
- Aucune clé privée, aucun fichier Windows : voir `.gitignore` et la CI.
