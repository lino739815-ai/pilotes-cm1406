# GPU — MT8189 / Mali-G57 MC2 (valeurs relevées)

Identité confirmée par le DTS tarkin (mainline + ChromeOS 6.6) et les patches
quigon du dépôt postmarketOS-sur-Google-Tarkin-CM1406-MT8189.

## Identité

| Champ | Valeur |
|---|---|
| GPU | ARM **Mali-G57 MC2**, 2 coeurs shader, 390–1100 MHz |
| Architecture | **Valhall "JM"** (Job Manager, pas CSF) — `arm,mali-valhall-jm` |
| ID produit | **`0x9093`** (registre `GPU_ID`, base `0x13000000`) |
| Compatible DTS | `mediatek,mt8189-mali` → platform data = mt8188/mt8370 |
| Quirk MMU | **`GPU_QUIRK_FORCE_AARCH64_PGTABLE`** : tables AArch64 4K |
| Domaines alim | MFG2 (`core0`) + MFG3 (`core1`), sous MFG1 ; supply `mt6359_vproc1` |
| Horloge | gate **`CLK_MFG_BG3D`** dans `mfgcfg` `0x13fbf000` (set 0x4 / clr 0x8 / sta 0x0, shift 0), PLL = `MFGPLL` (apmixedsys), mux `CLK_TOP_MFG_REF_SEL` |

## Fenêtres MMIO et IRQ (GIC SPI, level-high)

| Bloc | Adresse | Taille | IRQ |
|---|---|---|---|
| GPU (GPU_CONTROL + JS + MMU) | `0x13000000` | 0x4000 | job SPI 271, mmu SPI 270, gpu SPI 269 |
| mfgcfg | `0x13fbf000` | 0x1000 | — |
| Protection bus MFG1 (EMI/GALS) | `0x10270000` | 0x1000 | — |

Pièges connus (comments du DTS mainline) :
- les registres `mfgcfg` sont **dans le domaine MFG1** : les lire domaine
  éteint = SError/bus error ;
- la protection de bus MFG1 a une étape EMI dans `emicfg_ao_mem` :
  sans elle, après suspend le premier accès display/GPU fait un SError.

## Registres Valhall JM (interface panfrost, base GPU_CONTROL)

| Reg | Offset | Rôle |
|---|---|---|
| `GPU_ID` | 0x0000 | version + produit (`0x9093`) |
| `GPU_INT_RAWSTAT/CLEAR/MASK/STAT` | 0x0020–0x002c | IRQ GPU (`BIT8` = reset done) |
| `GPU_CMD` | 0x0030 | `0x01` soft reset, `0x02` hard reset, `0x08` clean+inv caches |
| `GPU_STATUS` | 0x0034 | état |
| `GPU_LATEST_FLUSH_ID` | 0x0038 | ID de flush cache |
| `GPU_FAULT_STATUS/ADDRESS` | 0x003c–0x0044 | dernière faute |
| `GPU_PWR_KEY` | 0x0050 | clé 0x2968A819 avant OVERRIDE |
| `GPU_SHADER_PRESENT_LO` | 0x0100 | bitmap coeurs (2 sur MC2) |
| `GPU_L2_MMU_CONFIG` | 0x0f0c | config L2/MMU |
| JS (Job Manager) | 0x1800, slot 0x80 | `JS_CONFIG/JS_COMMAND/JS_HEAD_NEXT…` |
| MMU INT | 0x2000 | fautes MMU |
| AS (address spaces) | 0x2400, stride 0x100 | `TRANSTAB`, `TRANSCFG`, `COMMAND`, `FAULTSTATUS`… |

Voir `wddm/mali_hw.h` pour la carte complète encodée côté pilote.

## MMU interne

- Format **AArch64 4K** imposé (`AS_TRANSCFG_ADRMODE_AARCH64_4K` = 6).
- INA 48 bits, OUTA 40 bits (physique du SoC).
- PTW : memattr NC, shareable outer, read-allocate.
- Le DMA **display n'a pas d'IOMMU** (chemin display en mode physique,
  buffers contigus) — cf. `drivers/display/hardware.md`.

## Ce qui reste à relever sur la machine

1. **DSDT ACPI** : `_HID` du nœud GPU (attendu proche de `MTK9093`), fenêtres
   `_CRS` réellement réservées par l'UEFI, IRQ routées. Outil :
   `tools/dsdt-dump.ps1`.
2. Registres **SPM** (domaines MTCMOS) : base à relever (DTS SoC absent du
   dépôt tarkin).
3. Fréquence `MFGPLL` réelle et table OPP : mesurable via `MFGPLL` apmixedsys.
