# Feuille de route — pilote eMMC MT8189 (MSDC0) sous Windows 11 ARM64

Les valeurs citées ici renvoient à [`hardware.md`](hardware.md) (adresses,
interruptions, horloges, alimentations, broches, avec la source de chaque
valeur) et, pour les registres, à `drivers/mmc/host/mtk-sd.c` du noyau Linux,
repère **L1** décrit dans [`docs.md`](docs.md).

## 0. Le contrat de preuve

Un build vert en CI prouve **une** chose : le compilateur et l'éditeur de liens
ont accepté le code. Il ne prouve ni le chargement, ni la correspondance avec le
périphérique, ni une lecture correcte.

Chaque étape ci-dessous a donc une **preuve exigée** : un fait observable,
daté, et recopié tel quel (sortie de log, valeur lue). Tant que la preuve n'est
pas là, l'étape est « en cours », pas « faite ».

Deuxième règle : **aucune écriture**. Ni sur l'eMMC, ni dans un registre (sauf
là où l'étape le dit explicitement), ni dans le firmware. Une écriture sur
l'eMMC de la machine de test la rend non démarrable sans le chargeur de
démarrage et une image de récupération.

## 1. Où on en est

| élément | état |
|---|---|
| `drivers/emmc/diagnostic/msdc.c` : mappe les fenêtres mémoire, journalise registres + IRQ ACPI | **compile et se lie** (CI `success`, `0 Warning(s)` en `/W4`) ; **jamais exécuté** |
| `drivers/emmc/diagnostic/msdc.inf` : identifiant matériel `ACPI\CMWN0001` | passe InfVerif et produit `msdc.cat` ; **identifiant matériel non vérifié** (docs.md §8.1) |
| projet VS KMDF ARM64 (`msdc.vcxproj`, `msdc.sln`) | construit par la CI, `KMDF 1.15`, `msdc.sys` en sortie |
| workflow CI WDK ARM64 | vert |
| `tools/sign-driver.ps1` (signature) | **exécuté en CI**, code 0 : `.sys` et `.cat` signés, artefact publié |
| `tools/inject-driver.ps1` (injection) | écrit ; seul son garde-fou « disque système » est exercé en CI. **L'injection DISM et le BCD n'ont jamais été exécutés** |
| adresses / IRQ / horloges / alimentations / broches | `hardware.md`, avec 8 points « à vérifier » |

Ce tableau est la seule chose que la CI permet d'affirmer. Tout le reste
(chargement, association au périphérique, lectures de registres, protocole MMC)
reste à prouver sur la machine.

## 2. Étape 0 — canal de preuve (à faire avant tout le reste)

Sans moyen de lire la sortie du pilote sur la machine, toutes les étapes
suivantes sont invérifiables. `DbgPrintEx` n'écrit nulle part sans débogueur.

Deux options, à trancher avec l'équipe du chargeur de démarrage :

1. **Débogage noyau** (KDNET sur USB ou Ethernet, chaîne de démarrage en mode
   debug). Le plus puissant, mais dépend du bootloader et d'un second PC.
2. **Interface de diagnostic** : le pilote expose un `IOCTL` qui renvoie la
   structure des registres lus ; un petit exécutable utilisateur l'affiche et
   l'écrit dans un fichier. Ne demande aucun second PC, et reste vrai quand le
   pilote évolue.

Recommandation : (2) pour les étapes 2 à 4, (1) en complément pour déboguer un
blocage.

**Preuve exigée :** un fichier de log contenant `memory[0]`, `memory[1]`,
`interrupt: vector=…`, et les valeurs `CFG/PS/INT/INTEN/FIFOCS/SDC_CFG/SDC_STS`,
produit sur la CM1406.

## 3. Étape 1 — initialisation à 400 kHz

Objectif : amener le contrôleur d'un état inconnu à « prêt à émettre une
commande », horloge carte à 400 kHz, largeur de bus 1 bit.

