# Audit du dépôt pilotes (2026-12-27)

Périmètre : tout ce que contient ce dépôt — code (`drivers/emmc/diagnostic/msdc.c`,
`drivers/emmc/sdport-miniport/msdcport.c`), INF, scripts (`tools/*.ps1`), CI
(`.github/workflows/*.yml`), documentation (`emmc/*.md`, `drivers/*/docs.md`,
`STATUS.md`, `README.md`) et la seule PR ouverte (#7, message au chargeur).

Méthode : les sources épinglées ont été **retéléchargées** à leurs commits
exacts (U1 `u-boot@ece349ade297` `arch/arm/dts/mt8189.dtsi` ; P1
`permux@e4b7c847` ; LM `linux@a79543c10b20`) et chaque valeur de la
documentation a été comparée à ce que ces fichiers contiennent réellement, ligne
par ligne. Aucune valeur n'a été « confirmée » sur la foi d'un souvenir.

Ce que l'audit ne peut pas faire, et qui reste vrai après lui : **rien n'a été
exécuté sur un CM1406.** Aucun de ces constats ne provient d'une machine.

Échelle de gravité utilisée :

| Gravité | Sens |
|---|---|
| **bloquant** | empêche le pilote de fonctionner, ou peut bloquer la machine |
| **élevée** | affirmation fausse dans la documentation, ou faute de code qui se déclenchera |
| **moyenne** | faute réelle mais conditionnelle, ou contradiction qui induit en erreur |
| **faible** | gêne, imprécision, dette |

---

## 1. Les constats, et ce qu'il en a été fait

### 1.1 Documentation : valeurs attribuées à une source qui ne les contient pas

C'est le constat le plus grave de l'audit, parce qu'il touche la règle centrale
du dépôt (« aucune valeur sans source nommée »). Le fichier U1 épinglé ne
contient que 40 nœuds : `cpu0..7`, `gic`, `memory`, `mmc0`, `mmc1`,
`nor_flash`, `pinctrl`, `pwrap`, les contrôleurs d'horloge (`topckgen`,
`pericfg_ao`, `vlpcfg_ao`, `vlpckgen`, `ufscfg*`), les cinq `xhci` et leurs PHY,
`uart0`, `watchdog`, `ufshci`. **Rien d'autre.**

