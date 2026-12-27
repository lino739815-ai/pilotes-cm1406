# 6. I2C et SPI

## 1. Windows fournit-il déjà quelque chose ?

| Piste | Verdict | Pourquoi |
|---|---|---|
| `SpbCx` + `I2cCx`/`SpiCx` (inbox) | **Cadres, pas pilotes** | Ils fournissent le contrat (transférer N octets vers l'adresse X) ; le pilote du contrôleur reste à écrire. |
| `i2c.sys` / `intel` ou `DesignWare` inbox | Non applicable | Ces contrôleurs ne sont pas ceux de MediaTek. |
| Contrôleur HID (clavier, touchpad) | Oui, une fois le bus décrit | `i2c hid` est inbox : si un bus I2C est décrit en ACPI **et** que le périphérique l'est aussi, le clavier/touchpad peut fonctionner sans code tiers. |

## 2. Le matériel, tel que nos sources le décrivent

| Élément | Valeur | Source |
|---|---|---|
| Bus I2C portant le codec audio | `i2c2`, codec `rt5650` à `0x1a`, IRQ broche 4 | P1 |
| Bus I2C du battery (SBS) | `i2c_tunnel` (tunnel vers le EC), `sbs-battery@f` | P1 |
| Bus I2C cité par les scripts permux | `/soc/i2c@11d73000` (numéro de bus **à vérifier**) | P2 (`scripts/`) |
| SPI de la mémoire de démarrage | `spi@11018000`, `nor_flash` | U1 |
| SPI cité par les scripts permux | `/soc/spi@11010800` (numéro de bus **à vérifier**) | P2 (`scripts/`) |
| Autres bus I2C (clavier, touchpad) | existent (P1 mentionne `i2c4`, `i2c7`), adresses **à vérifier** | P1 |
| Interruption du contrôleur **SPI-NOR** | `GIC_SPI 390` haut niveau | **U1** (`nor_flash: spi@11018000`, `interrupts = <GIC_SPI 390 ...>`) — cette ligne disait « aucune de nos sources », c'était faux pour ce nœud ; corrigé le 2026-12-27 (AUDIT.md A-06) |
| Interruptions des autres contrôleurs I2C/SPI | **à vérifier** : U1 ne contient aucun nœud `i2c@…` ni `spi@…` de bus général, seulement le SPI-NOR | — |

## 3. Registres

**SPI** (source LM `drivers/spi/spi-mt65xx.c`, carte de registres complète) :

| Offset | Nom | Rôle |
|---|---|---|
| `0x0000` | `SPI_CFG0_REG` | activation, maître/esclave, polarité |
| `0x0004` | `SPI_CFG1_REG` | cadence, `CS_IDLE` (bits 7:0), longueur de paquet (bits 22:16) |
| `0x0008` | `SPI_TX_SRC_REG` | adresse source DMA d'émission |
| `0x000c` | `SPI_RX_DST_REG` | adresse destination DMA de réception |
| `0x0010` | `SPI_TX_DATA_REG` | port de données d'émission (PIO) |
| `0x0014` | `SPI_RX_DATA_REG` | port de données de réception (PIO) |
| `0x0018` | `SPI_CMD_REG` | déclenchement |
| `0x0024` | `SPI_PAD_SEL_REG` | sélection de broches |
| `0x0028` | `SPI_CFG2_REG` | réglages fins |
| `0x0040` | `SPI_CFG3_IPM_REG` | mode IPM |

**I2C** : LM `drivers/i2c/busses/i2c-mt65xx.c` ne donne pas d'offsets nommés
dans sa première moitié (il utilise des constantes de bits et des accès par
champs) ; la carte des registres du contrôleur I2C MediaTek est donc
**à vérifier** dans son intégralité avant tout code.

## 4. Dépendances

Horloges (bloc 3), broches (bloc 4), et pour les périphériques eux-mêmes : PMIC
via `i2c_tunnel` → EC (bloc 7), codec audio (bloc 9), clavier/touchpad (bloc 4
pour les IRQ).

## 5. Verdict

**Pas de code.** Ce qui manque, précisément :

1. les **interruptions** des contrôleurs I2C et SPI du MT8189 (indispensables :
   un pilote `SpbCx` sans IRQ ne peut pas fonctionner en pratique, et un
   squelette qui les invente serait faux) ;
2. le numéro de bus de chaque adresse connue (`0x11d73000`, `0x11010800`,
   `0x11018000`) ;
3. la carte des registres du contrôleur I2C.

Le SPI serait le premier candidat à un squelette `SpiCx` (carte de registres
complète ci-dessus) **dès que son IRQ sera connue**. Ordre suggéré : SPI avant
I2C, parce que la documentation est meilleure.