Ce que le pilote Linux fait dans cet ordre (L1 `msdc_init_hw`, l.1923-1990 et
`msdc_reset_hw`, l.786-794), à rejouer en le comprenant :

| # | Action | Registre / champ | Source (L1) |
|---|---|---|---|
| 1 | mode MMC + horloge libre (CKPDN) | `MSDC_CFG` bits `MODE` (0) et `CKPDN` (1) | l.1947, l.104-118 |
| 2 | réinitialisation du contrôleur, attente de la fin | `MSDC_CFG` bit `RST` (2) | l.786-787 |
| 3 | vidage du FIFO | `MSDC_FIFOCS` bit `CLR` (31) | l.193-194, l.789-791 |
| 4 | interruptions coupées puis acquittées | `MSDC_INTEN` = 0, écriture 1 dans `MSDC_INT` | l.1953-1955 |
| 5 | pas de détection de carte (eMMC soudée) | `MSDC_PS` `CDEN` = 0, `SDC_CFG` `INSWKUP` = 0 | l.1964-1968 |
| 6 | remise à zéro des réglages de pad (fenêtre « top » si présente) | `EMMC_TOP_CONTROL`, `EMMC_TOP_CMD`, `MSDC_IOCON` | l.1970-1977 |
| 7 | diviseur pour 400 kHz | `MSDC_CFG` `CKMOD`/`CKDIV` | l.1058-1150 |
| 8 | attente de stabilité de l'horloge | `MSDC_CFG` bit `CKSTB` (7) | l.1148 |
| 9 | délais d'expiration (réponse / données) | `SDC_CFG` `DTOC` 31:24, `WRDTOC` 14:2 | l.939-960, l.199-203 |
| 10 | largeur de bus 1 bit | `SDC_CFG` `BUSWIDTH` 17:16 = 0 | l.1689-1710 |

Blocage connu : **le diviseur ne peut pas être calculé** sans la fréquence de
`CLK_TOP_MSDC50_0_SEL` (docs.md §4, point 3 de §8). Deux façons de lever le
blocage : lire la fréquence sur la machine (pilote d'horloge, ou mesure par
`MSDC_PS`), ou partir de la valeur que le bootloader a laissée dans `CKDIV` et
vérifier empiriquement la fréquence obtenue.

Ne pas oublier : à ce stade, les broches doivent déjà être muxées en MSDC0
(docs.md §6) et les régulateurs actifs (docs.md §5), sinon tout échoue sans
message clair.

**Preuve exigée :** après ces écritures, `MSDC_CFG` lu avec `CKSTB = 1`, et un
`SDC_STS` dont `SDCBUSY` et `CMDBUSY` (bits 0 et 1, l.206-207) valent 0.

## 4. Étape 2 — identification de la carte

Séquence eMMC standard (JEDEC) ; le contrôleur ne fait qu'émettre des commandes
et rendre leurs réponses :

| # | Commande | Réponse | Ce qu'on en tire |
|---|---|---|---|
| 1 | `CMD0` (GO_IDLE_STATE) | — | carte en état idle |
| 2 | `CMD1` (SEND_OP_COND) avec OCR | R3 | la carte est prête (`bit 31` = 1) |
| 3 | `CMD2` (ALL_SEND_CID) | R2 (128 bits) | CID, et carte en état « identification » |
| 4 | `CMD3` (SET_RELATIVE_ADDR) | R1 | RCA attribué |
| 5 | `CMD9` (SEND_CSD) | R2 | CSD : taille, capacités |
| 6 | `CMD7` (SELECT_CARD) | R1 | carte sélectionnée |
| 7 | `CMD13` (SEND_STATUS) | R1 | état courant |
| 8 | `CMD8` (SEND_EXT_CSD, 512 octets) | R1 + données | EXT_CSD — **première lecture de données** |

Côté contrôleur (L1) :