| ID | Problème | Gravité | Preuve | Correction |
|---|---|---|---|---|
| **A-01** | `drivers/emmc/hardware.md` § 4 affirmait que les adresses de base de `topckgen`/`pericfg_ao` étaient « absentes de P1/U1 tels que fournis ». **Faux** : U1 les donne (`clock-controller@10000000`, `clock-controller@11036000`), et `drivers/clocks-power/docs.md` les citait déjà correctement — deux documents du même dépôt se contredisaient. | élevée | U1 l.353-356 et 359-364 ; `drivers/clocks-power/docs.md` l.21-24 | **corrigé** : bases `0x10000000` et `0x11036000` (+ `0x1000`) documentées avec U1 ; le point 3 de « ce qui reste à vérifier » ne réclame plus que les **bits de porte** et la **fréquence**, qui manquent réellement |
| **A-02** | `drivers/clocks-power/docs.md` : `infracfg_ao = 0x10001000` attribué à U1. Cette adresse **n'existe pas** dans U1 (0 occurrence). | moyenne | `grep -c 10001000 u1.dtsi` → 0 | **corrigé** : source remplacée par « à vérifier — absente du fichier U1 épinglé » |
| **A-03** | `scpsys@1c001000` et `MT8189_POWER_DOMAIN_SSUSB` attribués à U1 dans **trois** documents (thermal, video-scp, gpu-mali). Aucun des deux n'est dans U1. | moyenne | 0 occurrence de `1c001000` et de `POWER_DOMAIN` dans U1 | **corrigé** dans les trois : « à vérifier — absent du fichier U1 épinglé » |
| **A-04** | `drivers/display/docs.md` § 2 attribuait **12 adresses** à U1 (`mmsys`, `mutex0`, `ovl0/1`, `rdma0/1`, `dsi0`, `dvo0`, `mipi_tx_config0`, `disp_pwm0/1`, `edp_tx`, `edp_phy`, `smi_larb0/1`, `smi_disp_common`). U1 **n'a aucun** nœud multimédia ; il ne porte que `clock-controller@14000000` et `mminfra@1e800000`. | élevée | nœuds de U1 listés ci-dessus ; `grep -c 14016000`, `11b40000`, `1e801000`, `1401c000` → 0 | **corrigé** : les 12 lignes passent à « à vérifier », avec une note expliquant que les valeurs ne sont pas démenties mais **sans source dans ce dépôt**, et la liste de ce qu'il faut retrouver |
| **A-05** | `drivers/iommu/docs.md` : `mm_iommu 0x1e802000`, `smi_disp_common 0x1e801000`, `smi_larb0/1 0x1401c000/0x1401d000` attribués à U1. Aucun n'y est. | élevée | 0 occurrence dans U1 | **corrigé** : « à vérifier — absent du fichier U1 épinglé » |
| **A-06** | `drivers/i2c-spi/docs.md` : « interruptions des contrôleurs I2C/SPI : aucune de nos sources ne les donne ». **Faux** pour le SPI-NOR, dont U1 donne l'interruption. | faible | U1 (`nor_flash: spi@11018000`) : `interrupts = <GIC_SPI 390 IRQ_TYPE_LEVEL_HIGH 0>` | **corrigé** : `GIC_SPI 390` documenté ; la ligne « à vérifier » est restreinte aux **bus généraux** I2C/SPI, qui ne sont effectivement pas dans U1 |
| **A-18** | `STATUS.md` § 4 (canal de traces) affirmait qu'« aucune preuve n'existe d'un UART accessible » — alors que U1 décrit `uart0`. | moyenne | U1 : `uart0: serial@11001000`, `0x1000`, `interrupts = <GIC_SPI 397 …>`, `status = "disabled"` | **corrigé** : `uart0` ajouté comme **candidat** (base, IRQ), avec « à vérifier » sur le point qui compte : existe-t-il un connecteur/broche accessible sur cette machine ? |
| **A-19** | `drivers/emmc/hardware.md` § 3 donnait `MSDC_TXDATA 0x18` / `MSDC_RXDATA 0x1c` comme s'il s'agissait de constantes de U2. U2 ne définit **aucune** constante pour ces deux ports : les offsets viennent de la **position des champs** (8e et 9e mots) dans `struct mtk_sd_regs`. | faible | U2 : `struct mtk_sd_regs { … u32 msdc_txdata; u32 msdc_rxdata; …}` | **corrigé** : le tableau dit maintenant d'où vient l'offset, et que la valeur reste la bonne (0x18/0x1c, vérifiée contre l'ordre des champs) |

### 1.2 Contradictions internes

| ID | Problème | Gravité | Preuve | Correction |
|---|---|---|---|---|
| **A-07** | **Deux identifiants ACPI** pour le même contrôleur : `ACPI\CMWN0001` dans `drivers/emmc/diagnostic/msdc.inf`, `ACPI\MTKMSDC0` dans `drivers/emmc/sdport-miniport/msdcport.inf`. Les deux sont inventés ; un dépôt ne peut pas en déclarer deux sans que l'un soit faux. | élevée | les deux INF ; `STATUS.md` et `README.md` ne mentionnaient que `CMWN0001` | **corrigé** : `msdcport.inf` déclare désormais `ACPI\CMWN0001`, avec un commentaire qui renvoie à cet audit. Le vrai `_HID` reste **à vérifier** (question 3 au chargeur) |
| **A-13** | `STATUS.md` contient **deux ordres différents** sans dire comment ils se combinent : « Question A — ce qu'il faut obtenir » met l'USB avant l'eMMC (pour installer), « Question B — dans quel ordre écrire » met l'eMMC avant tout. Les deux sont justes, mais un lecteur pressé y voit une contradiction, d'autant que le tableau des 14 blocs suit l'ordre demandé (eMMC en 1). | moyenne | `STATUS.md` § « L'ordre qui aurait du sens », § Question A, § Question B, § Besoins côté chargeur (§ 1 USB, § 2 ACPI eMMC) | **corrigé** : une règle de lecture explicite a été ajoutée en tête de la section (voir `STATUS.md`), qui dit quel ordre s'applique à quelle question et ce qui se passe si l'USB ne fonctionne pas |

### 1.3 Code

| ID | Problème | Gravité | Preuve | Correction |
|---|---|---|---|---|
| **A-08** | `drivers/emmc/diagnostic/msdc.c` : `MemoryResourcesSeen` n'était **jamais remis à zéro**. `EvtDevicePrepareHardware` peut être appelé plusieurs fois sur le même objet (rééquilibrage de ressources, redémarrage après une sortie de D0). Au deuxième appel, les index valent 2 et 3, aucune fenêtre n'est mappée, et le pilote échoue avec `STATUS_DEVICE_CONFIGURATION_ERROR` : le périphérique aurait marché une fois puis refusé de revenir. | élevée | `MsdcPrepare` : `context->MemoryResourcesSeen++` sans réinitialisation ; `MsdcRelease` ne la remettait pas non plus à zéro | **corrigé** : remise à zéro en entrée de `MsdcPrepare` et en sortie de `MsdcRelease`, avec le commentaire qui explique le cas |
| **A-09** | `drivers/emmc/sdport-miniport/msdcport.c` : `GetResponse` remettait **16 octets** à zéro quel que soit le type de réponse. Le tampon fait 16 octets pour une réponse R2 et **4** pour toutes les autres : sur une commande R1/R3/R4/R5/R6, le squelette aurait écrit 12 octets **au-delà** du tampon alloué par le port. Dépassement de pool dans le chemin d'E/S. | élevée | `RtlZeroMemory(ResponseBuffer, 4 * sizeof(ULONG))` sans consulter `Command->ResponseType` | **corrigé** : un seul mot (4 octets), ce qui est sûr pour tous les types, avec le commentaire qui dit ce qu'un vrai miniport fera (copier la taille exacte de `ResponseType`) |
| **A-11** | La promesse « lecture seule » du diagnostic eMMC ne reposait que sur des **commentaires**. Le mapping est fait avec `PAGE_READWRITE` (obligatoire pour de la mémoire d'E/S non mise en cache) : rien n'empêchait un `WRITE_REGISTER_ULONG` d'apparaître demain sans que personne ne le voie. | moyenne | `drivers/emmc/diagnostic/msdc.c` : aucun garde-fou ; la garde du squelette `sdport` ne scanne que `drivers/emmc/sdport-miniport/` | **corrigé** : `tools/check-readonly.ps1` (nouveau) + une étape dans `emmc-driver-wdk.yml`. Le script retire les commentaires, refuse `WRITE_REGISTER_*`/`WRITE_PORT_*`, et **se teste lui-même** (il doit attraper une vraie écriture et ignorer une mention en commentaire, sinon il échoue) |
| **A-12** | `drivers/emmc/diagnostic/msdc.c` décide que « ressource mémoire 0 = fenêtre du contrôleur, 1 = fenêtre *top* » **d'après l'ordre** des descripteurs ACPI. Si le firmware les liste dans l'autre sens, le pilote lit les registres au mauvais endroit (le *top* ne fait que `0x1000` octets, les offsets `0x30`/`0x3c` y tombent dans le vide). Rien ne permettait de le remarquer. | moyenne | `memoryIndex == 0` / `== 1` dans `MsdcPrepare` | **atténué, pas corrigé** : un avertissement est maintenant journalisé si la fenêtre « principale » est plus petite que `0x10000` (taille réelle d'après U1), ce qui est le symptôme d'un ordre inversé. La vraie correction demanderait de connaître le `_CRS` réel |
| **A-14** | Lire les registres d'un contrôleur dont l'horloge a été coupée peut **bloquer le bus** et figer la machine. Aucune correction logicielle n'existe sans la maîtrise des horloges (que nous n'avons pas). | bloquant | commentaire de `MsdcDumpRegisters` ; `STATUS.md` § Besoins 3 | **non corrigeable ici** : le risque est écrit dans le code, dans `STATUS.md` et dans `loader-questions.md` (question 4 : le chargeur laisse-t-il MSDC0 sous horloge ?). C'est la première chose que la machine devra confirmer |

