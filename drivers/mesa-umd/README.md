# mesa-umd — UMD D3D + ICD Vulkan (port Mesa panvk/panfrost)

Le miniport WDDM (`drivers/gpu-mali/wddm/`) ne fournit **pas** seul D3D ni
Vulkan. Sous Windows il faut :

1. un **UMD D3D** (`*.dll` exportant `OpenAdapter`/`CreateDevice`, compilateur
   de shaders + flux de commandes) ;
2. un **ICD Vulkan** (`vulkan_*.dll` + JSON) pour les applications Vulkan.

Le chemin le plus court est un **port Mesa** (même modèle que les projets
`wddm-mali` / `wddm-mali-g52` sur Mali-G52) :

| Bloc Mesa | Utilisation | pont Windows |
|---|---|---|
| `src/panfrost/lib` (genxml v10, midgard/bifrost headers) | descripteurs de tache Valhall | direct, code MIT |
| `src/panvk` | Vulkan ICD (Bifrost/Valhall JM) | winsys `pan_kmod` -> Escape |
| `src/gallium/drivers/panfrost` + `src/gallium/winsys` | D3D via Zink ou D3D11-on-Vulkan | winsys -> Escape |

## Contrat KMD

Voir `mali_kmd_contract.h` : l'UMD parle au KMD par `DxgkDdiEscape`
(type `0x4D414C49`), et les job chains Valhall partent par la DDI standard
`DxgkDdiSubmitCommand`. La MMU GPU est unique (AS0, AArch64 4K) : l'UMD
demande au KMD les mappings (`MALI_ESC_MAP`).

## Plan d'implémentation

1. **winsys `pan_kmod_wddm.c`** : implémenter l'API `pan_kmod`
   (open, alloc, map, unmap, fence) sur les escapes du contrat.
2. **ICD panvk** : compiler `src/panvk` ciblant `pan_kmod_wddm` ; produire
   `vulkan_mtk.dll` + `vulkan_mtk_icd.json` (template ci-dessous).
3. **UMD D3D** : soit D3D11 natif (Gallium), soit passer par l'ICD Vulkan +
   `vkd3d`/DXVK pour D3D12/11.
4. **Validation** : `vulkaninfo`, triangle Vulkan, puis DXVK sur les jeux
   légers. Attendu : **non conforme** Vulkan au début.

## ICD JSON (template)

```json
{
  "file_format_version": "1.0.0",
  "ICD": {
    "library_path": ".\\vulkan_mtk.dll",
    "api_version": "1.3.0",
    "is_portability_driver": true
  }
}
```

Le loader Windows (vulkan-1.dll ARM64X) trouve le JSON via
`VK_DRIVER_FILES` ou `HKLM\SOFTWARE\Khronos\Vulkan\Drivers`.

## Ce qui ne peut pas être écrit ici

Un port Mesa complet (des milliers de fichiers, compilation ARM64) ne
passe pas dans ce dépôt : ce dossier fixe le **contrat**, les **templates**
et l'**ordre d'implémentation**. Le KMD de `drivers/gpu-mali/wddm/` est
conçu pour ce contrat (job submission, MMU AS0, fences).
