# 1. eMMC (contrôleur MSDC)

Bloc déjà traité par la tâche 1 : la documentation complète est dans
[`../../drivers/emmc/hardware.md`](../../drivers/emmc/hardware.md), le pilote de diagnostic dans
`drivers/emmc/diagnostic/msdc.c`. Cette page ne la répète pas, elle rappelle ce qui décide du
verdict Windows et renvoie aux sections utiles.

## 1. Windows fournit-il déjà quelque chose ?

| Piste | Verdict | Pourquoi |
|---|---|---|
| `sdhc.sys` / `sdbus.sys` (pile SD/SDIO inbox) | **Non réutilisable** | Ces pilotes pilotent un contrôleur conforme à la *SD Host Controller Specification* : un jeu de registres fixe à partir de `0x00` (`SDMA`, `BLKSIZE`, `ARGUMENT`, `TRANSFER_MODE`, `COMMAND`, `RESPONSE0-3`, `PRESENT_STATE`…). Le MSDC de MediaTek a sa propre carte de registres (`MSDC_CFG 0x00`, `IOCON 0x04`, `SDC_CMD 0x34`…) : rien ne coïncide. |
| `ufssd.sys` (UFS) | Non | Le CM1406 a bien un contrôleur UFS (`ufshci@112b0000`, U1), mais P1 **le supprime** (`/delete-node/ &ufshci`) : le stockage utile est l'eMMC. |
| Pilote MediaTek pour Windows sur MT8189 | Inconnu, **à vérifier** auprès d'ASUS/MediaTek | Aucune trace publique trouvée. |

Vérification réelle : sur un CM1406 sous Windows, regarder si un contrôleur
apparaît dans le Gestionnaire de périphériques (§ « Autres périphériques ») —
aujourd'hui il n'apparaît pas du tout, faute de description ACPI.

## 2. Ce que le pilote actuel fait, et ne fait pas

`drivers/emmc/diagnostic/msdc.c` est un **diagnostic** : il lit les registres du contrôleur et
s'arrête là. Il **ne permet pas** à l'installeur Windows de voir l'eMMC, et ne
prétend pas le faire (voir `drivers/emmc/roadmap.md`). État : compilé et signé en CI,
**jamais chargé sur un CM1406**.

## 3. Valeurs de référence

Elles sont dans `drivers/emmc/hardware.md` § 3 et § 4, avec leur source : base `0x11230000`
(+ région « top » `0x11e70000`), `GIC_SPI 387` (GSI 419 **déduit**), horloges
`CLK_TOP_MSDC50_0_SEL`, `CLK_PERAO_MSDC0_H`, `CLK_PERAO_MSDC0`, broches CLK 162,
CMD 161, DAT0-7 166/165/164/163/159/158/157/156, RSTB 160, DSL 167.

## 4. Dépendances

Horloges (bloc 3), broches (bloc 4), alimentation `vmmc`/`vqmmc` par le PMIC
(bloc 5), et la description ACPI qui n'existe pas.

## 5. Verdict

Squelette existant, en lecture seule. La suite (écriture, DMA, démarrage de
Windows dessus) reste dans `drivers/emmc/roadmap.md`, et n'a de sens qu'une fois le
reste du système capable de décrire le matériel.

**Cadre choisi pour la suite** : un miniport **`sdport`**, pas `Storport`. Le
contrat a été lu dans le WDK ([`../../drivers/emmc/sdport-contract.md`](../../drivers/emmc/sdport-contract.md))
et un **squelette** existe dans `drivers/emmc/sdport-miniport/` : il compile en CI et
n'accède à aucun registre — il ne fait donc rien.
L'analyse complète (16 fonctions du contrat, 11 opérations de bus, correspondance
avec `mtk-sd.c`, incompatibilités, réserves) est dans
[`../../drivers/emmc/bus-driver-choice.md`](../../drivers/emmc/bus-driver-choice.md). Les deux
réserves de la première version y sont **levées** : le PIO existe et est
documenté (`MSDC_TXDATA 0x18`, `MSDC_RXDATA 0x1c`), et la seconde fenêtre de
registres est facultative.
