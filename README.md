# pilotes-cm1406 — Pilotes graphiques

Pilotes Windows 11 ARM64 pour l'ASUS Chromebook CM1406 (Google *tarkin*,
MediaTek Kompanio 540 / **MT8189**), **uniquement pour le graphique** :
accélération GPU et affichage.

> On repart de zéro. Ce dépôt ne contient **que** les pilotes graphiques.
> Tout le reste (eMMC, USB, audio, réseau…) est hors sujet ici.

## Matériel graphique du CM1406

| Bloc | Matériel | Rôle |
|---|---|---|
| **GPU** | ARM **Mali-G57 MC2** (Valhall « JM », 2 cœurs, 390–1100 MHz, ID `0x9093`, `0x13000000`, MMU AArch64-4K) | Rendu / accélération 2D-3D |
| **Affichage** | DDP MT8189 : `OVL0 → RDMA0 → COMP_CB4 → DVO0` + **eDP TX** (`0x11b70000`), dalle 14" 1920×1200 | Balayage du framebuffer |
| **Backlight** | `disp_pwm0` `0x1100e000` + GPIO 13/25 | Éclairement |

## Architecture des pilotes

```
drivers/
  gpu-mali/wddm/      MINIPORT WDDM complet (gpu_mali.sys)
                      - mali_hw.c       : mfgcfg, reset, IRQ, Job Manager Valhall
                      - mali_pt.c       : MMU GPU AArch64 4K (AS0)
                      - mali_display.c  : scanout OVL0/RDMA0/DVO0 (valeurs mmsys réelles)
                      - gpu_mali.c      : table DDI complète, allocations, VidPN
  display/kmdf/       DIAGNOSTIQUE DDP (display.sys, GUID_DEVINTERFACE_CM1406_DISPLAY)
  monitor/backlight/  BACKLIGHT eDP (backlight.sys, disp_pwm0)
  mesa-umd/           CONTRAT UMD/ICD (Mesa panvk/panfrost -> DxgkDdiEscape)
docs/                 hardware.md par bloc (registres réels), roadmap.md
tools/                dsdt-dump.ps1 (relever le DSDT), sign-driver.ps1
.github/workflows/    build WDK ARM64 des 3 pilotes
```

## ⚠️ État réel (à jour)

Le code est **contrôlé syntaxiquement mais jamais compilé au sens WDK ni
exécuté** (pas de machine ARM64 Windows ici) :

- `tools/check-syntax.sh` fait passer les **6 fichiers C** sous `gcc
  -Wall -Wextra` contre des stubs d'en-têtes fidèles aux layouts MS réels
  (`tools/gcc-stubs/`) — 0 erreur, 0 warning. L'audit a déjà corrigé 2 vrais
  bugs : extraction du champ produit de `GPU_ID` (produit = bits [31:16],
  pas [15:0]) et type de retour de `DxgkDdiResetDevice` (VOID, pas NTSTATUS) ;
  toutes les signatures DDI de la table (48 champs) ont été confrontées aux
  en-têtes de référence (ReactOS + Microsoft Learn).
- Reste indéterminé jusqu'au premier vrai build WDK : disponibilité exacte
  des membres selon la version du WDK (vérifiée sur les en-têtes SDK 16299),
  alignements MSVC vs gcc, et la liaison.

- **Affichage** : le miniport programme le vrai chemin `OVL0→RDMA0→DVO0`
  (routing mmsys + mutex + registres relevés dans le DTS). Le lien eDP et
  TVDPLL2 sont laissés à l'UEFI GOP — c'est la clé pour voir le bureau.
- **Accélération GPU** : job submission Valhall JM + MMU GPU AArch64 4K
  réels, mais **aucun UMD D3D** : sans le port Mesa (`drivers/mesa-umd/`),
  aucune application Windows ne peut rendre.
- **Vulkan** : nécessite l'ICD du port Mesa **PanVK** (non conforme,
  expérimental) — voir `drivers/mesa-umd/README.md`.

Avant tout essai réel : relever le **DSDT** (`tools/dsdt-dump.ps1`) pour
confirmer `_HID`/`_CRS` du GPU, du display et du PWM, puis compiler et
signer (`tools/sign-driver.ps1`).

## Stratégie de bring-up

1. **Étape 1 — compilation** : WDK ARM64, signature de test.
2. **Étape 2 — affichage** : bureau Windows sur l'eDP via le miniport
   (framebuffer physique contigu, mode natif 1920×1200 hérité du GOP).
3. **Étape 3 — rendu** : port Mesa winsys (`pan_kmod` → escapes), UMD
   D3D/Zink, jobs Valhall réels via `DxgkDdiSubmitCommand`.
4. **Étape 4 — Vulkan** : ICD PanVK (dernier, expérimental).

Voir `docs/roadmap.md` pour le détail, étape par étape.

## Références (sources épinglées)

- Noyau Linux : `drivers/gpu/drm/panfrost` (Valhall JM), `drivers/gpu/drm/mediatek`,
  `drivers/pwm/pwm-mtk-disp.c` ; DTS quigon/tarkin (mainline patches) du dépôt
  `lino739815-ai/postmarketOS-sur-Google-Tarkin-CM1406-MT8189`.
- Compatible GPU : `mediatek,mt8189-mali` (`arm,mali-valhall-jm`) ; gate
  `CLK_MFG_BG3D` dans `mt8189-mfgcfg` (runtime PM obligatoire).
- Projets de référence WDDM sur Mali : `D-Ogi/mali-wddm` (Magi),
  `notime2d8/wddm-mali-g52`.

Chaque valeur matérielle dans les `hardware.md` cite sa source. Les IDs ACPI
du DSDT de la machine réelle restent à confirmer avant la première exécution.
