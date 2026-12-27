# Piloter le MSDC sous Windows : miniport `sdport`, `Storport`, ou « à vérifier » ?

Question posée : **un miniport `sdport` peut-il piloter le contrôleur MSDC du
MT8189 (qui n'est pas SDHCI) avec une eMMC soudée ?**

Réponse courte : **`sdport` est le bon cadre**, ce n'est pas `Storport`.

Les **deux réserves bloquantes** de la première version de ce document sont
**levées** (révision du 2026-12-26, grâce au pilote U-Boot `drivers/mmc/mtk-sd.c`
que le demandeur a signalé) :

- **réserve 2 (PIO)** : le port de données FIFO existe et est documenté —
  `MSDC_TXDATA 0x18`, `MSDC_RXDATA 0x1c`, FIFO de 128 octets, bit `MSDC_CFG`
  n° 3 pour choisir le PIO (voir § 4.3 et `hardware.md` § 3) ;
- **réserve 1 (seconde fenêtre de registres)** : elle n'est **pas nécessaire** —
  elle ne sert qu'au réglage de phase (`EMMC_TOP_CONTROL`/`EMMC_TOP_CMD`), et
  les deux pilotes publics retombent sur `PAD_TUNE`/`PAD_TUNE0`, **dans la
  fenêtre principale**, quand elle est absente (voir § 4.2).

Il reste **une réserve non bloquante** (HS400 enhanced strobe, § 4.6) et un
préalable hors pilote (la description ACPI, § 4.8).

Ce document ne contient **aucun code** : c'est une décision d'architecture.

## 1. Les sources, et ce qu'on peut vraiment en lire

| Étiquette | Source | Ce qu'elle prouve |
|---|---|---|
| **SAMPLE** | `microsoft/Windows-driver-samples`, `sd/miniport/sdhc/` (branche `main`) : `README.md` (793 o), `sdhc.h` (2 126 lignes), `sdhc.c` (3 465 lignes), `sdhc.inx` | Le seul miniport `sdport` public. Il montre **quelles fonctions** un miniport doit fournir, et comment `sdport.sys` les appelle. |
| **MS** | `MicrosoftDocs/windows-driver-docs`, `windows-driver-docs-pr/sd/*.md` | La pile SD côté documentation : `sdbus.sys`, `sffdisk.sys`, `sffp_sd.sys`, `ntddsd.h`, `SdBusSubmitRequest`. |
| **MTK** | `torvalds/linux`, `drivers/mmc/host/mtk-sd.c`, commit `a79543c10b2022bbe6bc557a4c2f945f3b959e9e` | Le pilote Linux du même contrôleur : ce que le matériel demande réellement. |
| **U2** | `u-boot/u-boot`, `drivers/mmc/mtk-sd.c`, commit `ece349ade2973e220f524ce59e59711cc919263f` (51 470 octets) | Le pilote du **chargeur**, qui lit réellement l'eMMC de cette machine en **PIO** : port FIFO, compteurs, mode DMA/PIO, et la façon dont il se passe de la seconde fenêtre de registres. Lu pour comprendre ; **aucune ligne recopiée** (GPL-2.0). |
| **P1** | `permuxlinux/permux` `e4b7c847`, `kernel/dts/mt8189-tarkin*.dts` | La configuration d'une eMMC soudée sur cette machine (8 bits, HS400, `hs400-ds-delay`). |
| **DOSSIER** | `hardware.md` de ce dépôt | Adresses et registres déjà relevés (tâche 1). |

**Limite honnête** : l'en-tête `sdport.h` du WDK n'est **pas** sur GitHub (il
n'est pas dans `tpn/winsdk-10` non plus, vérifié : 404). Je ne peux donc pas
lire les commentaires du contrat. Ce qui est vérifiable, c'est **l'usage** que
l'exemple en fait : les champs de `SDPORT_INITIALIZATION_DATA`, les types
d'opération, les types de requête, les capacités. Les noms de types cités ici
viennent de l'exemple ; leurs définitions exactes sont **à vérifier** dans
`sdport.h` du WDK 10.0.26100.

## 2. Ce que `sdport.sys` est, et pourquoi ce n'est pas `Storport`

Le `README.md` de l'exemple le dit en une phrase (SAMPLE) :

> This is a sample for a Secure Digital (SD) Host Controller miniport driver.
> The driver works in conjunction with **sdport.sys, which implements
> SD/SDIO/eMMC protocol and WDM interfaces**, to provide the host register
> interface.

C'est décisif : **le protocole eMMC est déjà implémenté dans `sdport.sys`**, pas
dans le miniport. Le miniport ne fait que « the host register interface » :
envoyer une commande, lire une réponse, pousser des données.

`Storport` est un autre niveau : un miniport Storport reçoit des **SRB/SCSI**
(CDB de lecture/écriture, `HwBuildIo`, `HwStartIo`, `HwInitialize`, gestion des
LUN). Il ne connaît ni CMD1/CMD8/CMD12, ni les réponses R2 de 136 bits, ni la
commutation 1,8 V, ni la largeur de bus, ni la détection de carte. Choisir
Storport reviendrait à **réécrire le protocole eMMC entier** puis à le brancher
sous `disk.sys` — c'est-à-dire à refaire `sdport.sys` sans le droit de le faire,
alors qu'il existe et qu'il est testé.

Autrement dit : `sdport` + miniport = « écrire le contrôleur » ; `Storport` =
« écrire le contrôleur **et** le protocole eMMC ». Le premier est un projet de
quelques semaines, le second de plusieurs mois, avec beaucoup plus d'occasions de
corrompre le stockage.

## 3. Le contrat `sdport` tel que l'exemple le remplit

Point d'entrée : `DriverEntry` (SAMPLE, `sdhc.c:41`) remplit un
`SDPORT_INITIALIZATION_DATA` puis appelle `SdPortInitialize(DriverObject,
RegistryPath, &InitializationData)` (`sdhc.c:103`). **16 pointeurs de fonction**
sont fournis, plus deux champs (`PrivateExtensionSize`, `CrashdumpSupported`).

`sdport` **ne lit aucun registre lui-même** : il demande tout au miniport.
C'est ce qui rend un contrôleur non SDHCI possible.

### 3.1 Les 16 fonctions du miniport

| # | Fonction (SAMPLE) | Ce que `sdport` attend | Équivalent dans MTK `mtk-sd.c` | Compatible ? |
|---|---|---|---|---|
| 1 | `GetSlotCount` (`:105`) | nombre de slots (1 ici) | `msdc_probe` (un `mmc_host` par contrôleur) | oui, trivial |
| 2 | `GetSlotCapabilities` (`:187`) | remplit `SDPORT_CAPABILITIES` | `mmc->caps`/`caps2`, `mmc->f_min/f_max` | oui, mais voir § 3.3 |
| 3 | `Initialize` (`:222`) | reçoit `PhysicalBase`, `VirtualBase`, `Length`, `CrashdumpMode` | `msdc_init_hw` (`:1923`) | compatible : la seconde fenêtre de registres est facultative (§ 4.2) |
| 4 | `IssueBusOperation` (`:459`) | 11 opérations de bus (tableau § 3.2) | `msdc_ops_set_ios` (`:2190`), `msdc_set_mclk` (`:1058`), `msdc_set_buswidth` (`:1689`), `msdc_ops_switch_volt` (`:1712`) | **partiel** : 2 opérations sans équivalent MSDC (§ 3.2) |
| 5 | `GetCardDetectState` (`:565`) | carte présente ? | `msdc_get_cd` (`:2766`) | oui : renvoyer toujours vrai (eMMC soudée) |
| 6 | `GetWriteProtectState` (`:596`) | protégée en écriture ? | pas d'équivalent (pas de broche WP sur eMMC) | oui : toujours faux |
| 7 | `Interrupt` (`:627`) | ISR au DIRQL : remplit `Events`, `Errors`, `CardChange`, `SdioInterrupt`, `Tuning` ; renvoie « traité ? » | `msdc_irq` (`:1860`), `msdc_cmdq_irq` (`:1831`) | oui, mais **traduction** du statut MSDC → bits d'événements à définir |
| 8 | `IssueRequest` (`:712`) | 3 types de requête (tableau § 3.3) | `msdc_ops_request` (`:1555`) | oui, découpage différent (§ 4.5) |
| 9 | `GetResponse` (`:771`) | recopie la réponse dans un tampon | `msdc_cmd_done` (`:1405`) lit `SDC_STS`/`SDC_RESP` | oui |
| 10 | `ToggleEvents` (`:892`) | activer/désactiver un masque d'événements | `INTEN` (`0x10`) : bits à mapper | oui |
| 11 | `ClearEvents` (`:936`) | acquitter un masque | `INT` (`0x0c`) en écriture 1 | oui |
| 12 | `RequestDpc` (`:817`) | DPC : compare `Request->RequiredEvents` aux événements reçus, puis `SdPortCompleteRequest` | `msdc_request_done` (`:1357`), `msdc_data_xfer_done` (`:1624`) | oui, modèle différent (§ 4.4) |
| 13 | `SaveContext` (`:952`) | sauver l'état du contrôleur (veille) | absent de mtk-sd (le noyau sauve moins) | oui, **à écrire** |
| 14 | `RestoreContext` (`:977`) | restaurer cet état | idem | oui, **à écrire** |
| 15 | `PowerControlCallback` (`:1002`) | `PoFxPowerControl` (codes spécifiques plateforme) | `msdc_gate_clock`/`msdc_ungate_clock` (`:960`, `:970`) | oui : renvoyer `STATUS_NOT_IMPLEMENTED` comme l'exemple |
| 16 | `Cleanup` (`:1055`) | libérer | `msdc_remove` | oui |

### 3.2 Les 11 opérations de bus (`IssueBusOperation`)

Relevées dans le `switch` (SAMPLE, `sdhc.c:459`), avec la valeur de retour de
l'exemple :

| Opération | Ce que l'exemple fait | Équivalent MSDC | Verdict |
|---|---|---|---|
| `SdResetHost` | écrit `SDHC_CLOCK_CONTROL` / reset | `msdc_reset_hw` (`:782`) | compatible |
| `SdSetClock` | diviseur SDHCI (bits 15:8) | `msdc_set_mclk` (`:1058`) : diviseur dans `MSDC_CFG`, source dans `topckgen` (bloc 3) | compatible, **calcul différent** (MTK : `div = ceil(src/(4·hz))`, 12 bits) |
| `SdSetVoltage` | `SDHC_POWER_CONTROL` : 3,3 V / 3,0 V / 1,8 V (`SDHC_PC_*`) | `msdc_ops_switch_volt` (`:1712`) | compatible (autre registre) |
| `SdSetBusWidth` | largeur **1, 4 ou 8** (`:1395`) | `msdc_set_buswidth` (`:1689`) | compatible — **8 bits est exprimable**, c'est ce qu'il faut pour l'eMMC |
| `SdSetBusSpeed` | `SdBusSpeedNormal`, `High`, `SDR12`, `SDR25`, `SDR50`, `DDR50`, `SDR104`, **`HS200`, `HS400`** (`:1447`) | `msdc_ops_set_ios` + `mmc->ios.timing` | compatible pour exprimer, **mais** voir § 4.6 |
| `SdSetSignalingVoltage` | séquence SDHCI : coupe l'horloge, vérifie l'état DAT3 | `msdc_ops_switch_volt` | compatible, **séquence à réécrire** |
| `SdSetDriveStrength` | **no-op** dans l'exemple (code commenté, `:527`) | réglage de pad MTK (pinctrl) | compatible : no-op assumé |
| `SdSetDriverType` | **no-op** dans l'exemple (`:532`) | pas d'équivalent MSDC | compatible : no-op assumé |
| `SdSetPresetValue` | valeurs précalculées SDHCI 3.0 | **aucun équivalent MSDC** | stub `STATUS_SUCCESS` **à vérifier** |
| `SdSetBlockGapInterrupt` | interruption de « trou » entre blocs (SDHCI) | **aucun équivalent MSDC** | stub **à vérifier** |
| `SdExecuteTuning` | procédure de tuning SDHCI | `msdc_execute_tuning` (`:2617`), `msdc_tune_response` (`:2365`) | compatible, **algorithmes différents** (§ 4.6) |

Fait utile : l'exemple lui-même laisse deux opérations en **no-op silencieux**
(`SdSetDriveStrength`, `SdSetDriverType`). Un miniport MSDC a donc un précédent
pour les opérations sans équivalent matériel — mais il faut confirmer que
`sdport` accepte `STATUS_SUCCESS` sans effet pour `SdSetPresetValue` et
`SdSetBlockGapInterrupt`.

### 3.3 Les 3 types de requête (`IssueRequest`) et les capacités

Requêtes (SAMPLE, `sdhc.c:762`) : `SdRequestTypeCommandNoTransfer`,
`SdRequestTypeCommandWithTransfer`, `SdRequestTypeStartTransfer`. Les deux
dernières séparent **commande** et **transfert de données**, comme le fait le
matériel MTK (`SDC_CMD` puis démarrage DMA/PIO) : c'est un bon signe.

Une requête porte (relevé sur l'exemple) : `Command.Index`, `Command.Argument`,
`Command.ResponseType` (R1, R1B, R2, R3, R4, R5, R5B, R6, none), `Command.BlockSize`,
`Command.BlockCount`, `Command.TransferType`, `Command.TransferMethod`
(`Pio` ou `SgDma`), `Command.ScatterGatherList`, `Command.DmaPhysicalAddress`,
puis `RequiredEvents`, `Status`. Les **types de réponse utiles à l'eMMC**
(R1, R1B, R2, R3) sont tous là — R1/R1B pour CMD8/CMD12/CMD6, R2 pour
CID/CSD, R3 pour CMD1. C'est suffisant pour identifier et lire une eMMC.

Capacités (`SDPORT_CAPABILITIES`, renseignées dans `Initialize` `:296`) :
`SpecVersion`, `MaximumOutstandingRequests`, `MaximumBlockSize`,
`MaximumBlockCount` (0xFFFF dans l'exemple), `PioTransferMaxThreshold` (64),
`DmaDescriptorSize`, `AlignmentRequirement`, `TuningTimerCountInSeconds`, et un
bitfield `Supported` où l'on voit, dans l'exemple : `BusWidth`, `HS`,
`HighSpeed`, `SDR`, `DDR`, `Voltage`, `SignalingVoltage`, `SoftwareTuning`,
`TuningForSDR`, `AutoCmd`, `ScatterGatherDma`, `DriverTypeA` à `D`.

C'est **le miniport qui déclare** ce qu'il sait faire : un miniport MSDC peut
donc annoncer honnêtement `ScatterGatherDma = 0`, `AutoCmd = 0`,
`SoftwareTuning = 0` dans un premier temps.

## 4. Ce qui est incompatible — les vraies difficultés

### 4.1 Tout le code de registre de l'exemple est inutilisable

L'exemple est **100 % SDHCI** : `SDHC_HOST_CONTROL`, `SDHC_CAPABILITIES`,
`SDHC_ARGUMENT`, `SDHC_BLOCK_SIZE`, `SDHC_TRANSFER_MODE`, `SDHC_CLOCK_CONTROL`,
`SDHC_SYSADDR`, ADMA2… Le MSDC n'en partage aucun offset (`MSDC_CFG 0x00`,
`IOCON 0x04`, `SDC_CMD 0x34`, `SDC_ARG 0x38`, `SDC_STS 0x3c`, cf. `hardware.md`).
Conséquence : seule la **structure** du pilote se réutilise ; **aucune** ligne
d'accès registre.

### 4.2 Deux fenêtres de registres — levée : la seconde est facultative

`Initialize` reçoit (`sdhc.c:226`) `PhysicalBase`, `VirtualBase`, `Length` :
**une** plage. Or le nœud eMMC du MT8189 en déclare deux :

- `0x11230000` + `0x10000` (le contrôleur), et
- `0x11e70000` + `0x1000` (le « top »).

Ma première lecture en faisait une réserve bloquante au motif que le « top »
portait les portes d'horloge. **C'est faux**, et les deux pilotes publics le
montrent :

- ce que contient la seconde fenêtre, ce sont **deux registres de réglage de
  phase** : `EMMC_TOP_CONTROL` (`0x00`) et `EMMC_TOP_CMD` (`0x04`) (MTK
  `:95`-`:96`, U2 `struct msdc_top_regs`). Rien d'autre ;
- U2 lit cette fenêtre comme **facultative** : `dev_read_addr_index(dev, 1)`,
  et **toutes** les utilisations sont gardées par `if (host->top_base)` ;
- MTK fait de même : `if (!host->top_base)` (`:1028`), `if (host->top_base)`
  (`:1159`, `:1172`, `:1970`, `:2057`, `:2073`) ;
- et surtout, quand la seconde fenêtre manque, les deux pilotes écrivent les
  mêmes réglages **dans la fenêtre principale** : `host->base + tune_reg`, où
  `tune_reg` = `MSDC_PAD_TUNE0` = **`0xf0`** pour le MT8189 (`.pad_tune_reg =
  MSDC_PAD_TUNE0`, MTK `:696`), ou `MSDC_PAD_TUNE` = `0xec` pour d'autres SoC
  (MTK `:80`-`:81`). U2 a exactement la même bifurcation dans
  `msdc_set_cmd_delay` / `msdc_set_data_delay`.

Autrement dit : **un miniport qui ne voit que `0x11230000` peut tout faire**,
y compris changer de fréquence, en réglant `PAD_TUNE0` à `0xf0`. La fréquence
elle-même se règle dans le `MSDC_CFG` de la fenêtre principale (bits diviseur
`CKDIV`/`CKMOD`), et l'horloge source (`CLK_TOP_MSDC50_0_SEL`, dans `topckgen`)
est du ressort du firmware — c'est le bloc 3, pas ce pilote.

Ce qui reste **à vérifier**, et ce n'est plus bloquant :

1. **La priorité entre les deux.** Si le chargeur a déjà écrit
   `EMMC_TOP_CONTROL`/`EMMC_TOP_CMD`, est-ce `PAD_TUNE0` ou la fenêtre « top »
   que le matériel applique ? MTK préfère le « top » quand il existe ; U2 aussi.
   Sur une machine où le « top » est déjà programmé par coreboot, écrire
   `PAD_TUNE0` pourrait n'avoir aucun effet. À vérifier sur le silicium, pas
   dans le code.
2. ~~Le droit de mapper une seconde plage depuis un miniport.~~ **Clos le
   2026-12-26** : `sdport.h` a été lu dans la CI (WDK 10.0.26100.0, voir
   [`sdport-contract.md`](sdport-contract.md)). `Initialize` reçoit une fenêtre
   **déjà mappée** (`VirtualBase`, `Length`) et une adresse physique ; ni
   `SDPORT_CAPABILITIES` ni `SDPORT_PORT_CONFIG_INFO` ne portent de seconde
   plage ni de mécanisme de mapping. Le commentaire de `GetSlotCapabilities`
   dans l'exemple du WDK est donc trompeur : l'en-tête publié ne contient rien
   de tel.

### 4.3 Le PIO — levée : U-Boot le fait, et le port est documenté

Ma première lecture disait « port FIFO inconnu, donc PIO impossible ». **C'est
faux** : le pilote U-Boot (U2) fait du PIO sur ce même contrôleur, et il est
même le seul à le faire publiquement. Les faits, sans recopier une ligne de code
GPL (détail complet dans `hardware.md` § 3) :

| Fait | Valeur | Source |
|---|---|---|
| Port d'émission | **`MSDC_TXDATA` = `0x18`** | U2, `struct mtk_sd_regs` |
| Port de réception | **`MSDC_RXDATA` = `0x1c`** | U2, même structure |
| Choix du mode PIO | `MSDC_CFG` bit **3** (`MSDC_CFG_PIO`) | U2 `#define` |
| Occupation FIFO | `MSDC_FIFOCS` : `RXCNT` bits 7:0, `TXCNT` bits 23:16 | U2 `#define` |
| Profondeur | **128 octets** | U2 `MSDC_FIFO_SIZE` |
| Accès | octet (`readb`) ou mot 32 bits (`readl`) | U2 `msdc_fifo_read`, `msdc_pio_write` |
| Tranches | `min(reste, 128)`, en attendant la place libre | U2 `msdc_pio_read`/`msdc_pio_write` |
| PIO **et** DMA | les deux chemins existent (`use_dma_mode`) | U2 |

Traduction pour `sdport` :

- `SdTransferMethodPio` est **implémentable** → la réserve tombe ;
- `SDPORT_CAPABILITIES.PioTransferMaxThreshold` peut valoir **128** (la
  profondeur du FIFO ; l'exemple annonce 64) ;
- `SdTransferMethodSgDma` reste l'objectif de débit : le PIO tourne en boucle
  sur `FIFOCS`, sans interruption, et ne convient qu'à l'identification et aux
  premiers blocs. Un miniport peut donc démarrer **PIO seul**, puis ajouter le
  DMA MTK (descripteurs GPD/BD, MTK `msdc_init_gpd_bd` `:2158`) — les deux
  méthodes ne sont pas exclusives ;
- ce que U2 ne dit pas : le comportement du FIFO **en 8 bits de bus**. À
  vérifier le jour du transfert 8 bits.

### 4.4 Le modèle d'achèvement diffère

MTK : `msdc_irq` traite tout, appelle `msdc_cmd_done` / `msdc_data_xfer_done`,
puis `msdc_request_done` termine le `mmc_request`. `sdport` : l'ISR du miniport
(`Interrupt`) **ne termine rien** ; il rapporte des `Events`/`Errors`, puis
`RequestDpc` compare `Request->RequiredEvents &= ~Events` et appelle
`SdPortCompleteRequest`. Il faut donc **définir la table** « bit d'événement
`sdport` ↔ bit `INT` MSDC » (transfert complet, commande complète, erreur CRC,
timeout, busy…), et décider ce que `RequiredEvents` vaut pour chaque commande —
l'exemple le fait dans `SdhcSendCommand` (SAMPLE). Ce n'est pas difficile, mais
c'est du travail de conception, pas de la traduction.

À noter aussi : l'exemple contient un `TODO` explicite sur une course entre
« transfert complet » et « erreur » (`sdhc.c:869`). Ce défaut est dans
l'exemple, pas dans `sdport` : le miniport MSDC devra faire mieux.

### 4.5 L'« auto CMD » existe, mais il n'est pas celui de SDHCI

`sdport` peut demander `Supported.AutoCmd`. Le MSDC **a** une fonction d'auto
commande, mais à sa façon : un champ `auto_cmd << 28` dans le registre de
commande, une réponse séparée (`SDC_ACMD_RESP`) et ses propres bits
d'interruption `MSDC_INT_ACMDRDY`, `MSDC_INT_ACMDCRCERR`, `MSDC_INT_ACMDTMO`
(MTK `:1297` `msdc_auto_cmd_done`, commentaire `:1229`). Rien de commun avec le
bit `Auto CMD12 Enable` de SDHCI.

Conséquence : ce n'est **pas** une incompatibilité de fond, mais ce n'est pas
gratuit non plus. Pour une première version, un miniport MSDC annonce
`AutoCmd = 0` et laisse `sdport` envoyer CMD12 lui-même ; l'auto commande MTK
devient une optimisation ultérieure. **À vérifier** : `sdport` tolère-t-il
`AutoCmd = 0` pour des transferts multi-blocs ? (Probable : c'est le cas de tout
contrôleur sans auto-CMD.)

### 4.6 HS400 : exprimable, mais pas tel quel

- L'interface **sait** demander `SdBusSpeedHS400` (`:1447`).
- Le MT8189, lui, n'utilise pas la boucle de tuning HS400 : `mt8189_compat` a
  `.hs400_tune = false` (MTK `:691`). Le retard est **fixe**, donné par le
  `dts` : `hs400-ds-delay = <0x1481b>` (P1).
- HS400 avec **enhanced strobe** est ce que la machine utilise réellement :
  le `dts` demande `mmc-hs400-1_8v` **et** `mmc-hs400-enhanced-strobe` (P1,
  lignes 23-24), et MTK l'implémente dans `msdc_hs400_enhanced_strobe`
  (`:2784`). Or `sdport` n'a **aucune opération** pour cela
  (`SdSetDriverType` est un no-op SDHCI).
- L'exemple, lui, ne supporte ni HS400 ni SD 4.0 (SAMPLE `README.md`).

Conclusion pratique : viser **HS200** (avec `SdExecuteTuning`) ou **DDR52**
dans un premier temps, et traiter HS400 comme un objectif ultérieur, avec
`hs400-ds-delay` programmé à la main dans le miniport. Ce n'est pas bloquant
pour installer Windows : un eMMC en HS200 reste très rapide.

### 4.7 CQE, crashdump, réveil

- CQE (command queue, `supports-cqe` dans P1, `msdc_cmdq_irq` `:1831`,
  `msdc_cqe_*` `:2809`) : `sdport` n'a **aucune notion** de file de commandes.
  Le miniport doit simplement ne pas l'activer. Pas bloquant ; on perd le gain
  de performance.
- Crashdump : l'exemple met `CrashdumpSupported = TRUE` (`sdhc.c:99`). Un premier
  miniport MSDC doit mettre **FALSE** : on ne sait pas encore faire.
- Réveil : le MSDC n'a pas de réveil par carte ; rien à faire.

### 4.8 L'énumération ACPI reste le vrai préalable

L'exemple accepte un contrôleur énuméré en **ACPI** (`SdBusTypeAcpi`,
`sdhc.c:141`) ou en PCI (`SdBusTypePci`, `:152`). Le CM1406 n'a aujourd'hui
**aucune** description ACPI. Aucun miniport, même parfait, ne sera chargé sans
un `_HID` qui corresponde à son `.inf`, un `_CRS` avec la plage mémoire et la
GSI, et une entrée d'interruption. C'est le **préalable hors pilote** : aucun
miniport, même parfait, ne sera chargé sans lui.

## 5. Verdict

**`sdport`**, et non `Storport` :

- `sdport.sys` implémente déjà SD/SDIO/**eMMC** (SAMPLE `README.md`) ;
- son contrat est **neutre vis-à-vis du matériel** : il ne lit aucun registre,
  il demande tout au miniport, et il sait exprimer 8 bits de bus, R1/R1B/R2/R3,
  HS200/HS400 (`sdhc.c:1395`, `:1447`, `SdhcSendCommand`) ;
- l'exemple officiel prouve qu'un miniport tiers est le chemin prévu ;
- `Storport` obligerait à réécrire le protocole eMMC, sans bénéfice.

**Les deux réserves bloquantes de la version précédente sont levées :**

1. **Seconde fenêtre de registres** (`0x11e70000`) : elle ne porte que deux
   registres de réglage de phase (`EMMC_TOP_CONTROL`, `EMMC_TOP_CMD`) et elle
   est facultative chez les deux pilotes publics ; sans elle, on règle la même
   chose dans `PAD_TUNE0` (`0xf0`) de la fenêtre principale (§ 4.2).
   Reste **à vérifier** — non bloquant — la priorité entre les deux réglages.
2. **PIO** : le port de données existe (`MSDC_TXDATA 0x18`, `MSDC_RXDATA 0x1c`,
   FIFO 128 octets, `MSDC_CFG` bit 3), et U-Boot s'en sert pour lire l'eMMC de
   cette machine (§ 4.3, `hardware.md` § 3).

**Réserve restante, non bloquante** : HS400 + enhanced strobe n'est pas
exprimable proprement par `sdport` ; viser **HS200** (§ 4.6).

L'étiquette exacte est donc **« `sdport`, faisable »** — et non plus « à
confirmer sur deux points ». Ce qui reste à vérifier n'empêche pas d'écrire le
miniport ; c'est le comportement fin (priorité du réglage de phase, FIFO en
8 bits, HS400) qui demandera le matériel.

### Ce qui ferait encore basculer la réponse

| Si… | Alors |
|---|---|
| Le matériel ignore `PAD_TUNE0` dès que le « top » est programmé par le chargeur, **et** un miniport ne peut pas mapper la seconde plage | coincé au réglage de phase imposé par coreboot : utilisable à basse vitesse seulement → envisager de faire régler ces deux registres par le chargeur pour le mode visé |
| `sdport` n'accepte que `SgDma` **et** impose un format de descripteur SDHCI/ADMA2 | MSDC a ses propres descripteurs GPD/BD (MTK `:2158`) → vérifier `DmaDescriptorSize` dans `sdport.h` ; à défaut, `Storport` redevient une option, mais coûteuse |
| `sdport` refuse une carte non amovible sans détection | `GetCardDetectState` renvoie vrai en permanence : c'est le cas normal d'un eMMC, risque faible |
| `sdport` n'accepte que des miniports signés WHQL | impossible à contourner côté projet ; c'est le seul point qui pourrait arrêter le travail, **à vérifier** avant d'écrire du code |

## 6. Ce que ce document ne dit pas

- Il ne dit pas que le pilote fonctionnera : aucun miniport MSDC n'existe, et
  rien n'a été compilé. Le PIO est documenté, pas testé sous Windows.
- Il ne dit pas que `sdport` est utilisable par un tiers non signé par
  Microsoft : c'est un pilote de port (`sdport.sys`) livré par Windows ; le
  miniport tiers, lui, se signe comme n'importe quel pilote (voir
  `tools/sign-driver.ps1`), mais **à vérifier** : certains ports n'acceptent que
  des miniports signés WHQL.
- Il ne remplace pas la lecture de `sdport.h` : c'est le prochain document à
  écrire, une fois le WDK installé sur une machine Windows. Il ne reste, après
  les levées ci-dessus, que des questions fines à y trancher.
