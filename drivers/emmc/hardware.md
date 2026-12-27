# MT8189 MSDC0 (eMMC) — adresses, interruption, horloges, alimentations, broches

Ce document ne contient **que** des valeurs dont je peux nommer la source. Chaque
tableau a une colonne « source ». Quand une valeur manque dans les sources
disponibles, la ligne dit **à vérifier** : elle n'est pas devinée, elle est
listée dans la section 8 comme travail à faire.

Rien dans ce dépôt n'a encore tourné sur une CM1406. Un build réussi (workflow
GitHub Actions) ne prouve que la compilation : voir `roadmap.md`.

---

## 1. Sources épinglées

| Repère | Source | Version épinglée | Ce qu'on en tire |
|---|---|---|---|
| **P1** | `permuxlinux/permux`, `kernel/dts/mt8189-tarkin-full.dts` et `mt8189-tarkin.dtsi` | commit `e4b7c8477a56dff6677dfd09822348fead3ea6bc` | nœud `&mmc0` : alimentations, broches, paramètres MMC |
| **P2** | `permuxlinux/permux`, `scripts/verify-image.sh`, `scripts/show-tarkin-nodes.sh` | même commit | chemins DTB qui confirment l'adresse du contrôleur (`/soc/mmc@11230000`) |
| **U1** | `u-boot/u-boot`, `arch/arm/dts/mt8189.dtsi` | master `ece349ade297`, blob `ce4c32c4` | nœud `mmc0:` complet : `reg`, `interrupts`, `clocks` |
| **L1** | `torvalds/linux`, `drivers/mmc/host/mtk-sd.c` | master `a79543c10b20` (2026-12-24), blob `b7a45d56` | offsets de registres, masques de bits, comportement du pilote Linux (GPL-2.0) |
| **U2** | `u-boot/u-boot`, `drivers/mmc/mtk-sd.c` | master `ece349ade297` (2026-07-06), 51 470 octets | **le seul pilote public qui fasse du PIO** : port de données FIFO, bits `MSDC_CFG_PIO`, compteurs FIFO, taille de FIFO (GPL-2.0, lu pour comprendre, non recopié) |

Ce qui **n'est pas** disponible et qui rend certaines lignes « à vérifier » :

- le device tree ChromeOS d'origine pour tarkin (`mt8189-quigon.dts`, inclus par
  P1 mais absent du dépôt permux) — c'est la référence la plus autoritaire pour
  cette machine, elle n'est pas dans nos mains ;
- toute datasheet MT8189 / MT6359 / MT6363.

**Poids des sources.** U1 est un device tree recopié du noyau Linux dans U-Boot :
c'est une bonne source, pas une preuve matérielle. P1 est la configuration qui
fait réellement fonctionner l'eMMC sous Linux sur cette machine : c'est la
meilleure source dont on dispose. L1 décrit le matériel tel que le pilote Linux
l'utilise. Aucune des trois n'est un document constructeur.

---

## 2. Adresses mémoire (MMIO)

### 2.1 Fenêtres du contrôleur

