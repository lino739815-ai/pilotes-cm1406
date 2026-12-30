# drivers/ — index des blocs graphiques

Deux blocs, et seulement deux. Tout ce qui est graphique est ici.

| Bloc | Dossier | Matériel | État |
|---|---|---|---|
| GPU | [`gpu-mali/`](gpu-mali/docs.md) | ARM Mali-G57 MC2 (Bifrost) | Squelette WDDM 3.0 : énumération + chemin display-only. Accélération à venir. |
| Affichage | [`display/`](display/docs.md) | Contrôleur MT8189 (DISP_OVL/RDMA) + eDP | Squelette KMDF : mapping des registres, pipeline à programmer. |

## Convention

Un dossier par bloc. Dans chaque dossier :

- `docs.md` — la fiche : Windows fournit-il déjà quelque chose ? verdict ?
- `hardware.md` — adresses, IRQ, horloges, alimentations, **avec la source
  de chaque valeur**.
- le code du pilote (`.c`, `.inf`, `.vcxproj`, `.sln`) dans un sous-dossier
  nommé d'après le modèle (ici `wddm/` et `kmdf/`).

Rien d'autre à la racine de `drivers/`.
