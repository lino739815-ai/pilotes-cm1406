# Feuille de route — pilotes graphiques du CM1406 (MT8189)

Objectif : un affichage accéléré sous Windows 11 ARM64, en deux temps —
d'abord le framebuffer (le GPU ne sert pas encore), puis l'accélération
Mali-G57.

> **Réalité :** ce dépôt est au stade squelette. Il ne fournit **ni** pilote
> fonctionnel, **ni** accélération 3D, **ni** Vulkan. La pile complète pour
> du Vulkan sous Windows sur un Mali est : firmware/platforme ( ACPI,
> horloges, alimentation, MTCMOS ) → **KMD** WDDM complet → **UMD** D3D →
> **ICD Vulkan** (port de Mesa PanVK ; non conforme, expérimental). Des
> projets de référence sur d'autres SoC Mali (Mali-G52 / RK3562, RK3576)
> montrent l'ampleur du travail : `D-Ogi/mali-wddm` (Magi) et
> `notime2d8/wddm-mali-g52`. Rien de tel n'existe aujourd'hui pour le
> MT8189 / Mali-G57.

## Étape 0 — Squelette (fait)

- [x] Dépôt vidé, reparti de zéro, recentré sur le graphique.
- [x] `drivers/gpu-mali/wddm/gpu_mali.c` : miniport WDDM 3.0 complet
      (toutes les `DxgkDdi*`), chemin display-only câblé, accélération en
      stub.
- [x] `drivers/display/kmdf/display.c` : pilote KMDF du contrôleur
      d'affichage, mapping des registres.
- [x] `.inf`, `.vcxproj`, `.sln`, workflow WDK, script de signature.

## Étape 1 — Compilation et chargement

- [ ] Compiler les deux projets en ARM64 avec le WDK (VS2022).
- [ ] Signer avec `tools/sign-driver.ps1`, injecter dans le support de test.
- [ ] Confirmer les adresses de registres dans le DSDT ACPI de la machine
      (GPU `mediatek,mt8189-mali`, contrôleur d'affichage) et les reporter
      dans les `hardware.md`.
- [ ] Le miniport énumère un adaptateur, `DxgkDdiStartDevice` mappe les
      fenêtres de registres.

## Étape 2 — Framebuffer (affichage seul, sans accélération)

- [ ] `drivers/display` : programmer le pipeline MT8189 (OVL/RDMA), les
      timings eDP, et afficher un motif de test.
- [ ] `DxgkDdiPresentDisplayOnly` : copier le framebuffer source dans le
      tampon de balayage (memcpy CPU pour l'instant).
- [ ] Mode texte / bureau Windows visible en 1600p.

## Étape 3 — Gestion de la mémoire (WDDM)

- [ ] `DxgkDdiCreateAllocation` / `DestroyAllocation` / `DescribeAllocation` :
      allocations de segments, page tables GPU via l'IOMMU/SMMU.
- [ ] `DxgkDdiCreateProtectedSession` si nécessaire pour la vidéo protégée.

## Étape 4 — Accélération Mali-G57

- [ ] Horloge GPU (`clk-mt8189-mfg`, gate `CLK_MFG_BG3D`) et domaine
      d'alimentation.
- [ ] Job Manager Bifrost : soumission de chaînes de commandes
      (`JOB` registers), interruptions de fin de travail.
- [ ] Command streamer et tiler : premier rendu 2D (blit accéléré), puis 3D.
- [ ] Référence : Panfrost (`drivers/gpu/drm/panfrost`) pour la séquence
      d'initialisation du G57.

## Étape 5 — Fusion et polish

- [ ] Un seul miniport WDDM pilote GPU + contrôleur d'affichage.
- [ ] Gestion de l'énergie (`DxgkDdiSetPowerState`), reprise après veille.
- [ ] HDMI externe (4K60 annoncé par le SoC, à valider sur la machine).
