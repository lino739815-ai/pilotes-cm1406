# display — Contrôleur d'affichage MT8189 (DDP) + dalle eDP

Chemin d'affichage interne du CM1406 : le moteur **DDP** (Display Data Path)
du MT8189 alimente une dalle **eDP** (avec rétroéclairage piloté par le
contrôleur EC/PWM).

Chaîne du noyau Linux (ChromiumOS 6.6 / série mainline MT8189) :

```
framebuffer → DISP_OVL0 → DISP_RDMA0 → COMP0_OUT_CB4 → eDP → dalle interne
```

(chemin secondaire `ext` : `OVL1 → RDMA1 → COMP0_OUT_CB5`).

## Windows fournit-il déjà un pilote ?

Non. Windows 11 ARM64 ne connaît ni le DDP MediaTek ni l'eDP du MT8189.
Sur Windows, l'affichage est la responsabilité du **miniport WDDM** : il
n'existe pas de « pilote d'affichage » KMDF indépendant qui puisse
alimenter le bureau Windows.

## Verdict

Ce dossier contient le pilote de base du contrôleur d'affichage, à faire
évoluer puis à **intégrer dans le miniport WDDM** (`drivers/gpu-mali/wddm`)
pour former un seul pilote graphique. À court terme, il sert à valider
le balayage d'un framebuffer de test (étape 2 de la feuille de route).

## Contenu

| Fichier | Rôle |
|---|---|
| `hardware.md` | Pipeline DDP, eDP, horloges, alimentations — avec sources |
| `kmdf/display.c` | Pilote KMDF : mapping des registres DDP, initialisation à compléter |
| `kmdf/display.inf` | Paquet d'installation |
| `kmdf/display.vcxproj`, `kmdf/display.sln` | Projet Visual Studio 2022 + WDK, ARM64 |

## Références

- `drivers/gpu/drm/mediatek/` : `mtk_drm_drv.c` (chemins `mt8189_mtk_ddp_main`
  et `mt8189_mtk_ddp_ext`), `mtk_disp_ovl.c`, `mtk_disp_rdma.c`, `mtk_drm_ddp.c`.
- `coreboot/src/soc/mediatek/mt8189/mtcmos.c` : alimentation du sous-système
  d'affichage (`mtcmos_display_power_on`).
- `coreboot/src/soc/mediatek/common/display.c` : paramètres du panneau.