- encodage de `SDC_CMD` (0x34) : champ `opcode` (5:0), type de réponse (9:7),
  `brk` (6), `rsptyp`, `dtype` (11) pour le comptage de blocs, `rw` (13) pour le
  sens, `blklen` (27:16), `auto_cmd` (28) ; commentaire de format dans L1
  l.1246-1268 ;
- argument dans `SDC_ARG` (0x38), réponses dans `SDC_RESP0..3` (0x40-0x4c) ;
- fin de commande = bit `MSDC_INT_CMDRDY` (8), erreurs = `CMDTMO` (9),
  `RSPCRCERR` (10), sources L1 l.147-170 ;
- **interruption à brancher ici** : `MSDC_INTEN` + `WdfInterruptCreate`, avec un
  acquittement par écriture 1 dans `MSDC_INT` (bits W1C, l.147-170). Toute
  première version peut aussi fonctionner en interrogation de `MSDC_INT`, plus
  lent mais plus facile à déboguer sur machine non débogable.

**Preuve exigée :** CID et CSD recopiés tels quels (hexadécimal), et un EXT_CSD
dont on vérifie au moins `EXT_CSD_REV`, `DEVICE_TYPE`, `CSD_STRUCTURE`.

## 5. Étape 3 — lecture PIO d'un secteur

But : lire 512 octets (par exemple le MBR, secteur 0) **sans DMA**, pour
prouver la chaîne commande + données avant de complexifier.

Ce qu'on sait : le mode PIO existe (`MSDC_CFG` bit `PIO`, 3 — L1 l.108), le
FIFO s'inspecte par `MSDC_FIFOCS` (`RXCNT` 7:0, `TXCNT` 23:16 — l.191-192), et
`SDC_CMD` porte la longueur de bloc (27:16), le sens (13) et le comptage de
blocs (11/12) — l.1246-1268. `SDC_BLK_NUM` (0x50) porte le nombre de blocs.

**Ce qu'on ne sait pas :** l'adresse du **port de données du FIFO**. Elle n'est
pas dans L1 (le pilote Linux travaille toujours en DMA, il remet même `PIO` à 0
à chaque transfert, l.1267). C'est le point 7 des « à vérifier ». Options : la
trouver dans un document MT8189/MT8196, la déduire par observation, ou **sauter
directement à l'étape 6 (DMA)** si elle reste introuvable.

**Preuve exigée :** les 512 octets du secteur 0 (lire `55 AA` en fin de secteur
est un bon signe), et la même donnée lue deux fois de suite à l'identique.

## 6. Étape 4 — miniport sdport ou Storport

Question à trancher **avant** d'exposer un disque : quelle pile Windows.

| | sdport (`sdport.sys`) | Storport (`storport.sys`) |
|---|---|---|
| Modèle | miniport « carte SD/eMMC » : la pile au-dessus parle déjà MMC | miniport SCSI : c'est à nous de traduire MMC → SCSI |
| Ce qu'on doit écrire | couche contrôleur (commandes, données, horloge) | couche contrôleur **+** traduction de commandes + gestion d'erreurs SCSI |
| Usage typique | contrôleurs SD/eMMC des SoC | UFS, NVMe, RAID |
| Risque | dépend de la prise en charge eMMC par sdport sous Windows ARM64 | nettement plus de code, plus de surface d'erreur |

