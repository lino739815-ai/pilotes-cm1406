# 10. Wi-Fi et Bluetooth

C'est le bloc où Windows a le plus de chances de fonctionner **sans** que nous
écrivions un pilote.

## 1. Windows fournit-il déjà quelque chose ?

| Piste | Verdict | Pourquoi |
|---|---|---|
| Module **MT7925** (Wi-Fi 7, MediaTek) | **Oui, probablement** | MediaTek distribue un pilote Windows pour le MT7925 ; le module est un M.2 standard, pas un bloc intégré au SoC. **À vérifier** : existence d'une version ARM64, et si le module du CM1406 est bien un MT7925 (P2 le nomme `mt7925e`, donc version PCIe). |
| Bluetooth | Oui, via la pile inbox | P2 dit `btusb` : le Bluetooth est donc un périphérique **USB** (bloc 2). Sous Windows, `bthport`/`BthLEEnum` + pilote radio du fabricant. Le réveil passe par la broche 145, ce qui suppose une description ACPI. |
| Chemin PCIe vers le module | Non | Le module est derrière un contrôleur PCIe MediaTek : `pcie@112f0000` (P2, scripts). Si Windows ne décrit pas ce pont, le module n'existe pas pour lui. P1 le **désactive** au premier démarrage Linux (« son probe a gelé un Lenovo ») : le pont est donc fragile. |

## 2. Le matériel, tel que nos sources le décrivent

| Élément | Valeur | Source |
|---|---|---|
| Wi-Fi | module MT7925 sur PCIe (`mt7925e`) | P2 |
| Bluetooth | USB (`btusb`), réveil broche 145 | P2 |
| Pont PCIe | `0x112f0000` (numéro de bus et IRQ **à vérifier**) | P2 (`scripts/`) |
| Emplacement | M.2 (module remplaçable) — **à vérifier** sur cette machine | P2 |
| Firmware | nécessaire (le MT7925 charge son firmware au démarrage) | usage courant MediaTek, **à vérifier** pour la version exacte |

## 3. Registres

Aucun registre du MT7925 n'est nécessaire à notre niveau : le pilote du fabricant
s'en occupe. Ce qui compte est **autour** du module : le pont PCIe (BAR, IRQ,
domaines d'alimentation) et la broche de réveil Bluetooth.

## 4. Dépendances

PCIe et USB (bloc 2), broches (bloc 4), horloges (bloc 3), et une description
ACPI du pont PCIe.

## 5. Verdict

**Pas de code, et c'est volontaire** : écrire un pilote Wi-Fi est hors de portée
d'un projet de portage, et inutile puisque MediaTek en fournit un.

Le travail utile est ailleurs, et il est documentaire :
1. identifier le module exact du CM1406 (modèle, sous-système PCI) ;
2. vérifier qu'un pilote Windows ARM64 existe pour ce module ;
3. décrire le pont PCIe et la broche de réveil en ACPI.

C'est le bloc à traiter **en premier** quand la machine démarrera Windows : sans
réseau, rien ne peut être installé.
