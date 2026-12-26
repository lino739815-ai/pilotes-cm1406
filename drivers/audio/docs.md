# 9. Audio

## 1. Windows fournit-il déjà du code ?

| Piste | Verdict | Pourquoi |
|---|---|---|
| `AudioPortCls` / `WaveRT` (inbox) | **Cadres, pas pilotes** | Windows fournit la pile audio (moteur, `audiodg`) et attend un pilote de miniport pour le contrôleur, plus éventuellement un pilote pour le codec. |
| Codec Realtek RT5650 sous Windows | Existe pour d'autres machines, **pas ici** | Realtek publie des pilotes de codec pour Windows, mais ils sont attachés à un bus décrit (HDA ou I2S décrit en ACPI). Sur le CM1406, aucune description. |
| DSP/DMIC | Non | Le traitement (égaliseur, annulation d'écho) est propre à ChromeOS. |

## 2. Le matériel, tel que nos sources le décrivent

| Élément | Valeur | Source |
|---|---|---|
| Codec | Realtek **RT5650**, un seul, pour le casque **et** les haut-parleurs (étage classe D intégré, pas d'amplificateur externe) | P1 |
| Bus du codec | `i2c2`, adresse `0x1a` | P1 |
| Interruption du codec | `pio 4`, front montant et descendant | P1 |
| Alimentations du codec | `avdd` et `cpvdd` = `mt6359_vaud18_ldo_reg` (PMIC, bloc 5) | P1 |
| Détection de la prise jack | `cbj-sleeve-gpios` = `pio 30`, actif haut ; broche 30 en sortie basse au repos | P1 |
| Micro interne | **DMIC0**, force d'attaque 8 sur les broches DMIC | P1 |
| Liens I2S | `I2SOUT0_BE` et `I2SIN0_BE`, horloge fournie par le CPU (`mediatek,clk-provider = "cpu"`) | P1 |
| Codec alternatif (autre machine) | `nau8825` : présent dans LM pour le MT8189, **pas** sur le CM1406 | LM, P1 |
| Base de l'AFE (contrôleur audio) | **à vérifier** : aucune de nos sources ne la donne | — |
| Interruptions de l'AFE | **à vérifier** | — |

## 3. Registres

**Bonne nouvelle** : c'est, avec l'eMMC, le bloc le mieux documenté
publiquement. LM `sound/soc/mediatek/mt8189/` contient 12 fichiers, dont
`mt8189-reg.h` — **9231 définitions**, 641 783 octets : la carte de registres
complète de l'AFE du MT8189, y compris les registres de l'IRQ
(`AFE_IRQ_MCU_EN`, `AFE_IRQ0_MCU_DOMAIN_MASK` = `0x7`, `AFE_IRQ0_MCU_FS_MASK` =
`0x1f`, `AFE_IRQ0_CLR_CFG`…). Licence GPL-2.0 : référence de lecture, pas de
recopie.

Il manque seulement l'**adresse de base** de l'AFE et son IRQ, qui sont dans le
`dtsi` de la plateforme (absent de nos sources).

## 4. Dépendances

I2C (bloc 6) pour le codec, PMIC (bloc 5) pour `vaud18`, broches (bloc 4),
horloges audio du `topckgen` (bloc 3), IOMMU pour le DMA (bloc 12, optionnel).

## 5. Verdict

**Pas de code aujourd'hui**, mais c'est le bloc le plus proche d'un squelette
possible, pour une raison simple : la carte de registres existe.

Ce qui manque, précisément :
1. l'adresse de base de l'AFE et son IRQ sur le MT8189 ;
2. la séquence d'initialisation des horloges audio (les PLL `apll1/2`,
   `hdmipll`) — dans `mt8189-afe-clk.c` pour Linux ;
3. une description ACPI qui déclare le codec sur un bus I2S : sans elle, le
   miniport n'aurait aucun codec à connecter.

Ordre suggéré : un squelette de **miniport de contrôleur** (sans codec) serait
utile en premier, mais il ne produirait aucun son — donc rien de vérifiable. Le
codec, lui, exigerait de décrire l'I2S en ACPI.
