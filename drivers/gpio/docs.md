# 4. GPIO et broches (pinctrl)

## 1. Windows fournit-il déjà quelque chose ?

| Piste | Verdict | Pourquoi |
|---|---|---|
| `GpioClx` (inbox) | **Cadre, pas pilote** | `GpioClx` fournit le modèle d'un contrôleur GPIO à un pilote de contrôleur ; il ne connaît aucun registre MediaTek. |
| Pilote de contrôleur MediaTek pour Windows | Non | Aucune trace. |
| Ce que Windows exige d'un contrôleur GPIO | Que chaque broche utilisée par un autre périphérique soit décrite en ACPI (`GpioInt`/`GpioIo` + `_AEI`), sinon elle n'est adressable par personne. |

## 2. Le matériel, tel que nos sources le décrivent

| Élément | Valeur | Source |
|---|---|---|
| Base principale | `0x10005000`, `0x1000` | U1 |
| Autres régions déclarées | `0x11b50000`, `0x11c50000`, `0x11c60000`, `0x11d20000`, `0x11d30000`, `0x11d40000`, `0x11e20000`, `0x11e30000`, `0x11f20000`, `0x11ce0000`, `0x11de0000`, `0x11e60000`, `0x1c01e000`, `0x11f00000` (chacune `0x1000`) | U1 |
| Noms de ces régions | `base`, `lm`, `rb0`, `rb1`, `bm0`, `bm1`, `bm2`, `lt0`, `lt1`, `rt`, `eint0`, `eint1`, `eint2`, `eint3`, `eint4` | U1 |
| Nombre de broches | 182 (`gpio-ranges = <&pio 0 0 182>`) | U1 |
| Interruption (contrôleur) | `GIC_SPI 239` haut niveau (GSI 271 **déduite**) | U1 |
| EINT | 3 ports, 210 interruptions applicatives, anti-rebond 32 pas | LM `drivers/pinctrl/mediatek/pinctrl-mt8189.c` |

**Contradiction à noter** : le DT (U1) déclare **15** régions et 15 noms, alors
que LM `pinctrl-mt8189.c` ne connaît que **10** noms de base (`base`, `bm0`,
`bm1`, `bm2`, `lm`, `lt0`, `lt1`, `rb0`, `rb1`, `rt`) et laisse le noyau
retrouver `eint0`…`eint4` autrement. L'un des deux n'est pas à jour pour le
MT8189 : **à vérifier**.

Broches utiles déjà relevées (source P1, via `drivers/emmc/hardware.md`) : CLK 162, CMD 161,
DAT0-7 166/165/164/163/159/158/157/156, RSTB 160, DSL 167. Autres broches
citées par P1 : 4 (IRQ du codec audio), 30 (`cbj-sleeve`), 145 (réveil
Bluetooth), 184/188/193/203/207 (réveil USB, source U1).

## 3. Registres

Les offsets par fonction (mode, pull, drive, EINT) ne sont **pas** dans nos
sources : ils sont dans LM `pinctrl-mtk-common-v2.c` et `pinctrl-mt8189.c`, sous
forme de tables et de fonctions GPL. Ce qui est public et sûr :

- chaque broche a un registre de mode dans la région « base », sur le schéma
  historique MediaTek (4 broches par registre 32 bits, 4 bits par broche) —
  **à vérifier** pour le MT8189, ce schéma a changé sur certains SoC ;
- les registres EINT (masque, sens, statut, anti-rebond) sont dans les régions
  `eint0`…`eint4`.

## 4. Dépendances

Horloges (bloc 3), et l'inverse : presque tous les autres blocs ont besoin de
broches (réveil USB, IRQ du codec, carte SD, écran).

## 5. Verdict

**Pas de code.** Un pilote `GpioClx` dont on ne connaît pas les offsets de
registre par fonction serait un squelette vide de sens, et sans description ACPI
aucun consommateur ne pourrait l'utiliser. Ce qui manque, précisément :

1. les offsets de registre mode/pull/drive pour le MT8189 (documentation
   MediaTek ou relevé sur la machine) ;
2. le tableau broche → fonction utilisé par le firmware, pour savoir quelles
   broches sont déjà configurées avant Windows ;
3. une description ACPI des broches consommées.