Observation externe, à vérifier : les miniports sdport existants appellent des
fonctions `SdPort*` que l'outil ApiValidator signale comme « non universelles »
(voir par exemple `ms-iot/rpi-iotcore`, issue #38, 2018). Conséquence
possible — non vérifiée chez nous : un miniport sdport ne serait pas un
« Windows Driver » au sens universel, ce qui n'empêche pas de le charger, mais
change les règles de signature et de publication.

Recommandation **à confirmer dans le WDK installé** (nous n'avons pas encore
ouvert l'en-tête de l'interface miniport ni vérifié la prise en charge eMMC) :
`sdport` est la piste naturelle, parce qu'elle évite d'écrire une traduction
SCSI. À vérifier concrètement : l'en-tête de l'interface miniport fourni par le
WDK, les callbacks obligatoires, et la façon dont la pile gère une carte non
amovible (notre eMMC n'est pas détachable, cf. `non-removable`, docs.md §7).

**Avertissement important :** dès qu'un miniport de stockage expose la carte,
Windows lit **et écrit** (montage de volumes, journalisation). L'étape 4 ne doit
donc pas être atteinte avant que l'écriture (étape 5) soit comprise et
maîtrisée. Jusque-là, le pilote reste un pilote de diagnostic qui n'expose aucun
périphérique de bloc.

## 7. Étape 5 — écriture

Décision explicite requise : c'est la première étape qui peut détruire les
données de la machine. Préalables :

1. lecture prouvée (étapes 2 et 3) sur au moins deux zones différentes ;
2. moyen de restauration connu (image de récupération, chargeur de démarrage
   réinstallable) et testé sur une machine **de rechange** si possible ;
3. écriture d'abord sur une **zone sacrifiable**, jamais sur le chargeur ni sur
   la table de partition du disque de démarrage.

Détails techniques : mêmes registres que la lecture avec le bit de sens `rw`
(13) inversé dans `SDC_CMD` (L1 l.1252-1254) ; `CMD24`/`CMD25` côté protocole,
`CMD13` pour l'état, `CMD12` pour arrêter un transfert multiple.

## 8. Étape 6 — DMA

Le DMA est le mode normal de ce contrôleur (le pilote Linux l'utilise toujours).

| élément | registre | source (L1) |
|---|---|---|
| adresse des descripteurs | `MSDC_DMA_SA` (0x90) | l.74 |
| 4 bits hauts de l'adresse | `DMA_SA_H4BIT` (0x8c) | l.73 |
| contrôle | `MSDC_DMA_CTRL` (0x98) | l.75 |
| configuration (dont activation de la lecture des descripteurs, `DECSEN`) | `MSDC_DMA_CFG` (0x9c) | l.76, l.872 |
| structures de descripteurs (GPD/BD) | structures du pilote | l.405-414 |

Côté Windows, cela veut dire : `WdfDmaEnablerCreate`, mémoire de descripteurs
allouée en mémoire physique contiguë accessible au contrôleur, gestion de la
cohérence de cache, et prise en charge des adresses 64 bits (Linux considère ce
contrôleur capable de 64 bits : `support_64g = true`, L1 l.704). À vérifier :
le format exact des descripteurs attendu par MT8189 (le code Linux en donne un,
il faut confirmer qu'il n'y a pas de variante propre à MT8189), et le
comportement en cas d'erreur (`MSDC_INT_DMA_GPDCSERR` 18, `DMA_BDCSERR` 17,
`DMA_PROTECT` 19, L1 l.166-169).

**Preuve exigée :** lecture d'un secteur par DMA identique à la lecture PIO (ou,
si le PIO n'est pas faisable, lecture répétée et cohérente), puis débit mesuré.

## 9. Ce qui est hors périmètre pour l'instant

- HS200 / HS400 : dépend des tensions (docs.md §5), du strobe `DSL`, de
  `hs400-ds-delay` (docs.md §7) et de la fenêtre « top ».
- Command queue (`supports-cqe`, docs.md §7) — encore plus tard.
- Tout ce qui touche au firmware (aucune modification).

## 10. Suivi

| étape | état | preuve obtenue |
|---|---|---|
| 0. canal de preuve | à faire | — |
| 1. 400 kHz | à faire | — |
| 2. identification | à faire | — |
| 3. lecture PIO | à faire (dépend du port FIFO) | — |
| 4. miniport sdport / Storport | à décider | — |
| 5. écriture | hors périmètre tant que 3 n'est pas prouvée | — |
| 6. DMA | à faire | — |
