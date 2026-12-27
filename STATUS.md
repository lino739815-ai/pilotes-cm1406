# État des pilotes Windows 11 ARM64 du CM1406

Dernière mise à jour : 2026-12-27 (audit). Ce tableau est le seul endroit qui
dit la vérité sur l'avancement ; les `docs.md` expliquent le pourquoi, et
[`AUDIT.md`](AUDIT.md) contient la revérification de chaque valeur dans sa
source, les fautes trouvées et ce qui a été corrigé.

## Ce que veulent dire les colonnes

| Colonne | Signification exacte |
|---|---|
| **Documenté** | `drivers/<bloc>/docs.md` existe, chaque valeur a une source, les valeurs introuvables sont marquées **à vérifier**. |
| **Code** | Ce qui existe dans ce dépôt : rien, un squelette, ou le diagnostic eMMC. |
| **Compilé en CI** | Un `.sys` a réellement été produit par un run vert, avec son `.cat`. Preuve : artefacts d'un run GitHub Actions. |
| **Testé sur le Chromebook** | Le pilote a été **chargé sur un CM1406 réel** et a fait quelque chose de visible. **Aucun pilote n'est dans ce cas.** |

« Compilé » ne veut pas dire « fonctionne » : aucun de ces pilotes n'a jamais
tourné, et le CM1406 ne démarre pas Windows aujourd'hui.

## Les 14 blocs

