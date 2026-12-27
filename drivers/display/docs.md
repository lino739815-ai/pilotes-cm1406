# 8. Écran, rétroéclairage, HDMI

## 1. Windows fournit-il déjà quelque chose ?

| Piste | Verdict | Pourquoi |
|---|---|---|
| `BasicDisplay.sys` / `BasicRender.sys` (inbox) | **Oui, un secours** | Windows affiche un écran minimal sans pilote GPU. Cela ne pilote pas le DSI MediaTek : c'est un affichage logiciel, lent, sans accélération. |
| Pilote d'affichage MediaTek pour Windows | Inconnu, **à vérifier** | Il en existe pour d'autres SoC MediaTek ; rien de public pour le MT8189. |
| Rétroéclairage | Cadre inbox (`monitor.sys`, classe `Display`), pilote à écrire | Windows attend une interface de contrôle de luminosité (`_BCM`/`_BQC` en ACPI, ou un pilote de classe moniteur). |
| HDMI | Non | Le pont HDMI est un composant externe, voir § 2. |

## 2. Le matériel, tel que nos sources le décrivent

| Élément | Base | Source |
|---|---|---|
| `mmsys` (config multimédia) | `0x14000000` | **à vérifier** : absente du fichier U1 épinglé (AUDIT.md A-04) |
| `mutex0` | `0x14001000` | **à vérifier** : absente du fichier U1 épinglé (AUDIT.md A-04) |
| `disp_ovl0_4l` / `disp_ovl1_4l` (mélangeurs) | `0x14002000` / `0x14003000` | **à vérifier** : absente du fichier U1 épinglé (AUDIT.md A-04) |
| `disp_rdma0` / `disp_rdma1` | `0x14006000` / `0x14007000` | **à vérifier** : absente du fichier U1 épinglé (AUDIT.md A-04) |
| `dsi0` | `0x14016000` | **à vérifier** : absente du fichier U1 épinglé (AUDIT.md A-04) |
| `disp_dvo0` | `0x14017000` | **à vérifier** : absente du fichier U1 épinglé (AUDIT.md A-04) |
| `mipi_tx_config0` (PHY DSI) | `0x11b40000` | **à vérifier** : absente du fichier U1 épinglé (AUDIT.md A-04) |
| `disp_pwm0` / `disp_pwm1` (rétroéclairage) | `0x1100e000` / `0x1100f000` | **à vérifier** : absente du fichier U1 épinglé (AUDIT.md A-04) |
| `edp_tx` | `0x11b72000` | **à vérifier** : absente du fichier U1 épinglé (AUDIT.md A-04) |
| `edp_phy` | `0x11e10000` | **à vérifier** : absente du fichier U1 épinglé (AUDIT.md A-04) |
| `smi_larb0` / `smi_larb1` (IOMMU locaux) | `0x1401c000` / `0x1401d000` | **à vérifier** : absente du fichier U1 épinglé (AUDIT.md A-04) |
| `smi_disp_common` | `0x1e801000` | **à vérifier** : absente du fichier U1 épinglé (AUDIT.md A-04) |
| Pont HDMI externe | `ite-it61620`, alimenté par `mt6359_vpa_buck_reg` à 1,0 V | P1, P2 |
| Sortie USB-C DisplayPort | `dp_tx`, réglages PHY par défaut sur le CM1406 | P1 |
| Interruptions (dsi0, ovl, rdma, dpi) | **à vérifier** : absentes de nos sources | — |

**Correction du 2026-12-27 (audit).** Ces adresses étaient attribuées à **U1**,
le `mt8189.dtsi` de U-Boot épinglé dans ce dépôt. Vérification faite : ce
fichier ne contient **aucun** nœud `mmsys`, `mutex`, `ovl`, `rdma`, `dsi`, `dpm`,
`edp`, `smi` ou `pwm` — les seules adresses de la zone multimédia qu'il porte
sont `clock-controller@14000000` et `mminfra@1e800000`. Les valeurs ci-dessus
sont donc **non attribuées** : elles ne sont pas démenties, elles n'ont pas de
source nommée dans ce dépôt. À retrouver (device tree de plateforme MediaTek)
avant tout usage. Les 11 fenêtres concernées : `mutex0`, `ovl0/1`, `rdma0/1`,
`dsi0`, `dvo0`, `mipi_tx_config0`, `disp_pwm0/1`, `edp_tx`, `edp_phy`,
`smi_larb0/1`, `smi_disp_common`.

## 3. Registres

Aucun registre de `mmsys`, `dsi0` ou `ovl` n'est documenté dans nos sources. LM
`drivers/gpu/drm/mediatek/` contient ces cartes (mtk_drm_ddp, mtk_dsi,
mtk_dpi…), en GPL : lecture seule. Ce qui est connu et suffisant pour cadrer le
travail :

- le chemin d'affichage est `ovl → rdma → dsi0` (écran interne) et
  `ovl → rdma → dpi/dvo` (sortie externe), avec des blocs « mutex » qui
  arbitrent l'accès entre les deux ;
- le rétroéclairage passe par un **PWM** interne (`disp_pwm0`), donc par une
  broche de la région « base » du pinctrl (bloc 4) — le numéro de broche est
  **à vérifier** ;
- le pont HDMI `it61620` est un périphérique I2C (bloc 6) en plus d'être un
  pont vidéo : sans bus I2C décrit, pas de HDMI.

## 4. Dépendances

Horloges (bloc 3), broches (bloc 4), PMIC pour la tension du pont HDMI (bloc 5),
I2C pour ce pont (bloc 6), IOMMU/SMI pour le DMA des mélangeurs (bloc 12).

## 5. Verdict

**Pas de code.** Un pilote d'affichage Windows n'est pas un petit pilote : c'est
un pilote de miniport `WDDM` (au minimum ~10 000 lignes pour un chemin simple),
et il suppose un GPU fonctionnel (bloc 14). Ce qui manque avant d'y penser :

1. la carte des registres `mmsys`/`dsi0` (documentation MediaTek, non publique) ;
2. les paramètres du panneau (résolution, timings, séquence d'initialisation),
   souvent dans le firmware du panneau et **absents** de nos sources ;
3. l'IRQ de `dsi0`.

Le rétroéclairage, lui, est un candidat réaliste **plus tard** : une interface
ACPI `_BCM` bien décrite suffit, sans pilote.
