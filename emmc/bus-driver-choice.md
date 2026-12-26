# Piloter le MSDC sous Windows : miniport `sdport`, `Storport`, ou « à vérifier » ?

Question posée : **un miniport `sdport` peut-il piloter le contrôleur MSDC du
MT8189 (qui n'est pas SDHCI) avec une eMMC soudée ?**

Réponse courte : **`sdport` est le bon cadre**, ce n'est pas `Storport` — mais
avec **deux réserves bloquantes à lever avant d'écrire la première ligne**, et
une troisième qui limite le débit. Détail ci-dessous, avec la source de chaque
affirmation.

Ce document ne contient **aucun code** : c'est une décision d'architecture.

## 1. Les sources, et ce qu'on peut vraiment en lire

| Étiquette | Source | Ce qu'elle prouve |
|---|---|---|
| **SAMPLE** | `microsoft/Windows-driver-samples`, `sd/miniport/sdhc/` (branche `main`) : `README.md` (793 o), `sdhc.h` (2 126 lignes), `sdhc.c` (3 465 lignes), `sdhc.inx` | Le seul miniport `sdport` public. Il montre **quelles fonctions** un miniport doit fournir, et comment `sdport.sys` les appelle. |
| **MS** | `MicrosoftDocs/windows-driver-docs`, `windows-driver-docs-pr/sd/*.md` | La pile SD côté documentation : `sdbus.sys`, `sffdisk.sys`, `sffp_sd.sys`, `ntddsd.h`, `SdBusSubmitRequest`. |
| **MTK** | `torvalds/linux`, `drivers/mmc/host/mtk-sd.c`, commit `a79543c10b2022bbe6bc557a4c2f945f3b959e9e` | Le pilote Linux du même contrôleur : ce que le matériel demande réellement. |
| **P1** | `permuxlinux/permux` `e4b7c847`, `kernel/dts/mt8189-tarkin*.dts` | La configuration d'une eMMC soudée sur cette machine (8 bits, HS400, `hs400-ds-delay`). |
| **DOSSIER** | `docs.md` de ce dépôt | Adresses et registres déjà relevés (tâche 1). |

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
| 3 | `Initialize` (`:222`) | reçoit `PhysicalBase`, `VirtualBase`, `Length`, `CrashdumpMode` | `msdc_init_hw` (`:1923`) | **partiel** : une seule fenêtre de registres (§ 4.2) |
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
| `SdSetClock` | diviseur SDHCI (bits 15:8) | `msdc_set_mclk` (`:1058`), `MSDC_CFG` + top | compatible, **calcul différent** (MTK : `div = ceil(src/(4·hz))`, 12 bits) |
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
`IOCON 0x04`, `SDC_CMD 0x34`, `SDC_ARG 0x38`, `SDC_STS 0x3c`, cf. `docs.md`).
Conséquence : seule la **structure** du pilote se réutilise ; **aucune** ligne
d'accès registre.

### 4.2 Deux fenêtres de registres, `sdport` n'en donne qu'une

`Initialize` reçoit (`sdhc.c:226`) `PhysicalBase`, `VirtualBase`, `Length` :
**une** plage. Or le MT8189 exige deux fenêtres pour l'eMMC :

