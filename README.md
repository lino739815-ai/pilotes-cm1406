# pilotes-cm1406 — Pilotes graphiques

Pilotes Windows 11 ARM64 pour l'ASUS Chromebook CM1406 (Google *tarkin*,
MediaTek Kompanio 540 / **MT8189**), **uniquement pour le graphique** :
accélération GPU et affichage.

> On repart de zéro. Ce dépôt ne contient **que** les pilotes graphiques.
> Tout le reste (eMMC, USB, audio, réseau…) est hors sujet ici.

## ⚠️ État réel : rien ne fonctionne encore

Ce dépôt contient des **squelettes non compilés**, pas un pilote utilisable :

- **Aucun affichage** : les Hardware ID des `.inf` sont des placeholders, les
  adresses de registres ne sont pas confirmées dans le DSDT, le pipeline
  DDP/eDP n'est pas programmé.
- **Aucune accélération GPU** : les `DxgkDdi*` de rendu (allocations, mémoire,
  contextes, soumission de commandes, interruptions, SMMU) ne sont pas
  implémentés ; `DxgkInitialize` échouerait sur les DDIs manquants.
- **Aucun Vulkan** : sous Windows, Vulkan nécessite un **ICD** (user-mode)
  en plus du KMD et du UMD D3D. Aucun ICD n'existe ici, et il n'existe pas
  d'ICD Vulkan Arm officiel pour le Mali-G57 sur ce SoC sous Windows. Le
  chemin réaliste est un port de **Mesa PanVK** (non conforme), comme dans
  les projets `wddm-mali` / `wddm-mali-g52` sur d'autres SoC Mali.

Voir `docs/roadmap.md` pour la chaîne complète à implémenter.

## Matériel graphique du CM1406

| Bloc | Matériel | Rôle |
|---|---|---|
| **GPU** | ARM **Mali-G57 MC2** (Bifrost, 2 cœurs, 390–1100 MHz, ID produit `0x9093`) | Rendu / accélération 2D-3D |
| **Affichage** | Contrôleur MT8189 (pipeline `DISP_OVL`/`RDMA`/`WDMA`) + dalle **eDP** interne (jusqu'à 1600p) | Balayage du framebuffer vers l'écran |

Sur Windows, l'accélération et l'affichage vivent dans **un seul miniport
WDDM 3.0** (`DxgkDdi*`). On les développe en deux blocs pour pouvoir les
amener séparément, puis on les fusionne :

```
drivers/
  README.md            index des blocs graphiques
  gpu-mali/            bloc GPU — Mali-G57 MC2, miniport WDDM 3.0
    docs.md            fiche du bloc
    hardware.md        registres, horloges, alimentations, IRQ (avec sources)
    wddm/              gpu_mali.c/.inf/.vcxproj/.sln — le miniport
  display/             bloc affichage — contrôleur MT8189 + eDP
    docs.md            fiche du bloc
    hardware.md        pipeline DISP, timings eDP (avec sources)
    kmdf/              display.c/.inf/.vcxproj/.sln — pilote KMDF
docs/
  roadmap.md           feuille de route graphique (framebuffer → accélération)
tools/
  sign-driver.ps1      certificat de test + signature des .sys/.cat
.github/workflows/
  wdk-build.yml        compilation WDK ARM64 + analyse
```

## Stratégie de bring-up

1. **Affichage d'abord** (`drivers/display`) : mapper le contrôleur MT8189,
   programmer le pipeline OVL/RDMA et la dalle eDP, afficher un framebuffer
   linéaire. C'est le chemin « display-only » de WDDM.
2. **GPU ensuite** (`drivers/gpu-mali`) : miniport WDDM complet, gestion de
   la mémoire d'allocation, puis soumission de travaux au Job Manager du
   Mali-G57 (chaînes de commandes Bifrost) pour l'accélération réelle.
3. **Fusion** : un seul miniport WDDM pilote le GPU et le contrôleur
   d'affichage, comme l'exige le modèle Windows.

Voir `docs/roadmap.md` pour le détail, étape par étape.

## Références (sources épinglées)

- Noyau Linux (ChromiumOS 6.6) : `drivers/gpu/drm/panfrost` (Panfrost prend
  en charge le Mali-G57), `drivers/gpu/drm/mediatek` (contrôleur d'affichage),
  `arch/arm64/boot/dts/mediatek/mt8189*` (adresses, horloges, IRQ).
- Compatible GPU : `mediatek,mt8189-mali` ; horloge GPU : `clk-mt8189-mfg`
  (gate `CLK_MFG_BG3D`, domaine `mt8189-mfgcfg`).
- Documentation WDK : modèle WDDM 3.0, fonctions `DxgkDdi*` (`dxgk.h`).

Chaque valeur matérielle dans les `hardware.md` cite sa source. Les adresses
de registres doivent être confirmées dans les tables ACPI (DSDT) de la
machine réelle avant la première exécution.