### 1.4 Scripts et CI

| ID | Problème | Gravité | Preuve | Correction |
|---|---|---|---|---|
| **A-10** | `.github/workflows/wdk-probe.yml` postait son résumé sur l'**issue #5 codée en dur**, désormais fermée. Le workflow a fait son travail (le contrat est résumé dans `drivers/emmc/sdport-contract.md`), il ne devait pas rester branché sur un canal temporaire. | faible | étape « Post the summary on the throw-away issue #5 » ; `issue #5` → CLOSED | **corrigé** : l'issue est un **paramètre** (`issue-number`), vide par défaut ; le résumé va dans le journal et dans l'artefact, le commentaire n'a lieu que si on le demande |
| **A-15** | `drivers/emmc/diagnostic/msdc.inf` : la section de modèles est décorée (`Models,NTARM64.10.0...16299`) mais les sections d'installation (`[Msdc.NT]`, `[Msdc.NT.Services]`, `[Msdc.NT.Wdf]`) ne le sont pas. INF accepte normalement la chaîne de repli, et InfVerif ne dit rien — mais **personne ne l'a installé**, donc ce n'est pas vérifié. | moyenne | l'INF ; aucun test d'installation possible ici | **documenté seulement** : c'est le premier point à observer lors du premier essai sur la machine (`pnputil /add-driver … /install`), pas quelque chose qu'on peut trancher ici |
| **A-16** | `tools/sign-driver.ps1` : un `.pfx` fourni est importé dans `Cert:\CurrentUser\My` et **y reste** (clé privée persistée) ; et la vérification finale passe par `Get-AuthenticodeSignature`, pas par `signtool verify /pa`. | faible | `Import-PfxCertificate … -CertStoreLocation 'Cert:\CurrentUser\My'` | **documenté seulement** : c'est acceptable pour un certificat de test jetable, et l'ajout d'un nettoyage automatique pourrait détruire une clé que l'utilisateur veut garder. À décider explicitement, pas par surprise |
| **A-17** | `tools/inject-driver.ps1` : les vérifications de sécurité s'appuient sur `Get-Volume`/`Get-Partition`/`Get-Disk` (module `Storage`). Sur une session où le module manque, l'échec est une `CommandNotFoundException` au milieu des contrôles — message peu clair pour un garde-fou aussi important. | faible | lignes des contrôles de disque | **corrigé** : vérification explicite de la présence des applets en tête, avec un message qui dit quoi faire ; les garde-fous eux-mêmes n'ont pas été touchés |

