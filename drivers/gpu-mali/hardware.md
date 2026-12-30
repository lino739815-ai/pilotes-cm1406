# gpu-mali — notes matérielles (Mali-G57 MC2, MT8189)

Chaque valeur cite sa source. Les adresses de registres sont celles du
device tree ChromiumOS ; **elles doivent être confirmées dans le DSDT ACPI
de la machine** avant la première exécution.

## Identification

| Champ | Valeur | Source |
|---|---|---|
| GPU | ARM Mali-G57 MC2 (Bifrost, 2 cœurs) | Fiche MediaTek Kompanio 540 (MT8189) |
| ID produit | `0x9093` | docs GPU du port postmarketOS tarkin |
| Compatible (DT) | `mediatek,mt8189-mali` | `arm,mali-bifrost.yaml`, série MT8189 |
| Fréquence | 390–1100 MHz | Fiche MediaTek Kompanio 540 |

## Fenêtre de registres

Le GPU expose une fenêtre de registres mappée en mémoire, décrite par le
nœud `mediatek,mt8189-mali` du device tree
(`arch/arm64/boot/dts/mediatek/mt8189.dtsi`, arbre ChromiumOS 6.6). Sous
Windows, cette fenêtre arrive via les ressources ACPI (`_CRS`) du
périphérique GPU ; le miniport la mappe avec `MmMapIoSpace` dans
`DxgkDdiStartDevice`.

Registres Bifrost utilisés (référence : Panfrost,
`drivers/gpu/drm/panfrost`, et le manuel ARM Mali-G57) :

| Registre | Rôle |
|---|---|
| `GPU_PROD_ID` / `GPU_ARCH` | Identification (attendu `0x9093`) |
| `GPU_COMMAND` | Commandes de contrôle (soft reset, etc.) |
| `GPU_STATUS` | État du GPU |
| `GPU_IRQ_MASK` / `GPU_IRQ_STATUS` | Masque et état des interruptions |
| `JOB_IRQ_MASK` / `JOB_IRQ_STATUS` | Interruptions du Job Manager |
| `JOB_SLOT` (x4) | Soumission des chaînes de commandes |
| `JOB_IRQ` | Interruptions de fin de travail |

## Horloge et alimentation

| Champ | Valeur | Source |
|---|---|---|
| Contrôleur d'horloge | `clk-mt8189-mfg` | Série MT8189 mainline, patch GPU |
| Gate | `CLK_MFG_BG3D` | idem |
| Domaine | `mt8189-mfgcfg` | idem |
| Alimentation | Domaine de puissance MFG du SoC | Device tree MT8189 |

Le miniport doit activer l'horloge et le domaine d'alimentation avant de
toucher aux registres du GPU, et les couper dans `DxgkDdiSetPowerState`
quand le GPU passe en D3.

## IOMMU / SMMU

Le Mali-G57 accède à la mémoire système via le SMMU du SoC. Les page tables
GPU sont gérées par le miniport (`DxgkDdiCreateAllocation`) et mappées dans
l'espace d'adressage du GPU. Référence : `drivers/gpu/drm/panfrost`
(gestion des pages) et la série `70-smi` du port MT8189.

## Ce qui reste à confirmer sur la machine

- [ ] Adresse de base de la fenêtre de registres (DSDT ACPI).
- [ ] Ligne d'IRQ du GPU (DSDT ACPI).
- [ ] Adresses des registres d'horloge/alimentation MFG (DSDT ACPI).
- [ ] ID ACPI du périphérique GPU pour le `.inf`.
