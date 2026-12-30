# Pilotes graphiques du CM1406 — index des blocs

Tous en ARM64, tous ciblés Windows 11 sur tarkin (MT8189).

| Bloc | Pilote | Rôle | État |
|---|---|---|---|
| `gpu-mali/wddm/` | `gpu_mali.sys` (WDDM 2.1 miniport) | GPU Mali-G57 MC2 **+ scanout DDP** : Job Manager Valhall, MMU AArch64-4K AS0, allocations VidPN, present | écrit, jamais compilé |
| `display/kmdf/` | `display.sys` (KMDF) | Diagnostique du chemin DDP (`GUID_DEVINTERFACE_CM1406_DISPLAY`) | écrit, jamais compilé |
| `monitor/backlight/` | `backlight.sys` (KMDF) | Backlight eDP via `disp_pwm0` (IOCTL set/query) | écrit, jamais compilé |
| `mesa-umd/` | `mali_umd.dll` / `vulkan_mtk.dll` (à produire) | Contrat KMD↔UMD + plan de port Mesa (panvk/panfrost) | contrat + plan, port à faire |

Conventions :
- **L'affichage vit dans le miniport** (`mali_display.c`) : WDDM exige un
  adaptateur unique. `display.sys` n'est qu'un outil de terrain.
- Chaque valeur de registre est tracée dans le `hardware.md` du bloc avec
  sa source (DTS mainline/quigon, patchs, panfrost).
- Les IDs ACPI viennent du DSDT : `tools/dsdt-dump.ps1` avant toute
  installation.
- Pas de code GPL copié : les offsets de registres sont des constantes
  matérielles, le code C est écrit ici (MIT).