---

## 2. Ce que l'audit a revérifié, valeur par valeur

Sources retéléchargées le 2026-12-27 : U1 = `u-boot@ece349ade297`,
`arch/arm/dts/mt8189.dtsi` (655 lignes) ; U2 = `u-boot@ece349ade297`,
`drivers/mmc/mtk-sd.c` (2 019 lignes) ; L1 = `linux@a79543c10b20`,
`drivers/mmc/host/mtk-sd.c` (3 454 lignes) ; P1 = `permux@e4b7c847`.

| Valeur | Source | Verdict |
|---|---|---|
| MSDC0 base `0x11230000`, taille `0x10000` | U1 | **confirmé** (`reg = <0 0x11230000 0 0x10000>`) |
| Fenêtre « top » `0x11e70000`, taille `0x1000` | U1 | **confirmé** (2ᵉ entrée `reg`) |
| `GIC_SPI 387`, niveau haut | U1 | **confirmé** |
| `GIC_SPI 388` pour MSDC1 | U1 | **confirmé** |
| Horloges `CLK_TOP_MSDC50_0_SEL`, `CLK_PERAO_MSDC0_H`, `CLK_PERAO_MSDC0` + noms `source`/`hclk`/`source_cg` | U1 | **confirmé** |
| Bases `topckgen 0x10000000`, `pericfg_ao 0x11036000` | U1 | **confirmées** (correction A-01) |
| Offsets `MSDC_CFG 0x0`, `IOCON 0x04`, `PS 0x08`, `INT 0x0c`, `INTEN 0x10`, `FIFOCS 0x14`, `SDC_CFG 0x30`, `SDC_STS 0x3c`, `BLK_NUM 0x50`, `PAD_TUNE0 0xf0` | L1 | **confirmés** |
| `MSDC_CFG_CKSTB` = bit 7 (lecture seule), `MSDC_CFG_PIO` = bit 3 | L1 | **confirmés** |
| `MSDC_TXDATA 0x18` / `MSDC_RXDATA 0x1c` par ordre des champs | U2 | **confirmés** (déduits de la structure, pas de constante — A-19) |
| `MSDC_FIFO_SIZE` = 128 ; `FIFOCS` RXCNT bits 7:0, TXCNT bits 23:16 | U2 | **confirmés** |
| `xhci0..4` : bases, IPPC, IRQ 385/386/472/473/474, pio 207/203/193/188/184, `syscon-wakeup` 0x214/0x21c/0x27c/0x284/0x28c | U1 | **confirmés** (les cinq lignes de `drivers/usb/docs.md` sont exactes, y compris `0x2e00` pour `xhci3`) |
| `pinctrl` base `0x10005000` + 8 autres fenêtres, 182 broches, IRQ 239 | U1 | **confirmés** |
| `pwrap 0x1cc04000`, IRQ 496, horloges PMIF | U1 | **confirmés** |
| SPI-NOR `0x11018000`, IRQ 390 | U1 | **confirmé** (ajouté par A-06) |
| `uart0 0x11001000`, IRQ 397 | U1 | **confirmé** (ajouté par A-18) |
| `ufshci 0x112b0000` (supprimé par P1) | U1, P1 | **confirmé** |
| `hs400-ds-delay = <0x1481b>`, `mmc-hs200-1v8`, `mmc-hs400-1v8`, `enhanced-strobe`, `vmmc`/`vqmmc` | P1 | **confirmés** |
| 11 fenêtres multimédia (mmsys, dsi0, ovl, rdma, pwm, edp, smi) | — | **non attribuées** : absentes de U1 (A-04) |
| `mm_iommu`, `smi_larb*`, `smi_disp_common` | — | **non attribuées** (A-05) |
| `scpsys 0x1c001000`, `infracfg_ao 0x10001000` | — | **non attribuées** (A-02, A-03) |
| GSI 419 (eMMC), 417/418/504/505/506 (xHCI), 271 (GPIO), 528 (pwrap) | déduits `SPI + 32` | **à vérifier** : la convention est plausible, aucune source ne l'écrit ; seul le `_CRS` réel fait foi |
| Fréquence de `CLK_TOP_MSDC50_0_SEL`, bits de porte `pericfg_ao`, tensions MT6359 | — | **à vérifier** (inchangé) |

