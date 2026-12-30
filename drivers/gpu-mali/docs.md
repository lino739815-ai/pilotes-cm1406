# gpu-mali — GPU ARM Mali-G57 MC2 (MT8189)

Le GPU intégré du Kompanio 540 (MT8189) : un **ARM Mali-G57 MC2**,
architecture **Bifrost**, 2 cœurs de shader, 390–1100 MHz, ID produit
`0x9093`.

## Windows fournit-il déjà un pilote ?

Non. Windows 11 ARM64 ne contient aucun pilote pour le Mali-G57. Il faut
un **miniport WDDM 3.0** (`DxgkDdi*`) écrit pour ce GPU. C'est le travail
de ce bloc.

## Verdict

- Le miniport est la seule voie vers l'accélération graphique.
- Le chemin « display-only » (`DxgkDdiPresentDisplayOnly`) permet d'afficher
  un framebuffer **avant** que l'accélération ne fonctionne : c'est la
  première étape utile.
- L'accélération (soumission de travaux au Job Manager Bifrost) est
  l'étape finale, guidée par Panfrost côté Linux.

## Contenu

| Fichier | Rôle |
|---|---|
| `hardware.md` | Registres, horloge, alimentation, IRQ — avec sources |
| `wddm/gpu_mali.c` | Miniport WDDM 3.0 (KMDF) : énumération + display-only, accélération en stub |
| `wddm/gpu_mali.inf` | Paquet d'installation |
| `wddm/gpu_mali.vcxproj`, `wddm/gpu_mali.sln` | Projet Visual Studio 2022 + WDK, ARM64 |

## Références

- Panfrost (Linux, open source, supporte le G57) :
  `drivers/gpu/drm/panfrost` — séquence d'init, registres JOB.
- Compatible : `mediatek,mt8189-mali` ; horloge : `clk-mt8189-mfg`
  (gate `CLK_MFG_BG3D`, domaine `mt8189-mfgcfg`).
- Documentation WDK : modèle WDDM 3.0, `dxgk.h`.
