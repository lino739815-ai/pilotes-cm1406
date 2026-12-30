# Bloc gpu-mali — miniport WDDM Mali-G57 MC2 (MT8189)

`gpu_mali.sys` : l'adaptateur graphique complet de Windows (rendu + scanout).

## Fichiers

| Fichier | Contenu |
|---|---|
| `wddm/gpu_mali.c` | DriverEntry, table DDI complète (WDDM 2.1), PnP, allocations, VidPN, present, escapes |
| `wddm/mali_hw.c` | Bring-up matériel : mfgcfg (gate BG3D), soft reset, GPU_ID 0x9093, IRQ GPU/MMU, Job Manager JS0, cache flush |
| `wddm/mali_pt.c` | MMU GPU interne : tables AArch64 4K (L0→L1→L2), install/flush AS0 |
| `wddm/mali_hw.h` | Carte des registres Valhall JM (offsets réels, voir hardware.md) |
| `wddm/mali_display.c` | Scanout : routing mmsys réel, mutex SOF DVO, OVL0 layer 0, RDMA0 |
| `wddm/gpu_mali.inf` | Paquet Display, IDs `ACPI\VEN_MTK&DEV_9093` + `ACPI\MTK9093` (à confirmer via DSDT) |

## Points de conception

- **Segments WDDM** : seg 1 = bloc contigu 256 MB (carve au StartDevice,
  adresses physiques — le DMA display n'a pas d'IOMMU), seg 2 = aperture
  sysmem pour le rendu.
- **Rendu** : l'UMD Mesa produit des chaînes de descripteurs Valhall (64 o,
  `mali_hw.h`) dans une allocation `exec` ; `DxgkDdiSubmitCommand` les pousse
  sur JS0. Fences = jobs WRITE_VALUE + compteur `LastCompletedFence`.
- **UMD contract** : escapes type `0x4D414C49` (`drivers/mesa-umd/mali_kmd_contract.h`).
- **TDR** : `DxgkDdiResetFromTimeout` refait le soft reset + réinstalle AS0.
- **Alimentation** : gate BG3D ferme au StopDevice/D3 ; domaines MFG
  laissés au UEFI/SPM tant que le DSDT n'est pas relevé.

## Limites connues (honnêtes)

- Jamais compilé (pas de WDK ici) : premier build à corriger sur machine.
- Le curseur HW n'est pas implémenté (`STATUS_NOT_IMPLEMENTED`) : le DWM
  dessine en soft au début.
- Les jobs WRITE_VALUE du BuildPagingBuffer (FILL) sont TODO.
- eDP TX, TVDPLL2 et l'enlace du lien eDP restent au UEFI GOP (intentionnel).