---

## 3. Ce que l'audit n'a pas pu trancher

1. **Rien n'a été exécuté.** Aucune de ces corrections n'est confirmée par une
   machine : elles le sont par la compilation (`/W4`), par la lecture des
   sources épinglées, et par les garde-fous de la CI.
2. **L'installation des deux INF** (`DIRID 13`, sections d'installation non
   décorées, `ServiceBinary = %13%\…`) n'est validée par aucun `pnputil`.
3. **Les valeurs multimédia, IOMMU, `scpsys`, `infracfg_ao`** ne sont pas
   démenties : elles n'ont simplement pas de source dans ce dépôt. Elles
   resteront « à vérifier » jusqu'à ce qu'un device tree de plateforme soit
   épinglé, ou qu'une lecture sur la machine les donne.
4. **Le risque de blocage de la machine** (A-14) reste entier : il dépend du
   chargeur, pas du pilote.

---

## 4. Ce qui a changé dans ce dépôt à cause de cet audit

- 7 constats corrigés dans la documentation, 1 contradiction d'identifiants
  ACPI résolue, 2 fautes de code corrigées, 1 garde-fou ajouté, 1 workflow
  débranché d'une issue fermée, 1 script rendu plus clair en cas de module
  manquant.
- 3 constats **documentés sans correction** (A-14 risque de blocage, A-15
  sections d'installation, A-16 certificat importé) : les corriger ici
  reviendrait à faire semblant de savoir.
- Aucune valeur n'a été remplacée par une autre valeur inventée : quand la
  source manquait, la ligne dit maintenant **à vérifier** et dit **pourquoi**.