| # | Bloc | Documenté | Code | Compilé en CI | Testé sur le Chromebook | Ce qui bloque en premier |
|---|---|---|---|---|---|---|
| 1 | eMMC (MSDC) | oui — `drivers/emmc/hardware.md`, `drivers/drivers/emmc/hardware.md`, **cadre `sdport`** (`drivers/emmc/bus-driver-choice.md`) et **contrat lu dans le WDK** (`drivers/emmc/sdport-contract.md`) | diagnostic KMDF lecture seule (`drivers/emmc/diagnostic/msdc.c`) **et** squelette de miniport `sdport` (`drivers/emmc/sdport-miniport/`) : compile, **ne lit ni n'écrit aucun registre**, ne fait donc rien | **oui** (diagnostic) et **oui** (squelette : workflow `sdport miniport skeleton`, run 51989267843 vert — `msdcport.sys`, 5 632 octets) | non | la description ACPI ; puis le PIO réel, le DMA, et les détails fins (priorité du réglage de phase, FIFO en 8 bits, HS400) |
| 2 | USB, PHY, USB-C | oui — `drivers/usb/docs.md` | aucun | — | non | contrôleur Type-C non documenté (ni adresse ni IRQ) |
| 3 | Horloges et alimentations | oui — `drivers/clocks-power/docs.md` | aucun (et aucun n'est utile) | — | non | rôle du firmware, pas d'un pilote Windows |
| 4 | GPIO et broches | oui — `drivers/gpio/docs.md` | aucun | — | non | offsets de registre par fonction inconnus |
| 5 | PMIC MT6359 | oui — `drivers/pmic-mt6359/docs.md` | aucun | — | non | pas de cadre « regulator » sous Windows |
| 6 | I2C et SPI | oui — `drivers/i2c-spi/docs.md` | aucun | — | non | IRQ des contrôleurs inconnues |
| 7 | EC ChromeOS | oui — `drivers/ec-cros/docs.md` | aucun | — | non | interface hôte SoC ↔ EC inconnue |
| 8 | Écran, rétroéclairage, HDMI | oui — `drivers/display/docs.md` | aucun | — | non | registres `mmsys`/`dsi0` + paramètres du panneau |
| 9 | Audio | oui — `drivers/audio/docs.md` | aucun | — | non | adresse de base de l'AFE et son IRQ |
| 10 | Wi-Fi et Bluetooth | oui — `drivers/wifi-bt/docs.md` | aucun (pilote du fabricant attendu) | — | non | pont PCIe non décrit ; pilote ARM64 MediaTek à confirmer |
| 11 | Température, fréquence CPU | oui — `drivers/thermal-cpufreq/docs.md` | aucun | — | non | bases LVTS + valeurs de calibration (efuse) |
| 12 | IOMMU | oui — `drivers/iommu/docs.md` | aucun | — | non | hors de portée d'un pilote KMDF |
| 13 | Vidéo et SCP | oui — `drivers/video-scp/docs.md` | aucun | — | non | dépend de l'IOMMU, firmware SCP indisponible |
| 14 | GPU Mali-G57 | oui — `drivers/gpu-mali/docs.md` | aucun | — | non | pas de documentation publique de programmation |

## Bilan chiffré, sans arrondi flatteur

- **14 / 14** blocs documentés.
- **1 / 14** avec du code compilé en CI : l'eMMC, en deux morceaux — un
  diagnostic KMDF en lecture seule, et un **squelette** de miniport `sdport`
  qui ne fait rien (aucun accès registre, ni lecture ni écriture).
- **0 / 14** testés sur le Chromebook.
- **0** pilote capable de faire démarrer Windows sur cette machine.

## Ce qui est compilé aujourd'hui (et ce que cela prouve)

Deux binaires, tous deux **ARM64 Release**, construits par la CI avec le
Windows Driver Kit 10.0.26100.0 (MSBuild hôte x64) :

| Binaire | Projet | Taille (sortie de build) | CI |
|---|---|---|---|
| `drivers\emmc\diagnostic\msdc.sys` | KMDF, diagnostic en lecture seule | 14 336 octets (`msdc.inf` 2 059, `msdc.cat` 1 253) | workflow `emmc driver (WDK, ARM64)`, run 51989671342 : vert, paquet signé en test (`msdc.sys` 16 240 octets signé, certificat `CN=CM1406 pilot test signing (do not trust)`) |
| `drivers\emmc\sdport-miniport\msdcport.sys` | WDM, miniport `sdport` squelette | 5 632 octets (`msdcport.inf` 2 579, `msdcport.cat` 1 288) | workflow `sdport miniport skeleton (WDK, ARM64)`, run 51989470080 : vert |

Ce que la compilation prouve : le code compile en `/W4`, l'édition de liens
trouve `sdport.lib` et ses DDIs, l'INF passe l'InfVerif du build, et — pour le
squelette — une garde automatique confirme qu'**aucune primitive d'accès
matériel** n'est apparue dans le code.

Ce qu'elle ne prouve **pas** : qu'un des deux pilotes se charge, s'associe à un
périphérique, ou lise un seul octet. Aucun n'a jamais été exécuté sur une
CM1406. Le diagnostic KMDF lit des registres ; le squelette `sdport`, lui, ne
touche à rien du tout.

## Phase 2 : décision bloc par bloc (audit du 2026-12-27)

La consigne était : écrire du code **si** les registres et le cadre Windows sont
connus, sinon dire précisément ce qui manque. Résultat de cette passe :
**0 nouveau pilote, 0 nouveau `.sys`**, et pas parce que « c'est difficile » —
pour chaque bloc il manque une valeur nommée, que voici. Les `docs.md` de chaque
bloc donnent le détail et les sources.

| Bloc | Nom | Windows ou le fabricant fournit | Code écrit | Ce qui manque, précisément |
|---|---|---|---|---|
| bloc 2 | USB, PHY, USB-C | `xhci.sys` (inbox) pour le cœur xHCI | **non** | l'ordre d'initialisation IPPC pour le MT8189 (absent de `xhci-mtk.c`) et les offsets des registres PHY ; le contrôleur Type-C n'est décrit nulle part |
| bloc 3 | Horloges, alimentations | rien — Windows n'a ni CCF ni « regulator » | **non** (et un pilote n'y changerait rien) | les **bits de porte** de `pericfg_ao` (`0x11036000`) et la fréquence de `CLK_TOP_MSDC50_0_SEL` ; le reste est du firmware (`PowerResource` ACPI) |
| bloc 4 | GPIO, broches | `GpioClx` est un cadre, pas un pilote | **non** | la carte de registres des neuf fenêtres du pinctrl (`0x10005000` + 8), et l'interruption de chaque banque |
| bloc 5 | PMIC MT6359 | rien | **non** | la carte de registres du `pwrap` (`0x1cc04000`) et des LDO du MT6359 ; aucune datasheet |
| bloc 6 | I2C, SPI | `SpbCx`/`I2cCx`/`SpiCx` sont des cadres | **non** | l'interruption des **bus généraux** (U1 ne donne que le SPI-NOR, `GIC_SPI 390`) et la carte de registres du contrôleur I2C ; aucun nœud `i2c@…` dans nos sources |
| bloc 7 | EC ChromeOS | rien | **non** | l'interface hôte SoC ↔ EC (LPC, eSPI, I2C ?), son adresse et son IRQ : absents de nos sources |
| bloc 8 | Écran, rétroéclairage, HDMI | `BasicDisplay.sys` (secours logiciel), pas de pilote DSI | **non** | les 12 adresses multimédia ne sont **attribuées à aucune source** (A-04), les paramètres du panneau sont absents, et un pilote d'affichage Windows est un miniport WDDM |
| bloc 9 | Audio | `AudioPortCls`/`WaveRT` sont des cadres | **non** | l'adresse de base de l'AFE et son IRQ ; la carte de registres, elle, est publique (`mt8189-reg.h`, lecture seule) |
| bloc 10 | Wi-Fi, Bluetooth | **oui, côté fabricant** : module MediaTek sur PCIe ; le Bluetooth est sur USB (pile inbox) | **non, et c'est volontaire** | rien de notre côté : installer le pilote ARM64 du fabricant une fois le bus PCIe décrit |
| bloc 11 | Température, fréquence | rien | **non** | les bases LVTS et l'IRQ ; les valeurs de calibration sont dans l'efuse et n'ont pas de source |
| bloc 12 | IOMMU | rien | **non** | hors de portée d'un pilote KMDF tiers sans documentation MediaTek |
| bloc 13 | Vidéo, SCP | rien | **non** | dépend de l'IOMMU, et le firmware SCP n'est pas distribuable |
| bloc 14 | GPU Mali-G57 | rien | **non** | aucune documentation publique de programmation du GPU |

