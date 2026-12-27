# Questions au chargeur de démarrage (à envoyer tel quel)

Ce document existe pour être **copié dans un message** à l'équipe qui écrit le
firmware de la machine (coreboot / payload UEFI / Depthcharge). Il ne contient
aucune hypothèse nouvelle : chaque question renvoie à la valeur qu'elle sert à
confirmer, et la liste complète des points ouverts est dans
[`STATUS.md`](STATUS.md), section « Besoins côté chargeur ».

Côté pilotes, l'état est simple et sans ambiguïté : **deux binaires compilent,
rien n'a jamais été exécuté sur la machine.** Un diagnostic eMMC en lecture
seule (KMDF) et un squelette de miniport `sdport` (WDM, qui ne touche à aucun
registre). Sans les réponses ci-dessous, il n'y a pas d'étape suivante : ni clé
amorcée, ni journal, ni périphérique reconnu.

---

## Message (à copier)

> Bonjour,
>
> Nous portons Windows 11 ARM64 sur la CM1406 (MT8189). Nos deux pilotes eMMC
> compilent, mais rien n'a encore tourné sur la machine, et nous sommes bloqués
> sur cinq informations que seul le chargeur de démarrage peut fournir. Aucune
> ne demande de document confidentiel : un extrait de table ACPI et quelques
> réponses oui/non suffisent.
>
> **1. Amorçage et affichage depuis une clé USB**
> - Le firmware peut-il démarrer un périphérique **USB externe** ? Par quel
>   moyen (mode développeur / `dev_boot_usb`, payload UEFI alternatif, autre) ?
> - Le ou les contrôleurs USB du MT8189 sont-ils utilisables **depuis WinPE**
>   (donc derrière un OS qui n'est pas ChromeOS) ? Lequel des `xhci` porte les
>   ports externes ?
> - Le firmware laisse-t-il un **framebuffer** utilisable par un OS non-ChromeOS
>   (protocole graphique UEFI / GOP) ? Si oui : adresse, largeur, hauteur,
>   pas de ligne, format de pixel.
>
> **2. Canal de traces**
> - Le SoC décrit un `uart0` à **`0x11001000`** (interruption `SPI 397`) :
>   est-il **câblé** sur cette machine, et sur quel connecteur ou broche ?
>   Si oui : vitesse attendue, et une table ACPI `DBG2` le décrit-elle déjà ?
> - À défaut, confirmez-vous que l'USB fonctionne assez tôt pour **KDNET**
>   (débogage noyau par le réseau, carte USB-Ethernet) ?
> - Sinon, quel autre canal proposez-vous ? Nous avons besoin de **un** canal,
>   pas de trois.
>
> **3. Tables ACPI**
> - Quel composant écrit les tables (`DSDT`/`SSDT`) de cette machine, et
>   pouvez-vous nous en fournir un **dump** (`acpidump`, ou le contenu de
>   `/sys/firmware/acpi/tables`) ?
> - Pouvez-vous **ajouter ou corriger** un nœud de périphérique (par exemple le
>   contrôleur eMMC), et par quel canal (patch du payload, blob séparé) ?
> - Ces tables sont-elles vérifiées par Secure Boot, et cela change-t-il quelque
>   chose à la réponse précédente ?
>
> **4. Contrôleur eMMC**
> - Confirmez-vous la zone de registres **`0x1123_0000`, 64 Kio** ? Et
>   l'interruption **SPI 387** (niveau haut), donc côté Windows un GSI à
>   confirmer (419 si la convention `SPI + 32` s'applique) ?
> - Quelles **horloges** du contrôleur sont laissées actives au moment où l'OS
>   prend la main ? Les bases sont connues (`topckgen` `0x10000000`,
>   `pericfg_ao` `0x11036000`) ; ce qui manque est le **bit de porte** de
>   `CLK_PERAO_MSDC0`/`_H` dans `pericfg_ao`, et la **fréquence** de la source
>   `CLK_TOP_MSDC50_0_SEL`.
> - Quelles **alimentations** sont maintenues (`mt6359_vemc_1`, `mt6359_vufs`) ?
>   Le chargeur peut-il garantir de **ne rien couper** sur MSDC0 avant le
>   passage à Windows ?
> - Le chargeur (ou un composant avant Windows) **lit-il déjà** l'eMMC, et
>   laisse-t-il le contrôleur dans un état connu ?
>
> **Ce que nous ne demandons pas** : aucune datasheet, aucun document sous
> accord de confidentialité, aucun binaire propriétaire.
>
> **Ce que nous fournirons en retour** : les deux binaires ARM64 signés par un
> certificat de test (donc à installer uniquement avec Secure Boot désactivé),
> et le détail de ce qu'ils font — le diagnostic **lit** des registres, le
> squelette **n'écrit rien du tout**. Ces paquets ne sont pas installables tels
> quels : le diagnostic ne lit aucun secteur, le squelette ne fait rien.

---

## Ce que chaque réponse débloque

| Question | Ce qu'elle confirme | Où c'est écrit | Si la réponse manque |
|---|---|---|---|
| 1, amorçage USB | la machine peut être testée du tout | `STATUS.md` § Besoins 1 | aucun test possible, le dépôt reste théorique |
| 1, USB sous WinPE | le bloc 2 (USB/xHCI) est utilisable sans notre pilote | `drivers/usb/docs.md` (`xhci0`…`xhci4`, `GIC_SPI 385/386/472/473/474`) | ni clé, ni clavier, ni réseau dans WinPE |
| 1, framebuffer | on peut **voir** quelque chose sans pilote d'écran | `drivers/display/docs.md` (aucune valeur connue) | écran noir même si tout le reste fonctionne |
| 2, UART / `DBG2` | un journal existe dès le démarrage du noyau | `drivers/emmc/integration.md` § 7.6 | un pilote chargé est indiscernable d'un pilote absent |
| 2, KDNET | un journal sans matériel supplémentaire | `drivers/emmc/integration.md` § 7.6 | dépend entièrement de la réponse 1 |
| 3, ACPI | le paquet peut **s'associer** au périphérique | `drivers/emmc/hardware.md` § 8.1 ; `STATUS.md` § Besoins 2 | `ACPI\CMWN0001` reste un identifiant de travail, l'INF ne s'installera jamais |
| 4, zone + IRQ | les valeurs du pilote sont les bonnes | `drivers/emmc/hardware.md` § 2 et § 3 (source U1) | le pilote lit une adresse peut-être fausse |
| 4, horloges | le calcul du diviseur 400 kHz devient possible | `drivers/emmc/hardware.md` § 4 (fréquence **inconnue** aujourd'hui) | pas de première commande possible |
| 4, alimentations | les accès ne vont pas bloquer | `drivers/emmc/hardware.md` § 5 | lectures qui échouent ou se bloquent, sans explication |

## Comment répondre vite

Le plus efficace, dans cet ordre :

1. un **dump des tables ACPI** (`acpidump -b`, ou l'archive de
   `/sys/firmware/acpi/tables`) : il répond à lui seul à une bonne partie des
   questions 3 et 4 (identifiants, `_CRS`, interruptions, dépendances) ;
2. la **liste des horloges et régulateurs actifs** au moment du passage à
   l'OS (`clk_summary`, `regulator_summary` sous ChromeOS juste avant
   `kexec`) ;
3. trois réponses oui/non pour la question 1, et le choix du canal pour la
   question 2.

## Ce qui n'est pas demandé ici

Les points qui dépendent de nous, pas d'eux : le pilote PIO, le DMA, le
traitement des interruptions, la signature définitive des paquets. Ils sont
suivis dans [`drivers/emmc/roadmap.md`](drivers/emmc/roadmap.md) et dans
[`STATUS.md`](STATUS.md).
