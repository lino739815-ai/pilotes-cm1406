# 2. USB, PHY et USB-C

## 1. Windows fournit-il déjà quelque chose ?

| Piste | Verdict | Pourquoi |
|---|---|---|
| `xhci.sys` (inbox) | **Oui, pour le cœur** | Un contrôleur xHCI conforme est piloté par `xhci.sys` sans pilote tiers. Le MediaTek est un vrai xHCI : U1 le décrit comme `mediatek,mtk-xhci`, et LM `drivers/usb/host/xhci-mtk.c` ne fait que des réglages de plateforme autour du cœur xHCI (réinitialisation, IPPC, réveil). |
| Réglages MediaTek (IPPC, VBUS, réveil) | Non | Ils sont dans `xhci-mtk.c` et dans le PHY ; sans eux le contrôleur ne sort pas de réinitialisation. Ce serait un petit pilote « glue », ou un travail de firmware. |
| USB-C (PD, alternate mode DisplayPort) | **À vérifier** | Nous ne savons pas quel contrôleur Type-C équipe le CM1406 (ni adresse, ni IRQ). Voir § 5. |
| Bluetooth sur USB | Oui | Voir [`../wifi-bt/docs.md`](../wifi-bt/docs.md). |

## 2. Le matériel, tel que nos sources le décrivent (source U1)

| Contrôleur | Registres (`mac`) | IPPC | Interruption | Réveil | PHY associé |
|---|---|---|---|---|---|
| `xhci0` | `0x11200000` + `0x1000` | `0x11203e00` + `0x100` | `GIC_SPI 385` haut niveau | pio 207 | `u2port0`, `u3port0` |
| `xhci1` | `0x11210000` + `0x1000` | `0x11213e00` + `0x100` | `GIC_SPI 386` | pio 203 | `u2port1` |
| `xhci2` | `0x11220000` + `0x1000` | `0x11223e00` + `0x100` | `GIC_SPI 472` | pio 193 | `u2port2` |
| `xhci3` | `0x11260000` + `0x2e00` | `0x11263e00` + `0x100` | `GIC_SPI 473` | pio 188 | `u2port3`, `u3port3` |
| `xhci4` | `0x11270000` + `0x1000` | `0x11273e00` + `0x100` | `GIC_SPI 474` | pio 184 | `u2port4` |

GSI correspondantes **déduites** par `GSI = 32 + SPI` (385 → 417, 386 → 418,
472 → 504, 473 → 505, 474 → 506). C'est l'usage sur les SoC MediaTek, mais ce
n'est écrit dans aucune de nos sources : **à vérifier**.

Nœuds PHY relevés dans le même fichier : `u3phy3@11b00000`,
`u2phy4@11b10000`, `u3phy0@11e80000`, `u2phy1@11e90000`, `u2phy2@11ef0000`.
Lequel sert quel port : **à vérifier** (le fichier ne relie les deux que par des
phandles de `mt8189-quigon*.dtsi`, absents du dépôt permux).

Horloges par contrôleur : `CLK_PERAO_SSUSBn_SYS`, `_REF`, `_H`, `_F`, `_XHCI`,
`_FRMCNT` (`n` = 0…4). Réveil : `mediatek,syscon-wakeup` sur `pericfg_ao` aux
offsets `0x214`, `0x21c`, `0x27c`, `0x284`, `0x28c` (source U1).

## 3. Registres

- Cœur xHCI : norme publique Intel xHCI, rien à documenter ici.
- IPPC (« IP Power Control ») : offsets des champs dans LM `xhci-mtk.c` —
  `ip_pw_ctr1`, `ip_pw_sts1`, `u3_ctrl_p[]`, `u2_ctrl_p[]` (structure
  `mu3c_ippc_regs`). `xhci-mtk.c` reconnaît `mt8195` explicitement
  (variantes `SSUSB_UWK_V1_3` à `V1_6`) ; **`mt8189` n'y est pas** : le MT8189
  serait traité comme la variante par défaut. À vérifier sur Linux-next/permux.
- PHY : offsets **à vérifier** (non extraits à ce jour).

## 4. Dépendances

Horloges (bloc 3), alimentations et VBUS (bloc 5), broches de réveil (bloc 4),
IOMMU pour le DMA (bloc 12) — Windows peut fonctionner sans IOMMU, sans
isolation.

## 5. Verdict

**Pas de code.** Raisons, dans l'ordre :

1. Aucun de ces contrôleurs n'est décrit en ACPI : `xhci.sys` ne sera pas
   instancié.
2. Le port Type-C (PD, orientation, alternate mode DisplayPort) n'est documenté
   par aucune de nos sources : ni contrôleur, ni adresse, ni IRQ. C'est
   exactement le genre de valeur qu'on n'invente pas.
3. Ce qui manque pour un pilote « glue » utilisable est court mais décisif :
   l'ordre d'initialisation IPPC exact pour le MT8189 (LM ne le connaît pas) et
   l'offset des registres PHY.

À faire quand la machine démarrera Windows : vérifier si `xhci.sys` s'attache
déjà au port USB-A une fois ACPI corrigé ; si oui, seuls USB-C et le réveil
demandent du travail.
