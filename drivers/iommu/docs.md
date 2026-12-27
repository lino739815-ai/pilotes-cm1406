# 12. IOMMU

## 1. Windows fournit-il déjà quelque chose ?

| Piste | Verdict | Pourquoi |
|---|---|---|
| `SMMUv3` (inbox ARM64) | **Cadre, mais pas pour ce matériel** | Windows ARM64 sait piloter une SMMUv3 **décrite par IORT** dans ACPI. L'IOMMU MediaTek n'est pas une SMMUv3 : c'est un IOMMU maison, avec ses propres registres. |
| « DMA remapping » Windows | Oui, mais optionnel | Windows fonctionne sans IOMMU. Sans isolation DMA, un pilote fautif peut corrompre la mémoire — acceptable pour un portage, pas pour un produit. |
| Pilote MediaTek pour Windows | Inconnu, **à vérifier** | Aucune trace. |

## 2. Le matériel, tel que nos sources le décrivent

| Élément | Base | Source |
|---|---|---|
| IOMMU multimédia (`mm_iommu`) | `0x1e802000` | **à vérifier** : absent du fichier U1 épinglé (AUDIT.md A-05) |
| `smi_disp_common` | `0x1e801000` | **à vérifier** : absent du fichier U1 épinglé (AUDIT.md A-05) |
| `smi_larb0` / `smi_larb1` (arbitres locaux) | `0x1401c000` / `0x1401d000` | **à vérifier** : absents du fichier U1 épinglé (AUDIT.md A-05) |
| IOMMU de l'infrastructure (APU) | cité par LM : `mt8189_multi_dom_apu[]` — le MT8189 **est** reconnu dans `mtk_iommu.c` | LM |
| Nombre de LARB, banques, IRQ | **à vérifier** (dépend du dtsi de plateforme, absent) | — |

## 3. Registres

Carte extraite de LM `drivers/iommu/mtk_iommu.c` :

| Offset | Nom | Rôle |
|---|---|---|
| `0x000` | `REG_MMU_PT_BASE_ADDR` | base de la table de pages |
| `0x020` | `REG_MMU_INVALIDATE` | invalidation du TLB |
| `0x024` / `0x028` | `REG_MMU_INVLD_START_A` / `_END_A` | plage à invalider |
| `0x02c` / `0x038` | `REG_MMU_INV_SEL_GEN2` / `_GEN1` | sélection de génération |
| `0x048` | `REG_MMU_MISC_CTRL` | réglages divers |
| `0x050` | `REG_MMU_DCM_DIS` | désactivation de l'horloge dynamique |
| `0x054` | `REG_MMU_WR_LEN_CTRL` | longueur d'écriture |
| `0x110` | `REG_MMU_CTRL_REG` | contrôle principal |
| `0x114` | `REG_MMU_IVRP_PADDR` | adresse des registres d'invalidation |
| `0x118` | `REG_MMU_VLD_PA_RNG` | plage d'adresses physiques valides |
| `0x120` | `REG_MMU_INT_CONTROL0` | masque d'interruption |
| `0x124` | `REG_MMU_INT_MAIN_CONTROL` | cause d'interruption |
| `0x12c` | `REG_MMU_CPE_DONE` | fin d'opération |
| `0x134` | `REG_MMU_FAULT_ST1` | état de défaut |
| `0x13c` / `0x140` | `REG_MMU0_FAULT_VA` / `_INVLD_PA` | adresse fautive (banque 0) |
| `0x144` / `0x148` | `REG_MMU1_FAULT_VA` / `_INVLD_PA` | adresse fautive (banque 1) |
| `0x150` / `0x154` | `REG_MMU0_INT_ID` / `MMU1_INT_ID` | identifiant de l'interruption |

## 4. Dépendances

Horloges (bloc 3), et en aval : écran, vidéo, GPU (blocs 8, 13, 14). L'eMMC
n'utilise pas cet IOMMU (il fait du DMA direct).

## 5. Verdict

**Pas de code.** Écrire un IOMMU Windows signifierait fournir un
`DMA_IOMMU_INTERFACE` et des domaines de DMA : c'est un travail de niveau
`Hal`/`DmaRemapping`, hors de portée d'un pilote KMDF, et inutile tant que
Windows fonctionne sans. Ce qui manque, si on y revenait un jour :

1. le nombre de banques, de LARB et les IRQ par IOMMU du MT8189 ;
2. la correspondance IOMMU ↔ LARB ↔ périphérique maître ;
3. une description ACPI (`IORT` équivalent) que Windows saurait lire.