Ce que cette passe a produit à la place du code : un audit complet
([`AUDIT.md`](AUDIT.md)), deux fautes de code corrigées dans ce qui existe déjà
(A-08 dans le diagnostic eMMC, A-09 dans le squelette `sdport`), une garde CI qui
rend la promesse « lecture seule » vérifiable (A-11), et la correction de sept
attributions de sources fausses dans la documentation (A-01 à A-06, A-19).

## Besoins côté chargeur

Tout ce qui suit doit être fourni par l'équipe du **chargeur de démarrage**
(coreboot / firmware UEFI de la machine), ou par une lecture sur la machine
elle-même. La version **à envoyer telle quelle** à cette équipe est
[`loader-questions.md`](loader-questions.md) : les mêmes demandes,
formulées en questions, avec ce que chaque réponse débloque. **Rien de cette liste n'est vérifié** sauf mention contraire : c'est
précisément ce qui manque pour que Windows démarre et voie l'eMMC.

### 1. Démarrer Windows depuis USB

| Besoin | État | Pourquoi c'est bloquant |
|---|---|---|
| Firmware capable d'amorcer un périphérique **USB externe** (mode développeur / `dev_boot_usb`, ou payload UEFI alternatif) | **à vérifier** | sans cela, rien de tout ce dépôt ne peut être testé sur la machine |
| **Contrôleur USB fonctionnel sous WinPE** | **à vérifier** | c'est le bloc 2 : les quatre `xhci` du MT8189 ne sont peut-être pas ceux que le pilote xHCI de Windows sait piloter, et la PHY MediaTek n'a pas de pilote Windows connu ; si l'USB ne fonctionne pas dans WinPE, il n'y a ni clé, ni clavier, ni réseau |
| Secure Boot désactivé, ou clé de test approuvée | **à vérifier** | le paquet est signé par un certificat de test (`CN=CM1406 pilot test signing`) |
| Image WinPE **ARM64** avec le runtime KMDF attendu | **à vérifier** | les deux binaires lient contre KMDF 1.15 / WDM ; une image sans ce runtime ne chargera rien |
| Un moyen de **voir** ce qui se passe (voir § 4) | **à vérifier** | un chargement réussi ne se distingue pas d'un chargement muet |

### 2. Périphérique ACPI de l'eMMC

| Élément | Valeur connue | Source | État |
|---|---|---|---|
| `_HID` / `_CID` du nœud eMMC | — | aucune | **à vérifier** : les deux valeurs utilisées dans ce dépôt (`ACPI\CMWN0001` dans `drivers/emmc/diagnostic/msdc.inf`, `ACPI\MTKMSDC0` dans le squelette) sont des **identifiants de travail**, jamais lus sur la machine |
| Zone mémoire `_CRS` | `0x1123_0000`, longueur `0x1_0000` | U1 (`mt8189.dtsi`, `reg = <0 0x11230000 0 0x10000>`) ; corroboré par P2 | bonne pour le device tree, **à vérifier** dans l'ACPI réel |
| Seconde fenêtre (« top ») | `0x11e7_0000` | U1 | facultative : le contrat `sdport` n'en fournit qu'une, et `PAD_TUNE0` (`0xf0`) fait le même travail |
| Interruption | `GIC_SPI 387`, niveau haut → **GSI 419 déduit** (`387 + 32`) | U1 (`interrupts = <GIC_SPI 387 IRQ_TYPE_LEVEL_HIGH 0>`) | **à vérifier** : seul le `_CRS` du firmware fait foi |
| Dépendances déclarées (`_DEP`, ressources d'horloge et d'alimentation) | — | aucune | **à vérifier** : si l'ACPI ne décrit pas les horloges/alimentations du contrôleur, Windows ne peut pas les activer (voir § 3) |

