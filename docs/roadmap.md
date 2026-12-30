# Feuille de route — pilotes graphiques du CM1406 (MT8189)

Objectif : un affichage accéléré sous Windows 11 ARM64, en deux temps —
d'abord le framebuffer (le GPU ne sert pas encore), puis l'accélération
Mali-G57.

> **Réalité (à jour, après implémentation + auto-vérification) :** le code du
> KMD est écrit (table DDI complète, Job Manager Valhall, MMU AArch64 4K,
> scanout OVL0 avec les vraies valeurs mmsys) et **passe un contrôle
> syntaxique gcc sans erreur ni warning** (`tools/check-syntax.sh`) ; il
> n'a jamais été lié par le WDK ni exécuté. La pile complète pour du rendu
> réel reste : compil+sign → DSDT confirmé → framebuffer affiché → port Mesa
> (UMD D3D) → ICD Vulkan (PanVK, non conforme). Des projets de référence sur
> d'autres SoC Mali (`D-Ogi/mali-wddm`, `notime2d8/wddm-mali-g52`) montrent
> l'ampleur de la partie user-mode.

## Étape 0 — Squelette (fait)

- [x] Dépôt vidé, reparti de zéro, recentré sur le graphique.
- [x] `drivers/gpu-mali/wddm/` : miniport WDDM **complet** — table DDI
      entièrement remplie (DxgkInitialize ne doit plus échouer), Job
      Manager Valhall (`mali_hw.c`), MMU GPU AArch64 4K (`mali_pt.c`),
      scanout OVL0/RDMA0/DVO0 avec routing mmsys réel (`mali_display.c`).
- [x] `drivers/display/kmdf/` : diagnostique DDP avec les vraies fenêtres
      MMIO (`disp_hw.h`).
- [x] `drivers/monitor/backlight/` : nouveau bloc — PWM eDP mt8183-layout
      (CON0 0x18 / CON1 0x1c), IOCTL set/query.
- [x] `drivers/mesa-umd/` : contrat KMD↔UMD (`mali_kmd_contract.h`) +
      plan de port Mesa panvk/panfrost + template ICD JSON.
- [x] `tools/dsdt-dump.ps1` : relever `_HID`/`_CRS` du DSDT sur la machine.
- [x] `.inf` (IDs ACPI plausibles + 2 variantes), workflow WDK des 3 pilotes.

## Étape 1 — Compilation, signature, DSDT

- [ ] Compiler les 3 pilotes en ARM64 (WDK, VS2022) — la **vérification
      syntaxique** est faite (`tools/check-syntax.sh`, gcc + stubs : 0 erreur,
      0 warning ; signatures DDI confrontées aux en-têtes de référence) mais
      le premier passage WDK reste à faire (msvc, liaison, wdf).
- [ ] Signer avec `tools/sign-driver.ps1`, tester avec test signing.
- [ ] Relever le DSDT (`tools/dsdt-dump.ps1`) : `_HID` GPU/display/PWM,
      fenêtres `_CRS`, IRQ. Ajuster les `.inf` et les bases MMIO si l'UEFI
      expose autre chose que les valeurs mainline.


## Étape 2 — Framebuffer (affichage seul, sans accélération)

- [x] `drivers/gpu-mali/wddm/mali_display.c` : routing mmsys + mutex +
      OVL0 layer 0 + RDMA0 passthrough (valeurs du patch mainline).
- [ ] Vérifier sur machine que le bureau s'affiche en 1920x1200 sans toucher
      à eDP TX / TVDPLL2 (hérités du UEFI GOP).
- [ ] `DxgkDdiPresentDisplayOnly` : flip de l'adresse de scanout (fait) et
      blit CPU de secours pour les CopyBits.

## Étape 3 — Mémoire WDDM

- [x] Segments WDDM : 1 local contigu (scanout + VRAM rendu, carve 256MB)
      + 1 aperture sysmem (`MaliQueryAdapterInfo`, `MaliCreateAllocation`).
- [x] MMU GPU interne (pas de SMMU sur ce chemin) : AS0 AArch64 4K,
      mappings via `MaliBuildPagingBuffer` + escapes UMD.

## Étape 4 — Accélération Mali-G57

- [x] Horloge GPU : gate `CLK_MFG_BG3D` dans mfgcfg (`MaliPowerOn`),
      domaines MFG2/MFG3 laissés au UEFI/SPM (à confirmer).
- [x] Job Manager Valhall : `MaliSubmitJob` (JS0, config flush/MMU),
      interruptions (`GPU_INT_*`, fautes MMU).
- [ ] Port Mesa user-mode (`drivers/mesa-umd/`) : winsys `pan_kmod` sur
      escapes, ICD PanVK, UMD D3D/Zink. **Le rendu réel dépend de ça.**
- [ ] DVFS (MFGPLL/OPP) et cooling — après le premier rendu.

## Étape 5 — Fusion et polish

- [x] Un seul miniport WDDM pilote GPU + scanout (l'affichage vit dans
      `gpu_mali.sys` ; `display.sys` reste l'outil de diagnostic).
- [ ] Gestion de l'énergie (`DxgkDdiSetPowerState` écrit), veille/reprise
      (protection EMI MFG1 : cf. `drivers/gpu-mali/hardware.md`).
- [ ] HDMI externe (chemin ext OVL1/RDMA1/COMP_CB5/DVO1, à valider).