| Élément | Valeur | Source | Confiance |
|---|---|---|---|
| Base des registres MSDC0 | `0x1123_0000` | U1 l.337 `mmc0: mmc@11230000` + l.338 `reg = <0 0x11230000 0 0x10000>` ; corroboré par P2 `verify-image.sh` l.38 (`/soc/mmc@11230000`) et `show-tarkin-nodes.sh` l.8 (`'mmc@11230000'`) | bonne (deux sources indépendantes) |
| Taille de la fenêtre 0 | `0x1_0000` (64 Kio) | U1 l.338 | bonne |
| Fenêtre 1 (« top » : pad / tuning) | `0x11e7_0000`, taille `0x1000` | U1 l.338-339, deuxième entrée `reg` du même nœud | moyenne (rôle déduit, voir ci-dessous) |
| Fenêtre 1 = registres de pad | rôle | L1 l.3059 `host->top_base = devm_platform_ioremap_resource(pdev, 1)` et l.691-700 (`mt8189_compat.needs_top_base = true`) | moyenne |
| Offsets dans la fenêtre 1 | `EMMC_TOP_CONTROL 0x00`, `EMMC_TOP_CMD 0x04`, `EMMC50_PAD_DS_TUNE 0x0c`, `LOOP_TEST_CONTROL 0x30` | L1 l.95-98 | bonne (c'est le pilote qui les nomme ainsi) |
| Contrôleur voisin (carte SD, à ne pas confondre) | `0x1124_0000` | U1 l.349-357 (`mmc1: mmc@11240000`, interruption SPI 388) | bonne |

Sous ACPI, l'ordre des fenêtres n'est pas garanti par un numéro de nœud : c'est
l'ordre des descripteurs `Memory` du `_CRS`. Le pilote ne suppose rien : il mappe
le premier descripteur comme fenêtre de registres, le second (s'il existe) comme
fenêtre « top », et journalise l'adresse de chacun. La ligne `memory[0]` /
`memory[1]` du log devra être comparée aux valeurs ci-dessus sur la machine.

### 2.2 Registres utilisés dans la fenêtre 0

Offsets et noms : L1 l.54-89. Aucun de ces offsets n'est repris d'ailleurs.

| Offset | Nom | Rôle (d'après L1) | Étape 1 (ce pilote) |
|---|---|---|---|
| `0x00` | `MSDC_CFG` | mode, porte d'horloge (CKPDN), stabilité (CKSTB), diviseur (CKDIV/CKMOD) | lecture seule |
| `0x04` | `MSDC_IOCON` | réglages d'E/S | lecture seule |
| `0x08` | `MSDC_PS` | état des broches (DAT, CMD, CD, WP) | lecture seule |
| `0x0c` | `MSDC_INT` | état des interruptions (écriture 1 = acquittement) | lecture seule |
| `0x10` | `MSDC_INTEN` | activation des interruptions | lecture seule |
| `0x14` | `MSDC_FIFOCS` | remplissage FIFO : `RXCNT` bits 7:0, `TXCNT` bits 23:16 (U2), bit de vidage (`CLR`, bit 31) | lecture seule |
| `0x18` | `MSDC_TXDATA` | **port de données du FIFO, émission** (U2, `struct mtk_sd_regs`) | non touché |
| `0x1c` | `MSDC_RXDATA` | **port de données du FIFO, réception** (U2, `struct mtk_sd_regs`) | non touché |
| `0x30` | `SDC_CFG` | largeur de bus, délais d'expiration | lecture seule |
| `0x34` | `SDC_CMD` | commande à émettre | non touché |
| `0x38` | `SDC_ARG` | argument de la commande | non touché |
| `0x3c` | `SDC_STS` | occupation (`SDCBUSY`, `CMDBUSY`) | lecture seule |
| `0x40`…`0x4c` | `SDC_RESP0`…`SDC_RESP3` | réponse (128 bits) | non touché |
| `0x50` | `SDC_BLK_NUM` | nombre de blocs | non touché |
| `0x8c` | `DMA_SA_H4BIT` | 4 bits hauts de l'adresse DMA | non touché |
| `0x90` | `MSDC_DMA_SA` | adresse des descripteurs DMA | non touché |
| `0x98` | `MSDC_DMA_CTRL` | contrôle DMA | non touché |
| `0x9c` | `MSDC_DMA_CFG` | configuration DMA | non touché |
| `0xb0`…`0xb8` | `MSDC_PATCH_BIT*` | correctifs propres au SoC | non touché |
| `0xf0` | `MSDC_PAD_TUNE0` | réglage de phase (utilisé par MT8189 : L1 l.695) | non touché |
| `0x188` | `PAD_DS_TUNE` | réglage du strobe (HS400) | non touché |
| `0x18c` | `PAD_CMD_TUNE` | réglage de la ligne CMD | non touché |
| `0x208`…`0x220` | `EMMC50_CFG0`…`3` | réglages eMMC 5.0/HS400 | non touché |
| `0x228` | `SDC_FIFO_CFG` | configuration FIFO | non touché |

### Le PIO, documenté par U2 (et non plus « à vérifier »)

L1 (Linux) travaille **toujours** en DMA : il ne contient donc aucun port de
données FIFO. Le pilote **U-Boot** (`drivers/mmc/mtk-sd.c`, source U2), lui, fait
du PIO — c'est même son mode principal sur cette machine, puisqu'un chargeur lit
l'eMMC avant que quoi que ce soit d'autre ne soit initialisé. Les faits relevés
dans U2, sans en recopier une ligne (GPL-2.0) :

| Fait | Valeur | Où, dans U2 |
|---|---|---|
| Port d'émission | `MSDC_TXDATA` = **`0x18`** | champ `msdc_txdata` de `struct mtk_sd_regs` : l'offset est la **position du champ** (8e mot), U2 ne définit aucune constante nommée pour ces deux ports — revérifié le 2026-12-27 |
| Port de réception | `MSDC_RXDATA` = **`0x1c`** | champ `msdc_rxdata` de la même structure |
| Sélection du mode PIO | `MSDC_CFG` bit **3** (`MSDC_CFG_PIO`) | `#define MSDC_CFG_PIO` |
| Occupation du FIFO | `MSDC_FIFOCS` : `RXCNT` = bits **7:0**, `TXCNT` = bits **23:16** | `MSDC_FIFOCS_RXCNT` / `_TXCNT` |
| Profondeur du FIFO | **128** octets | `MSDC_FIFO_SIZE` |
| Accès | par octet (`readb`/`writeb`) **ou** par mot de 32 bits (`readl`/`writel`) | `msdc_fifo_read`, `msdc_pio_write` |
| Découpage | transfers par tranches de `min(reste, 128)`, en attendant que le FIFO ait la place | `msdc_pio_read`, `msdc_pio_write` |
| Attente | boucle sur `FIFOCS` + `MSDC_INT` (pas d'interruption) | mêmes fonctions |
| Les deux modes existent | U2 a **PIO et DMA** (`use_dma_mode`) | `struct msdc_host` |

Conséquences pour un pilote Windows :

- un miniport `sdport` qui n'implémente que `SdTransferMethodPio` est
  **possible** : le port de données existe, il est à `0x18`/`0x1c`, et la
  profondeur de 128 octets donne un seuil naturel pour
  `SDPORT_CAPABILITIES.PioTransferMaxThreshold` (l'exemple `sdhc` annonce 64) ;
- le PIO est **lent** (boucle sur `FIFOCS`) : suffisant pour identifier la carte
  et lire les premiers blocs, pas pour installer Windows. Le DMA reste
  l'objectif ; le PIO est la béquille qui permet d'avancer sans lui ;
- ce que U2 **ne** donne pas : la sémantique exacte des 4 mots réservés
  `0x20`…`0x2c`, et le comportement du FIFO en 8 bits de bus (U2 ne teste que
  des largeurs d'accès, pas de bus). **À vérifier** le jour où on écrira le
  transfert 8 bits.

---

## 3. Interruption

| Élément | Valeur | Source | Confiance |
|---|---|---|---|
| Interruption MSDC0 dans le DT | `GIC_SPI 387`, `IRQ_TYPE_LEVEL_HIGH` | U1 l.344 `interrupts = <GIC_SPI 387 IRQ_TYPE_LEVEL_HIGH 0>` | bonne |
| Interruption de MSDC1 (pour distinguer) | `GIC_SPI 388` | U1 l.356 | bonne |
| Numéro global (GSI) côté ACPI/Windows | `387 + 32 = 419` | **déduit** de la convention GIC (SPI *n* → GSI *n*+32), pas écrit dans les sources | **à vérifier** : seul le `_CRS` du bootloader fait foi |
| Ce que fait le pilote | il n'écrit aucun numéro : il lit le descripteur `CmResourceTypeInterrupt` et affiche `vector`, `level`, `affinity` | `drivers/emmc/diagnostic/msdc.c`, `MsdcPrepare` | — |
| Registres concernés (plus tard) | `MSDC_INT` (0x0c) / `MSDC_INTEN` (0x10) ; bits `MSDC_INT_CMDRDY` (bit 8), `XFER_COMPL` (12), `DATTMO` (14), `DATCRCERR` (15), etc. | L1 l.57-58 et l.147-170 | bonne |

En étape 1, aucune interruption n'est branchée : le pilote démarre, journalise,
et ne s'abonne à rien. C'est volontaire — un IRQ partagé mal acquitté sur une
machine non instrumentée est un bon moyen de la figer.

---

## 4. Horloges

| Élément | Valeur | Source | Confiance |
|---|---|---|---|
| Horloge « source » (carte) | `CLK_TOP_MSDC50_0_SEL` (contrôleur `topckgen`) | U1 l.341 | bonne |
| Horloge de bus (« hclk ») | `CLK_PERAO_MSDC0_H` (`pericfg_ao`) | U1 l.342 | bonne |
| Horloge de la source, porte (« source_cg ») | `CLK_PERAO_MSDC0` (`pericfg_ao`) | U1 l.343 | bonne |
| Noms attendus par le pilote Linux | `"source"`, `"hclk"`, `"source_cg"` (cette dernière optionnelle — l.2996) | L1 l.2983-3014 | bonne |
| Adresses de base de `topckgen` / `pericfg_ao` | `topckgen` **`0x1000_0000`** + `0x1000` ; `pericfg_ao` **`0x1103_6000`** + `0x1000` (avec `#reset-cells`) | **U1** (`clock-controller@10000000`, `clock-controller@11036000`) — cette ligne disait « absentes de nos sources », c'était faux ; corrigé le 2026-12-27 (AUDIT.md A-01) | bonne |
| Bits de porte d'horloge MSDC0 dans `pericfg_ao` | — | absents | **à vérifier** |
| Fréquence de `CLK_TOP_MSDC50_0_SEL` | — | L1 la lit à l'exécution (`clk_get_rate`, l.3124) ; aucune valeur dans les sources | **à vérifier — c'est bloquant pour le calcul du diviseur** |

Conséquence directe : **on ne peut pas calculer aujourd'hui le diviseur qui
donne 400 kHz**, parce qu'on ignore la fréquence de la source. La formule est
connue (L1, `msdc_set_mclk`, l.1058-1150) :

- mode « diviseur » (CKMOD = 0) : `div = ceil(src / (4 × hz))`, horloge
  obtenue `= (src / 4) / div` ;
- MT8189 utilise 12 bits de diviseur (`clk_div_bits = 12`, L1 l.692 ; champs
  `MSDC_CFG_CKDIV` bits 15:8 et `CKDIV_EXTRA` bits 19:8, `CKMOD`/`CKMOD_EXTRA`
  bits 17:16 / 21:20, L1 l.113-118).

Bits `MSDC_CFG` utiles (L1 l.104-118) : `CKPDN` bit 1 (arrêt d'horloge),
`CKSTB` bit 7 (horloge stable, lecture), `CKSEL`/`CKMOD`/`CKDIV` pour le
diviseur. Preuve attendue sur la machine : un `CFG` dont le bit 7 vaut 1, ce qui
voudrait dire que l'horloge tourne déjà quand Windows démarre.

En étape 1, **aucune horloge n'est activée ni coupée** par le pilote.

---

## 5. Alimentations

| Élément | Valeur | Source | Confiance |
|---|---|---|---|
| Alimentation de la carte (vmmc) | `mt6359_vemc_1_ldo_reg` | P1 `mt8189-tarkin-full.dts` l.32 | bonne |
| Alimentation d'E/S (vqmmc) | `mt6359_vufs_ldo_reg` | P1 l.33 | bonne |
| VUFS maintenue toujours active | `regulator-always-on` | P1 `mt8189-tarkin.dtsi` l.26-28 | bonne |
| UFS retiré du DT (eMMC à la place) | `/delete-node/ &ufshci` | P1 `mt8189-tarkin.dtsi` l.24 | bonne |
| Tensions réelles (3,3 V / 1,8 V) | — | aucune datasheet MT6359 dans nos sources | **à vérifier** |
| Registres MT6359 (LDO enable / tension) | — | absents | **à vérifier** |
| Domaine d'alimentation du contrôleur (SPM) | — | ni U1 (nœud `mmc0` sans `power-domains`) ni P1 (`&mmc0` n'en ajoute pas) | **à vérifier** |
| Signification pour HS200/HS400 | `mmc-hs200-1_8v`, `mmc-hs400-1_8v`, `mmc-hs400-enhanced-strobe` sur `&mmc0` | P1 l.22-24 | bonne (objectifs de la machine) |

Le pilote Windows ne touche à aucune alimentation en étape 1. Si le bootloader
n'a pas laissé ces régulateurs actifs, **aucun** accès à l'eMMC ne peut
fonctionner : c'est le premier point à confirmer avec l'équipe du chargeur de
démarrage (section 8, point 5).

---

## 6. Broches (pinmux)

Contrôleur de broches (pinctrl) : base `0x1000_5000` d'après **U1**
(`pio: pinctrl@10005000`, `reg = <0 0x10005000 0 0x1000>`), et non plus seulement
d'après le chemin de DTB de P2. U1 lui donne **neuf fenêtres** : `0x10005000`,
`0x11b50000`, `0x11c50000`, `0x11c60000`, `0x11d20000`, `0x11d30000`,
`0x11d40000`, `0x11e20000`, `0x11e30000`, plus `gpio-ranges = <&pio 0 0 182>`
(182 broches) et une interruption de contrôleur `GIC_SPI 239`. Laquelle de ces
fenêtres porte les broches du MSDC0 : **à vérifier** (U1 ne nomme pas les
banques).

### 6.1 Jeu « par défaut » (400 kHz → high speed)

Source : P1 `mt8189-tarkin-full.dts` l.38-65.

| Signal | GPIO | Fonction | Force d'attaque | Polarisation | Source |
|---|---|---|---|---|---|
| `MSDC0_CLK` | 162 | `MSDC0_CLK` | 6 | pull-down `R1R0_10` | l.40-42 |
| `MSDC0_DAT0` | 166 | `MSDC0_DAT0` | 6 | — | l.46 |
| `MSDC0_DAT1` | 165 | `MSDC0_DAT1` | 6 | — | l.47 |
| `MSDC0_DAT2` | 164 | `MSDC0_DAT2` | 6 | — | l.48 |
| `MSDC0_DAT3` | 163 | `MSDC0_DAT3` | 6 | — | l.49 |
| `MSDC0_DAT4` | 159 | `MSDC0_DAT4` | 6 | — | l.50 |
| `MSDC0_DAT5` | 158 | `MSDC0_DAT5` | 6 | — | l.51 |
| `MSDC0_DAT6` | 157 | `MSDC0_DAT6` | 6 | — | l.52 |
| `MSDC0_DAT7` | 156 | `MSDC0_DAT7` | 6 | — | l.53 |
| `MSDC0_CMD` | 161 | `MSDC0_CMD` | 6 | pull-up `R1R0_01` (groupe l.57) | l.54 |
| `MSDC0_RSTB` | 160 | `MSDC0_RSTB` | 6 | pull-up `R1R0_00` | l.61-63 |

Note : le groupe `pins-cmd-dat` porte `input-enable` (l.55) — les lignes de
données et de commande sont des entrées/sorties.

### 6.2 Jeu « state_uhs » (HS200/HS400, 1,8 V)

Source : P1 `mt8189-tarkin-full.dts` l.67-99.

| Signal | GPIO | Fonction | Force d'attaque | Polarisation | Source |
|---|---|---|---|---|---|
| `MSDC0_CLK` | 162 | `MSDC0_CLK` | 8 | pull-down `R1R0_10` | l.69-71 |
| `MSDC0_DAT0`…`DAT7` | 166…156 (même ordre) | idem | 8 | pull-up `R1R0_01` (l.86) | l.75-83 |
| `MSDC0_CMD` | 161 | `MSDC0_CMD` | 8 | pull-up `R1R0_01` | l.83 |
| `MSDC0_DSL` (strobe, HS400) | 167 | `MSDC0_DSL` | 8 | pull-down `R1R0_10` | l.90-92 |
| `MSDC0_RSTB` | 160 | `MSDC0_RSTB` | (non précisé) | pull-up `R1R0_00` | l.96-97 |

Résumé des GPIO à retenir : **156-167**, avec CLK 162, CMD 161, DAT0-3
166-163, DAT4-7 159-156, RSTB 160, DSL 167.

**Qui applique ce mux sous Windows ?** Rien ne le fait automatiquement : Linux le
fait via `pinctrl-0` / `pinctrl-1` (P1 l.29-31) à chaque changement de mode. Il
faut donc vérifier si le bootloader laisse les broches muxées en MSDC0 au moment
où Windows démarre (**à vérifier**, point 6 de la section 8). Si ce n'est pas le
cas, les lectures de registres resteront « propres » mais rien ne passera sur le
bus, et il faudra un vrai pilote pinctrl ou une configuration au niveau du
chargeur.

---

## 7. Paramètres MMC déduits du nœud Linux (objectifs, pas des registres)

Source : P1 `mt8189-tarkin-full.dts` l.16-28.

| Propriété | Valeur | Source |
|---|---|---|
| `bus-width` | 8 | l.17 |
| `cap-mmc-highspeed`, `cap-mmc-hw-reset` | présents | l.18-19 |
| `hs400-ds-delay` | `0x1481b` | l.20 |
| `max-frequency` | 200 000 000 Hz | l.21 |
| `mmc-hs200-1_8v`, `mmc-hs400-1_8v`, `mmc-hs400-enhanced-strobe` | présents | l.22-24 |
| `no-sd`, `no-sdio` | présents (ce port n'accepte qu'une carte eMMC) | l.25-26 |
| `non-removable` | présent | l.27 |
| `supports-cqe` (command queue) | présent | l.28 |

`hs400-ds-delay = 0x1481b` est une valeur **propre à Linux** (elle est traduite
par le pilote en champs de `PAD_DS_TUNE` / `EMMC50_PAD_DS_TUNE`) ; le lien exact
entre cette valeur et les champs de registre est **à vérifier** avant HS400.

---

## 8. Ce qui reste à vérifier (par ordre de blocage)

1. **Identifiants ACPI réels** du nœud eMMC (`_HID`/`_CID`) — le `msdc.inf` de ce
   dépôt déclare `ACPI\CMWN0001`, valeur **non vérifiée** (reprise de l'énoncé).
   Sans elle le paquet ne s'installera pas, sans que ce soit un bug du pilote.
   À lire dans les tables ACPI de la machine (`acpidump`/`!acpi`).
2. **Numéro d'interruption réel** (GSI) — 419 est déduit de SPI 387 ; à confirmer.
3. **Fréquence de `CLK_TOP_MSDC50_0_SEL`** et **bits de porte** dans `pericfg_ao`.
   Les *adresses de base* ne manquent plus (`0x10000000` et `0x11036000`, U1,
   voir § 4) ; ce sont les **bits de porte** qui restent inconnus, et ils
   bloquent toujours le calcul du diviseur pour 400 kHz.
4. **Domaine d'alimentation** du contrôleur et qui l'active.
5. **État des régulateurs** `vemc_1` et `vufs` au démarrage de Windows.
6. **État du pinmux MSDC0** au moment où Windows prend la main.
7. ~~**Adresse du port de données FIFO** pour une lecture PIO~~ — **levé le
   2026-12-26** : `MSDC_TXDATA 0x18`, `MSDC_RXDATA 0x1c`, FIFO de 128 octets,
   d'après U2 (voir la section 3, « Le PIO, documenté par U2 »). Reste à
   vérifier : le comportement du FIFO en 8 bits de bus.
8. **Correspondance `hs400-ds-delay`** → champs de `PAD_DS_TUNE` /
   `EMMC50_PAD_DS_TUNE` (pour la suite HS400 uniquement).

Chaque point se lève soit par une lecture sur la machine, soit par un document
constructeur, soit par une information de l'équipe du chargeur de démarrage.
Aucun de ces points ne doit être « complété » par une invention.

---

## 9. Règles suivies dans ce dépôt

- **Aucune écriture sur l'eMMC** et **aucune écriture de registre** : l'étape 1
  lit et journalise.
- **Aucune adresse ni registre inventé** : chaque valeur a une source nommée, ou
  dit « à vérifier ».
- **Aucun code GPL recopié** : L1 sert à comprendre le matériel ; le pilote est
  écrit à partir des faits de registres (offsets, champs), pas de son code.
  Si un extrait de L1 devait entrer dans le pilote, la licence du pilote devrait
  changer — c'est une décision à prendre explicitement, pas par accident.
- **Aucune affirmation de fonctionnement** sans preuve : le workflow CI prouve
  au mieux une compilation.
