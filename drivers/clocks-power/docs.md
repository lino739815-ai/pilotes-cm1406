# 3. Horloges et alimentations

## 1. Windows fournit-il déjà quelque chose ?

**Non, et il n'y a rien à écrire.** Windows n'a pas d'équivalent du *Common
Clock Framework* Linux : aucun pilote Windows ne « fournit » des horloges à
d'autres pilotes par un arbre. Les fréquences sont fixées par le firmware
(coreboot/EDK2) et, pour l'économie d'énergie, par des `PowerResource` ACPI et
par des états de performance décrits par `_PSS`/`_CST`.

| Piste | Verdict |
|---|---|
| Cadre « horloges » Windows | N'existe pas. Un pilote MediaTek de type CCF n'aurait aucun consommateur. |
| Cadre « alimentations » Windows | N'existe pas non plus : les tensions sont réglées par le firmware ou par le PMIC sur ordre d'ACPI (bloc 5). |
| Ce que Windows attend réellement | Que le firmware ait déjà mis le SoC dans un état utilisable, et qu'ACPI décrive les domaines d'alimentation. |

## 2. Le matériel, tel que nos sources le décrivent

| Contrôleur | Base | Taille | Rôle | Source |
|---|---|---|---|---|
| `topckgen` | `0x10000000` | `0x1000` | sélection des parents / diviseurs de haut niveau | U1 |
| `infracfg_ao` | `0x10001000` | `0x1000` | portes d'horloge et réinitialisations de l'infrastructure | **à vérifier** : cette adresse n'apparaît **pas** dans le fichier U1 épinglé (revérifié le 2026-12-27, AUDIT.md A-02) |
| `apmixedsys` | `0x1000c000` | **à vérifier** | PLL (armpll, mainpll, mfgpll…) | U1 |
| `pericfg_ao` | `0x11036000` | `0x1000` | périphériques : MSDC, USB, I2C, SPI | U1 |
| `vlpcfg_ao` | `0x1c00c000` | **à vérifier** | domaine VLP (toujours allumé) | U1 |
| `vlpckgen` | `0x1c012000` | **à vérifier** | horloges VLP (pwrap, ulposc) | U1 |
| `mminfra_config` | `0x1e800000` | **à vérifier** | horloges du sous-système multimédia | U1 |

Les noms d'horloges cités par les autres blocs (`CLK_PERAO_MSDC0_H`,
`CLK_PERAO_SSUSBn_*`, `CLK_TOP_MSDC50_0_SEL`, `CLK_VLP_CK_PWRAP_ULPOSC_SEL`)
viennent tous de U1, et **seulement de lui**.

## 3. Registres

La carte des registres de ces contrôleurs (bit d'activation, champ de sélection)
n'est **dans aucune de nos sources** : U1 ne donne que les adresses de base, et
LM `drivers/clk/mediatek/` (231 entrées, dont un `clk-mt8189*` à vérifier) la
contient pour Linux mais sous forme de tables GPL. Recopier ces tables serait
recopier du code GPL : ce n'est pas fait. Les valeurs utiles au démarrage
seraient donc **à vérifier** une par une dans la documentation MediaTek, qui
n'est pas publique.

## 4. Dépendances

Ce bloc est en amont de **tous** les autres : sans horloges, aucun contrôleur ne
répond. C'est la première chose que le firmware doit régler.

## 5. Verdict

**Pas de pilote, et c'est le bon choix sous Windows.** Le travail utile n'est
pas du code noyau mais :

1. un état d'horloges initial correct dans le firmware, commun à Linux et à
   Windows ;
2. la description ACPI des domaines d'alimentation (`PowerResource`) pour que
   Windows puisse suspendre un bloc sans le casser.

Écrire un pilote Windows de type CCF serait une impasse : personne ne
l'appellerait.
