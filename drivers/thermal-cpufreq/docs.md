# 11. Température et fréquence CPU

## 1. Windows fournit-il déjà quelque chose ?

| Piste | Verdict | Pourquoi |
|---|---|---|
| Gestion de fréquence | **Oui, en grande partie** | Sous Windows ARM64, les états de performance viennent d'ACPI (`_PSS`, `_CST`, `_PSD`) et de `PSCI` (`CPU_SUSPEND`). Aucun pilote tiers n'est nécessaire **si** ces tables existent. Sur le CM1406, elles n'existent pas : c'est le firmware qui manque, pas le pilote. |
| Capteurs de température | Cadre inbox (`msrpc`/`WMI` selon la plateforme), pilote de capteur à écrire | Windows attend des capteurs décrits en ACPI (`THERM`/`_TMP`) ou un pilote `Sensor` fournissant des données au sous-système thermique. |
| Protection thermique d'urgence | Matérielle | Le SoC se bride seul ; Windows n'a pas besoin d'être présent pour cela. |

## 2. Le matériel, tel que nos sources le décrivent

| Élément | Valeur | Source |
|---|---|---|
| Contrôleur thermique | LVTS (*Low Voltage Thermal Sensor*) MediaTek | LM `drivers/thermal/mediatek/lvts_thermal.c` |
| Compatible Linux | `mediatek,mt8195-lvts-ap`, `mediatek,mt8195-lvts-mcu` — **`mt8189` n'apparaît pas** dans la liste relevée : **à vérifier** dans Linux-next/permux | LM |
| Zones thermiques du CM1406 | **18** : `cpu-big0..3`, `cpu-little0..7`, `soc0..2`, `apu`, `gpu0..1`, interrogation toutes les 2 s | P1 |
| Bases LVTS (AP et MCU) | **à vérifier** : absentes de nos sources | — |
| Interruptions LVTS | **à vérifier** | — |
| Capacité des cœurs (ordonnanceur) | cœurs « petits » à `358` au lieu de `282` : la valeur du dtsi générique déplace le travail trop tôt vers les gros cœurs | P1 |
| Domaines d'alimentation | `scpsys@1c001000` (+ `spm`) | **à vérifier** : ni `1c001000` ni `MT8189_POWER_DOMAIN_SSUSB` n'apparaissent dans le fichier U1 épinglé (revérifié le 2026-12-27, AUDIT.md A-03) |

## 3. Registres

Carte partielle mais réelle (LM `lvts_thermal.c`) :

| Offset / constante | Nom | Rôle |
|---|---|---|
| `0x0` | `LVTS_HW_FILTER` | filtrage matériel |
| `0x300` | `LVTS_CALSCALE_CONF` | échelle de calibration |
| `0x13121110` | `LVTS_TSSEL_CONF` | **valeur de configuration**, pas une adresse : sélection des capteurs |
| `0x0009001F`, `0x001203E0`, `0x00247C00`, `0x1FC00000` | `LVTS_INT_SENSOR0..3` | masques d'interruption par capteur |

L'ordre d'initialisation (calibration, `lvts_ctrl_data` par capteur) est dans le
même fichier ; la calibration elle-même vient de l'usine (NVMEM/efuse), donc
**`à vérifier`** : sans les valeurs de calibration du CM1406, une température
lue serait fausse.

## 4. Dépendances

Horloges (bloc 3), broches (bloc 4), NVMEM/efuse pour la calibration.

## 5. Verdict

**Pas de code.** La fréquence CPU ne demande aucun pilote Windows (ACPI/PSCI) ;
la température demande la calibration propre à la machine, qui n'est dans aucune
de nos sources. Ce qui manque, précisément :

1. les bases et IRQ du LVTS du MT8189 ;
2. les valeurs de calibration (efuse) et la formule de conversion ;
3. une description ACPI (`THERM`) pour que Windows sache qu'un capteur existe.
