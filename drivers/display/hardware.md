# display — notes matérielles (DDP MT8189 + eDP)

Chaque valeur cite sa source. Les adresses de registres doivent être
confirmées dans le **DSDT ACPI** de la machine avant la première exécution.

## Pipeline (DDP)

| Ordre | Composant | Rôle | Source |
|---|---|---|---|
| 1 | `DISP_OVL0` | Overlay : composition des couches depuis le framebuffer | `mtk_drm_drv.c`, `mt8189_mtk_ddp_main` |
| 2 | `DISP_RDMA0` | Read DMA : lecture du tampon de l'overlay | idem |
| 3 | `COMP0_OUT_CB4` | Sortie du compositor vers l'interface panneau | idem |

Chemin secondaire `mt8189_mtk_ddp_ext` :
`OVL1 → RDMA1 → COMP0_OUT_CB5`.

Les fenêtres de registres de chaque bloc sont décrites par les nœuds
`mediatek,mt8189-disp-ovl`, `mediatek,mt8189-disp-rdma`, etc. du device
tree ChromiumOS 6.6 (`arch/arm64/boot/dts/mediatek/mt8189*.dtsi`).

## Panneau

| Champ | Valeur | Source |
|---|---|---|
| Interface | **eDP** (dalle interne) | Audit matériel CM1406 (`docs/HARDWARE-AUDIT.md`, port tarkin) |
| Résolution max | jusqu'à 1600p @ 60 Hz (interne) | Fiche MediaTek Kompanio 540 |
| Rétroéclairage | PWM / EC | Audit matériel CM1406 |

Le panneau est découvert par son EDID sur le bus eDP. Ses timings
(clock pixel, blanking, sync) sont lus à l'initialisation, pas codés en dur.

## Alimentation et horloges

| Champ | Valeur | Source |
|---|---|---|
| Domaine | MTCMOS display (`mtcmos_display_power_on`) | `coreboot/src/soc/mediatek/common/display.c` |
| Horloges | Horloges DDP / eDP du SoC MT8189 | Device tree MT8189 |

Le sous-système d'affichage doit être alimenté (MTCMOS) **avant** tout
accès aux registres OVL/RDMA/eDP.

## Ce qui reste à confirmer sur la machine

- [ ] Adresses de base de `OVL0`, `RDMA0`, `COMP0` et du contrôleur eDP (DSDT).
- [ ] Numéros d'IRQ du DDP et de l'eDP (DSDT).
- [ ] Registres MTCMOS display et horloges DDP (DSDT).
- [ ] Timings EDID réels de la dalle (à lire sur la machine).
- [ ] ID ACPI du contrôleur d'affichage pour le `.inf`.
