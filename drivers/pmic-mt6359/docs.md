# 5. PMIC MT6359

## 1. Windows fournit-il déjà quelque chose ?

| Piste | Verdict | Pourquoi |
|---|---|---|
| Cadre « regulator » Windows | N'existe pas | Sous Windows, les tensions du SoC sont réglées par le firmware et par des `PowerResource` ACPI. Aucun pilote ne s'enregistre comme fournisseur de tensions. |
| `ACPI` + `INT3472`/`PNP0C0X` génériques | Insuffisant | Rien de tel n'est décrit sur un Chromebook. |
| Pilote MediaTek pour Windows | Inconnu, **à vérifier** | Aucune trace publique. |

Ce qui **est** utile sous Windows : le PMIC contient aussi l'horloge 32 kHz, les
touches de démarrage et la mesure de la batterie pour certaines machines. Aucun
de ces rôles n'est décrit pour le CM1406 dans nos sources.

## 2. Le matériel, tel que nos sources le décrivent

| Élément | Valeur | Source |
|---|---|---|
| Interface `pwrap` | `0x1cc04000`, `0x1000` | U1 |
| Interruption `pwrap` | `GIC_SPI 496` haut niveau (GSI 528 **déduite**) | U1 |
| Horloges `pwrap` | `CLK_VLPCFG_REG_PMIF_SPMI_M_SYS`, `CLK_VLPCFG_REG_PMIF_SPMI_M_TMR` | U1 |
| Compatible | `mediatek,mt8189-pwrap`, `mediatek,mt8195-pwrap` | U1 |
| Alimentation eMMC `vmmc` | `mt6359_vemc_1_ldo_reg` | P1 |
| Alimentation eMMC `vqmmc` | `mt6359_vufs_ldo_reg` | P1 |
| Alimentation du pont HDMI (1,0 V) | `mt6359_vpa_buck_reg`, réglé à 1 000 000 µV exactement | P1 |
| Alimentation du codec audio | `mt6359_vaud18_ldo_reg` (`avdd` et `cpvdd`) | P1 |

## 3. Registres

Le MT6359 ne se lit pas en mémoire : on y accède par `pwrap`, un pont
série/SPI interne au SoC. Les adresses ci-dessous sont donc des **adresses
internes au PMIC**, atteintes via `pwrap`.

| Registre | Adresse | Contenu utile | Source |
|---|---|---|---|
| `MT6359_LDO_VEMC_CON0` | `0x1cb8` | activation VEMC, bit 0 | LM `include/linux/mfd/mt6359/registers.h` |
| `MT6359_LDO_VEMC_MON` | `0x1cba` | état de sortie VEMC | idem |
| `MT6359_LDO_VUFS_CON0` | `0x1d98` | activation VUFS, bit 0 | idem |
| `MT6359_LDO_VUFS_MON` | `0x1d9a` | état de sortie VUFS | idem |
| `MT6359_VEMC_ANA_CON0` | `0x1fa0` | tension VEMC : `VOSEL` = bits 11:8 | idem |
| `MT6359_VUFS_ANA_CON0` | `0x2024` | tension VUFS : `VOSEL` = bits 11:8 | idem |

Ce fichier d'en-tête compte **520** définitions : c'est, avec l'audio et l'eMMC,
l'un des rares blocs dont la carte de registres soit publiquement disponible
(sous GPL : elle sert de référence, elle n'est pas recopiée).

Les régulateurs nommés par Linux (`buck_vs1`, `buck_vcore`, `buck_vgpu11`,
`buck_vpu`, `buck_vmodem`, `ldo_vemc`, `ldo_vufs`…) et leurs plages de tension
sont dans LM `drivers/regulator/mt6359-regulator.c` (ex. `buck_vcore`
400 000 – 1 193 750 µV par pas de 6 250 µV). Utile pour savoir ce que le
firmware a déjà réglé, pas pour écrire un pilote Windows.

## 4. Dépendances

Horloges VLP (bloc 3), broches SPI du `pwrap` (bloc 4). En aval : eMMC (bloc 1),
audio (bloc 9), écran/HDMI (bloc 8) — tous dépendent d'une tension que le PMIC
fournit.

## 5. Verdict

**Pas de code.** Deux raisons de fond :

1. Windows n'a pas de consommateur pour un pilote de régulateurs.
2. Ce qui serait réellement utile — lire l'état des tensions au démarrage,
   piloter la charge de la batterie — passe par le EC (bloc 7) sur un
   Chromebook, pas par le PMIC directement.

Ce qui manque pour aller plus loin : la séquence d'accès `pwrap` du MT8189
(format des transactions, gestion du `ulposc`), qui n'est pas documentée dans nos
sources ; LM `drivers/soc/mediatek/mtk-pmic-wrap.c` la contient pour Linux.