Le pilote ne peut pas deviner ces valeurs : sans un nœud ACPI correct, le paquet
ne s'associera jamais au périphérique, et ce ne sera pas un défaut du pilote.

### 3. Horloges et alimentations actives

| Besoin | Valeur connue | Source | État |
|---|---|---|---|
| Horloge source du contrôleur | `CLK_TOP_MSDC50_0_SEL`, base `topckgen` **`0x10000000`** | U1 l.341 et l.353-356 | nom et base connus ; **fréquence inconnue — à vérifier** (bloque le calcul du diviseur pour 400 kHz) |
| Horloge de bus | `CLK_PERAO_MSDC0_H`, base `pericfg_ao` **`0x11036000`** | U1 l.342 et l.359-364 | nom et base connus (corrigé par l'audit A-01) ; **bits de porte à vérifier** |
| Porte d'horloge de la source | `CLK_PERAO_MSDC0` (`pericfg_ao`, même base) | U1 l.343 | **bits de porte à vérifier** |
| Qui laisse ces horloges **actives** au moment où Windows prend la main | — | aucune source | **à vérifier, point le plus bloquant** : Windows n'a aucun pilote pour `topckgen`/`pericfg_ao` (bloc 3). Si le chargeur coupe MSDC0, aucun accès n'est possible |
| Alimentation de la carte (vmmc) | `mt6359_vemc_1_ldo_reg` | P1 l.32 | nom connu ; tension et registres **à vérifier** (pas de datasheet MT6359) |
| Alimentation d'E/S (vqmmc) | `mt6359_vufs_ldo_reg`, `regulator-always-on` | P1 l.33 et `mt8189-tarkin.dtsi` l.26-28 | déclarée toujours active sous Linux ; **à vérifier** au démarrage de Windows |
| Domaine d'alimentation du contrôleur (SPM) | — | ni U1 ni P1 | **à vérifier** |
| Broches (pinmux) MSDC0 | `pinctrl@10005000` | P2 (chemin de DTB) | **à vérifier** |

Demande précise au chargeur : **laisser MSDC0 sous horloge et sous tension**
(ne pas le mettre en veille, ne pas couper les LDO `vemc_1`/`vufs`), et fournir
la fréquence de `CLK_TOP_MSDC50_0_SEL`.

### 4. Canal de traces

Sans canal de lecture, `DbgPrintEx` n'écrit **nulle part** : un pilote chargé et
muet est indiscernable d'un pilote absent (`drivers/emmc/integration.md` § 7.6).

| Piste | État | Remarque |
|---|---|---|
| UART `uart0` du SoC (`0x11001000`, `GIC_SPI 397`, d'après U1) | **à vérifier** | un UART **existe** dans la description du SoC (correction de l'audit A-18 : cette ligne affirmait le contraire) ; ce qui reste inconnu est son **câblage** sur cette machine (connecteur, broche, ou sonde) |
| Table ACPI `DBG2` décrivant un UART de debug | **à vérifier** | si le firmware en expose une, Windows la consomme directement pour le débogage noyau |
| KDNET sur USB (carte USB-Ethernet) | **à vérifier** | dépend entièrement du § 1 : pas d'USB, pas de KDNET |
| Écran (journal affiché par le pilote lui-même) | **à vérifier** | dépend du bloc 8 (écran) : inutilisable au démarrage |
| `pstore` / `ramoops` | non applicable | mécanisme Linux ; Windows n'a pas d'équivalent sur cette plateforme |

Demande précise au chargeur : **un seul canal suffit** — soit un UART de debug
accessible et sa description (base, IRQ, vitesse), soit la confirmation que
l'USB de la machine fonctionne dans WinPE (ce qui ouvre KDNET).

## L'ordre qui aurait du sens (différent de l'ordre demandé)

> **Comment lire cette section (ajouté après l'audit, A-13).** Il y a ici **deux
> ordres, et ils ne se contredisent pas** : celui des questions à poser au
> chargeur (A, « obtenir ») et celui du code à écrire (B, « écrire »). Règle
> unique : **A commande B**. Si le chargeur ne fournit pas l'USB (A-2), le code
> eMMC de B-1 reste utile mais **aucun essai n'est possible** ; si l'ACPI ne
> décrit pas l'eMMC (A-3), le code de B-1 ne peut pas non plus être essayé. Le
> numéro affiché dans le tableau des 14 blocs est l'ordre **demandé** (eMMC en
> 1) : il ne représente ni A ni B.

L'ordre 1 → 14 est un ordre de **préparation documentaire**. Pour un vrai
portage, il faut distinguer deux questions différentes — c'est là que la
première version de ce tableau se trompait en mettant le Wi-Fi avant l'USB.

### Question A — que faut-il **obtenir** d'abord, pour avoir un Windows utilisable ?

1. **firmware** : sans description ACPI du matériel, aucun pilote Windows ne
   sera instancié, quel qu'il soit. Préalable non négociable.
2. **bloc 2 (USB / xHCI)** : c'est le seul chemin pour **installer** Windows
   (démarrage du support d'installation en USB). Il est aussi le moins coûteux :
   `xhci.sys` est inbox, seul le « glue » MediaTek (IPPC, PHY, réveil) manque.
3. **bloc 1 (eMMC)** : **avant le Wi-Fi et avant l'EC**, parce que sans lui
   l'installation est **impossible** : Windows n'a nulle part où s'installer.
   Une clé USB ne remplace pas le stockage interne (pas de Windows To Go sur
   cette plateforme, et rien ne survivrait au retrait de la clé). C'est aussi le
   seul bloc dont le cadre soit tranché (`sdport`) et le seul déjà outillé
   (compilation, signature, CI), donc celui dont le code peut réellement
   exister : le mettre après le réseau serait attendre un prétexte.
4. **bloc 10 (Wi-Fi)** : sans réseau, rien d'autre ne s'installe — mais **après**
   l'USB et l'eMMC, car :
   - pour installer le pilote Wi-Fi, il faut déjà démarrer l'installateur (USB) ;
   - il faut aussi une cible d'installation (eMMC) ;
   - le module Wi-Fi ne dépend **pas** du travail USB : il est sur **PCIe**
     (`mt7925e`), et son Bluetooth USB n'est pas nécessaire pour installer.
     L'ancienne formulation « le Wi-Fi avant l'USB » confondait « pas de réseau,
     rien ne s'installe » avec une dépendance matérielle, qui n'existe pas.
5. **bloc 7 (EC)** : batterie, charge, extinction propre — utile au quotidien,
   mais on peut installer Windows sans savoir lire la batterie.
6. le reste (affichage, audio, etc.) après.

### Question B — dans quel ordre **écrire** du code ?

1. **bloc 1 (eMMC)** : c'est le seul bloc dont le cadre soit tranché
   (`sdport`, voir `drivers/emmc/bus-driver-choice.md`) et le seul déjà outillé
   (compilation, signature, CI). Les deux réserves de la première analyse sont
   levées — le PIO est documenté (`MSDC_TXDATA 0x18`, `MSDC_RXDATA 0x1c`) et la
   seconde fenêtre de registres est facultative (`PAD_TUNE0 0xf0` fait le même
   travail) et le contrat `sdport` est lu dans le WDK. Un squelette de miniport
   existe donc déjà : il compile, il ne touche à rien. Premier jalon de code
   réel : **PIO en lecture** (capacités + `IssueRequest`), puis le DMA.

   Une réserve est apparue en compilant : `ApiValidator` refuse
   `sdport.sys!SdPortInitialize`, DDI absente de `UniversalDDIs\arm64`. Un
   miniport `sdport` n'est **pas un pilote Universel** ; la question de la
   signature (voie non-Universelle) reste ouverte, voir
   `drivers/emmc/sdport-contract.md` § 5.
2. **bloc 7 (EC)**, puis **bloc 8 (écran)** et **bloc 9 (audio)** : ce sont les
   blocs dont on connaît le plus de choses utiles (`mt8189-reg.h` pour l'audio,
   le protocole ChromeOS EC pour la batterie).
3. **blocs 12 à 14 (IOMMU, vidéo, GPU)** : hors de portée à court terme, et sans
   eux Windows fonctionne (plus lentement).

Le Wi-Fi (bloc 10) n'apparaît pas dans la question B : il n'y a **rien à
écrire** si le pilote du fabricant fonctionne.

## Ce que ce dépôt ne prétend pas

- Aucune valeur de registre n'est devinée : les trous sont écrits **à vérifier**.
- Aucun code GPL n'est recopié : les pilotes Linux (P1, LM) servent à comprendre.
- Aucun script de ce dépôt n'écrit sur un disque interne (voir `tools/`).
- Aucune clé privée, aucun fichier Windows : voir `.gitignore` et la CI.
