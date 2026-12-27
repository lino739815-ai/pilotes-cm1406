# Le contrat `sdport`, lu dans le WDK : trois réponses

Ce document répond à trois questions sur le contrat d'un miniport `sdport`,
à partir de l'en-tête **`sdport.h` du WDK 10.0.26100.0** (22 495 octets) et de
l'exemple officiel `sd/miniport/sdhc`.

**L'en-tête n'est pas dans ce dépôt.** Il n'est pas distribuable : ce qui est
écrit ici est un résumé, avec mes mots, des noms et des règles nécessaires pour
écrire un pilote. Pour refaire la lecture soi-même sur une machine qui a le
WDK : `tools/probe-sdport.ps1` (voir § 5).

## 0. Comment la lecture a été faite

L'en-tête n'est pas public sur GitHub (vérifié : absent aussi du miroir
`tpn/winsdk-10`). Il a donc été lu **dans la CI**, sur un runner `windows-2022`
qui a le WDK installé :

- workflow `.github/workflows/wdk-probe.yml` (déclenchement manuel) ;
- outil `tools/probe-sdport.ps1`, qui trouve `sdport.h` sous
  `C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0\km\`, lit les
  structures et les types, et écrit un résumé ;
- le résumé a été récupéré par un commentaire d'issue (les artefacts ne sont pas
  téléchargeables depuis cet environnement), puis le commentaire a été supprimé.

Résultat : l'en-tête contient **25 blocs `typedef`** et 30 typedefs de pointeurs
de fonction. Le contrat tient en 4 structures et 16 callbacks.

## 1. Un miniport peut-il n'annoncer que le PIO ?

**Oui. Le contrat prévoit explicitement ce cas.**

Trois pièces, toutes dans `SDPORT_CAPABILITIES` :

| Élément | Ce que c'est |
|---|---|
| `Supported.ScatterGatherDma` | une capacité **séparée** : le miniport la met à 1 seulement s'il fait du DMA à liste éparpillée |
| `Flags.UsePioForRead`, `Flags.UsePioForWrite` | deux drapeaux qui disent au port d'utiliser le PIO pour les transferts de données |
| `PioTransferMaxThreshold` | le seuil, en octets, qui décide **quand** le port emploie le PIO |

Le commentaire de l'en-tête sur ces deux drapeaux dit qu'ils « ne servent que
pour les transferts de données qui atteignent `PioTransferMaxThreshold` ».
Autrement dit, le port compare la taille du transfert au seuil, et choisit PIO
ou DMA en conséquence. Un miniport qui n'implémente **que** le PIO annonce donc :

- `Flags.UsePioForRead = 1`, `Flags.UsePioForWrite = 1` ;
- `PioTransferMaxThreshold` à la profondeur de son FIFO, **128 octets** pour le
  MSDC (cf. `hardware.md` § 3) ;
- `Supported.ScatterGatherDma = 0` ;
- et `DmaDescriptorSize = 0`, puisque aucun descripteur DMA n'existe.

Côté requête, le type `SDPORT_TRANSFER_METHOD` ne connaît que deux valeurs :
`SdTransferMethodPio` et `SdTransferMethodSgDma` — c'est le port qui la remplit
dans la commande, d'après les capacités ci-dessus.

Aucune autre capacité n'est obligatoire : `Supported` est un bitfield de 32
drapeaux dont on peut n'en activer aucun si le matériel ne sait rien faire.

## 2. Comment le miniport obtient-il ou mappe-t-il ses registres ?

**Il ne mappe rien : le port lui donne une fenêtre déjà mappée, et une seule.**

La signature du callback `Initialize` est celle-ci (résumée) : il reçoit
l'extension privée, une **adresse physique** de base, un **pointeur virtuel**
déjà mappé, une **longueur**, et un booléen « mode vidage de mémoire ».

- `VirtualBase` est donc utilisable directement : c'est par là qu'un miniport
  lit et écrit ses registres.
- `PhysicalBase` sert aux adresses physiques (descripteurs DMA, si DMA).
- `Length` borne la fenêtre.

Les helpers du port confirment ce modèle : `SdPortReadRegisterUlong`,
`SdPortReadRegisterUshort`, `SdPortReadRegisterUchar` et leurs variantes
« Buffer », plus les `SdPortWriteRegister*` symétriques, prennent tous un
**pointeur de base** en premier argument (le `VirtualBase` reçu). Ce sont des
raccourcis ; rien n'oblige à passer par eux.

**Il n'y a pas de seconde fenêtre.** J'avais laissé ouverte l'hypothèse d'un
mécanisme de mapping dans `SDPORT_CAPABILITIES` : elle est **close**. La
structure ne contient que des capacités (version de spec, tailles, seuils,
drapeaux). La structure de configuration que le port donne au miniport
(`SDPORT_PORT_CONFIG_INFO`) ne contient que l'objet périphérique, le type de bus
(ACPI ou PCI) et, pour le PCI, la configuration PCI.

Conséquence pour le MSDC, qui déclare deux fenêtres (`0x11230000` et le « top »
`0x11e70000`) : le contrat n'en fournit qu'**une**, donc un miniport doit vivre
avec la fenêtre principale — ce qui est possible, puisque le « top » ne porte
que deux registres de réglage de phase et que le même réglage se fait dans
`PAD_TUNE0` (`0xf0`) de la fenêtre principale (voir `bus-driver-choice.md` § 4.2).
Si un jour il fallait vraiment la seconde, il faudrait la mapper soi-même
(`MmMapIoSpace` depuis le miniport), ce que le contrat **ne prévoit pas** et
qu'aucun exemple ne fait.

**Une correction honnête** : le commentaire du callback `GetSlotCapabilities`
dans l'exemple du WDK parle de « fournir les informations de mapping de
registres si la plage fournie par le bus ne suffit pas ». L'en-tête publié ne
contient rien de tel : le commentaire de l'exemple est trompeur (ou date d'une
version antérieure). C'est l'en-tête qui fait foi.

## 3. Quels champs de `SDPORT_CAPABILITIES` faut-il remplir ?

La structure, telle que l'en-tête la déclare, et ce que le squelette y met
aujourd'hui (il n'annonce **rien**, volontairement) :

| Champ | Rôle | Squelette | Ce qu'un vrai miniport mettra |
|---|---|---|---|
| `SpecVersion` | version de la spécification SD supportée (octet bas) | 0 | à vérifier sur le silicium |
| `MaximumOutstandingRequests` | nombre de requêtes simultanées que le miniport peut suivre | 1 | 1 pour commencer (le MSDC n'a pas de file) |
| `MaximumBlockSize` | taille de bloc maximale acceptée | 512 | 512 (eMMC) |
| `MaximumBlockCount` | nombre de blocs maximal par transfert | 0 | la limite du contrôleur, à vérifier |
| `BaseClockFrequencyKhz` | horloge de base du contrôleur | 0 | la valeur réelle de `CLK_TOP_MSDC50_0_SEL`, **à vérifier** |
| `TuningTimerCountInSeconds` | délai accordé pour le tuning | 0 | 0 tant que le tuning n'est pas implémenté |
| `DmaDescriptorSize` | taille d'un descripteur DMA du miniport | 0 | celle des descripteurs GPD/BD du MSDC |
| `AlignmentRequirement` | alignement exigé pour les tampons DMA | 0 | à vérifier |
| `PioTransferMaxThreshold` | seuil au-delà duquel le port préfère le DMA | 0 | 128 (profondeur du FIFO) |
| `Supported` (32 drapeaux) | ce que le matériel sait faire | tout à 0 | `BusWidth8Bit`, `HighSpeed`, éventuellement `SignalingVoltage18V`, `HS200`… |
| `Flags.UsePioForRead` / `UsePioForWrite` | autoriser le PIO | 0 / 0 | 1 / 1 pour une première version PIO |

Les 32 drapeaux de `Supported` couvrent : DMA éparpillé, adressage 64 bits,
largeur 8 bits, high speed, signalisation 1,8 V, SDR50, DDR50, SDR104, HS200,
HS400, les quatre types de pilote (A à D), `TuningForSDR50`, le tuning logiciel,
les auto-commandes CMD12 et CMD23, les tensions 1,8 / 3,0 / 3,3 V, quatre
limites de courant, et la sauvegarde de contexte.

**Ce que le squelette annonce : rien.** Conséquence assumée : le port n'aura
aucune raison de lui confier une seule commande, et le périphérique ne
fonctionnera pas. C'est écrit dans le fichier, dans l'INF et dans `STATUS.md`.

## 4. Le reste du contrat, en trois lignes

- `DriverEntry` remplit `SDPORT_INITIALIZATION_DATA` (**16 callbacks**,
  `PrivateExtensionSize`, `CrashdumpSupported`) et appelle `SdPortInitialize` ;
- une requête (`SDPORT_REQUEST`) porte un type (commande sans transfert, avec
  transfert, ou « démarrer le transfert »), une **commande** (index, argument,
  type de réponse, type et méthode de transfert, taille de bloc, nombre de
  blocs, tampon, adresse physique ou liste éparpillée), un masque
  `RequiredEvents` et un `Status` ;
- c'est le **DPC** qui termine : `SdPortCompleteRequest(Request, Status)`, après
  comparaison entre les événements reçus et `Request->RequiredEvents`.

## 5. Ce qui reste à vérifier

État au 2026-12-26 : le squelette compile (ARM64, WDK 10.0.26100.0, workflow
`sdport miniport skeleton`), et son unique test est un test de compilation —
il n'a jamais été chargé sur la machine.

1. **La valeur attendue de `SpecVersion`** par `sdport.sys` pour ce contrôleur.
2. **Ce que fait le port quand un miniport n'annonce aucune capacité** :
   échec propre du démarrage, ou boucle d'erreurs ? Nous ne le saurons qu'en
   chargeant le squelette — ce qui n'a jamais été fait.
3. **La signature WHQL** éventuellement exigée pour un miniport tiers. Un fait
   nouveau, appris en compilant le squelette : `ApiValidator` refuse
   `sdport.sys!SdPortInitialize` (« unsupported API call ») parce que cette DDI
   ne figure **pas** dans `UniversalDDIs\arm64\UniversalDDIs.xml`. Un miniport
   `sdport` n'est donc **pas un pilote Universel** — ce n'est pas un défaut du
   squelette, c'est le contrat lui-même. Conséquence pratique : la validation
   ApiValidator est désactivée dans le projet, avec cette justification écrite
   dans le `.vcxproj`, et la question de la signature reste ouverte (un pilote
   non-Universel se signe, mais pas par la voie « Universal »).

## 6. Reproduire la lecture

```
# sur une machine avec le WDK, ou via le workflow .github/workflows/wdk-probe.yml
./tools/probe-sdport.ps1 -OutputFile sdport-summary.txt
```

Le script écrit les structures, les énumérations, les typedefs de pointeurs de
fonction et les prototypes des helpers du port. Il ne copie rien dans le dépôt :
c'est un fichier de travail, à jeter après lecture.
