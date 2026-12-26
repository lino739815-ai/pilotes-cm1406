# 7. EC ChromeOS (clavier, batterie, charge)

Le *embedded controller* est la pièce la plus spécifique d'un Chromebook : un
microcontrôleur séparé qui tient le clavier, la batterie, la charge, la
température de surface, l'ouverture du capot et la mise sous tension.

## 1. Windows fournit-il déjà quelque chose ?

| Piste | Verdict | Pourquoi |
|---|---|---|
| `cros_ec` (Linux) | Non transposable | C'est un pilote Linux (GPL), et il n'a pas d'équivalent Windows. |
| Pilote Google/ChromeOS pour Windows | **À vérifier** | Il n'existe pas publiquement à notre connaissance, mais Google a fourni des pilotes Windows pour certains appareils ; à confirmer auprès d'ASUS/Google. |
| Clavier | Peut-être, indirectement | Si le EC se présente comme un contrôleur **8042/PS2** ou comme un périphérique **HID** décrit en ACPI, les pilotes inbox `i8042prt.sys` / `hid` suffisent pour le clavier. Sur ce Chromebook, P2 dit que le EC envoie des codes ChromeOS (rangée supérieure) : il faut alors une table de correspondance, pas un pilote de transport. |
| Batterie / charge | Non | Windows attend une **batterie ACPI** (`PNP0C0A` + `_BST`/`_BTP`) ou un pilote de classe batterie. Sans description ACPI, il n'y a rien. |

## 2. Le matériel, tel que nos sources le décrivent

| Élément | Valeur | Source |
|---|---|---|
| Présence, rôle | EC ChromeOS : clavier, batterie, charge, lumière du clavier, journal de démarrage | P2 (`docs/architecture.md`, `docs/pitfalls.md`) |
| Batterie vue par Linux | `sbs-battery@f` sur `i2c_tunnel` (bus tunnelé vers le EC) | P1 |
| Capacité de la batterie | 78 Wh | P2 (`docs/power.md`) |
| Charge limitée | réglable par le logiciel (`permux battery limit 80`) | P2 |
| Réveil Bluetooth | broche 145 | P2 |
| Adresse du EC, IRQ du EC | **à vérifier** : absents de nos sources (ils sont dans `mt8189-quigon*.dtsi`, non publié) | — |
| Interface hôte (LPC, eSPI, I2C) | **à vérifier** | — |

C'est le bloc où nos sources sont les plus pauvres : nous savons **ce que** le EC
fait, pas **comment** on lui parle.

## 3. Registres

Aucun registre du EC n'est documenté dans nos sources. Ce que Linux utilise
(LM `drivers/platform/chrome/cros_ec*.c`) est un **protocole de messages** :
une commande (16 bits), une version de protocole, des paramètres, une réponse,
et un mécanisme de porte-bonheur (`cros_ec_cmd_xfer`). Les commandes utiles
existent publiquement (spécification ChromeOS EC), mais leur transport pour le
MT8189 (registres du contrôleur côté SoC **et** côté EC) est **à vérifier**.

## 4. Dépendances

I2C (bloc 6) pour le tunnel batterie, broches (bloc 4) pour l'IRQ du EC, et
l'inverse : le EC conditionne la mise sous tension, donc tous les autres blocs.

## 5. Verdict

**Pas de code.** C'est le bloc où un squelette serait le plus dangereux : sans
l'interface exacte, un pilote qui « parle » au EC au hasard peut couper
l'alimentation ou bloquer le clavier. Ce qui manque, dans l'ordre :

1. l'interface hôte SoC ↔ EC (type, adresse, IRQ) ;
2. la version du protocole EC et la liste des commandes que ce firmware accepte ;
3. la description ACPI d'une batterie (`_BST`, `_BTP`, `_BIX`) — que le firmware
   du CM1406 ne fournit pas aujourd'hui.

À noter pour la suite : c'est le bloc qui décidera si Windows peut **voir la
batterie** et donc s'éteindre proprement. Il passe avant l'écran dans l'ordre
logique d'un vrai portage, même si l'ordre demandé le place ici.