- `0x11230000` + `0x10000` (le contrôleur), et
- `0x11e70000` + `0x1000` (le « top », pour les portes d'horloge du sous-système).

Preuve côté matériel : `mt8189_compat` a `.needs_top_base = true` (MTK `:691`)
et `msdc_set_mclk` (`:1058`) écrit dans cette seconde fenêtre. Preuve côté
machine : le `dts` P1 déclare `reg = <0 0x11230000 0 0x10000>, <0 0x11e70000 0
0x1000>`.

Trois issues possibles, aucune vérifiée : (a) présenter les deux plages dans le
même `_CRS` ACPI et les mapper soi-même dans `Initialize` en ignorant
`VirtualBase` ; (b) passer par une ressource enfant (un second périphérique ACPI
pour le « top ») ; (c) ne jamais toucher au top en laissant le firmware régler
les horloges — possible pour l'identification à 400 kHz, **impossible** pour
changer de fréquence. **À vérifier** dans `sdport.h`/`WDF` : un miniport
`sdport` a-t-il le droit de mapper une seconde plage ?

C'est la **réserve n° 1**, et elle est bloquante : sans elle, le pilote ne peut
pas changer la fréquence d'horloge, donc pas sortir de 400 kHz.

### 4.3 Le port FIFO (PIO) est inconnu

`SdTransferMethodPio` existe, mais nos sources ne donnent **pas** l'offset du
port de données FIFO du MSDC : `mtk-sd.c` est un pilote DMA uniquement (le bit
PIO du `MSDC_CFG` était effacé à chaque transfert, cf. `docs.md`). Un miniport
peut donc annoncer `PioTransferMaxThreshold = 0` / ne pas supporter PIO… **à
vérifier** : `sdport` sait-il fonctionner avec un miniport qui ne supporte que
`SgDma` ? C'est le cas le plus probable (la voie normale), mais ce n'est écrit
nulle part dans l'exemple.

`DOSSIER` marque déjà cette valeur « à vérifier » ; elle le reste.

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
GSI, et une entrée d'interruption. C'est la **réserve n° 2**, et elle est en
dehors du pilote.

## 5. Verdict

**`sdport`**, et non `Storport` :

- `sdport.sys` implémente déjà SD/SDIO/**eMMC** (SAMPLE `README.md`) ;
- son contrat est **neutre vis-à-vis du matériel** : il ne lit aucun registre,
  il demande tout au miniport, et il sait exprimer 8 bits de bus, R1/R1B/R2/R3,
  HS200/HS400 (`sdhc.c:1395`, `:1447`, `SdhcSendCommand`) ;
- l'exemple officiel prouve qu'un miniport tiers est le chemin prévu ;
- `Storport` obligerait à réécrire le protocole eMMC, sans bénéfice.

**Deux réserves bloquantes, à lever avant d'écrire du code** — elles ne se
lèvent pas en lisant davantage d'exemples, il faut le WDK sous la main :

1. **La seconde fenêtre de registres** (`0x11e70000`, « top ») alors que
   `Initialize` n'en fournit qu'une : sans elle, pas de changement de fréquence.
2. **L'absence de PIO** (port FIFO inconnu) : il faut confirmer que `sdport`
   accepte un miniport `SgDma` uniquement.

**Troisième réserve, non bloquante** : HS400/enhanced strobe n'est pas
exprimable proprement ; viser HS200.

Tant que (1) et (2) ne sont pas vérifiées sur le WDK réel, l'étiquette exacte
est **« `sdport`, à confirmer »** — pas « à vérifier » au sens « on ne sait pas
quel cadre », mais « le cadre est choisi, deux points du contrat restent à
confirmer ».

### Ce qui ferait basculer la réponse

| Si… | Alors |
|---|---|
| `sdport` refuse une seconde plage mémoire et le firmware ne règle pas les horloges | `sdport` reste possible mais coincé à 400 kHz → inutilisable → revoir vers un miniport `Storport` + protocole eMMC minimal (lecture seule d'abord) |
| `sdport` exige `Pio` ou `ScatterGatherDma` avec descripteurs au format SDHCI | impossible : MSDC a ses propres descripteurs (MTK `msdc_init_gpd_bd` `:2158`) → vérifier que `DmaDescriptorSize` est bien « à la convenance du miniport » |
| `sdport` n'accepte pas une carte non amovible sans détection | à vérifier : `GetCardDetectState` renvoie vrai en permanence, ce qui est le cas d'un eMMC |

## 6. Ce que ce document ne dit pas

- Il ne dit pas que le pilote fonctionnera : aucun miniport MSDC n'existe, et
  rien n'a été compilé.
- Il ne dit pas que `sdport` est utilisable par un tiers non signé par
  Microsoft : c'est un pilote de port (`sdport.sys`) livré par Windows ; le
  miniport tiers, lui, se signe comme n'importe quel pilote (voir
  `tools/sign-driver.ps1`), mais **à vérifier** : certains ports n'acceptent que
  des miniports signés WHQL.
- Il ne remplace pas la lecture de `sdport.h` : c'est le prochain document à
  écrire, une fois le WDK installé sur une machine Windows.
