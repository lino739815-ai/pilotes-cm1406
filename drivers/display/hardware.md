# Display — MT8189 (valeurs relevées)

Chemin interne du CM1406 (DTS quigon/tarkin, patch mainline-mt8189-display) :
**OVL0 → RDMA0 → crossbar COMP_OUT_CB4 → DVO0 → eDP TX → dalle eDP**.

## Fenêtres MMIO et IRQ (GIC SPI, level-high)

| Bloc | Adresse | Taille | IRQ | Remarques |
|---|---|---|---|---|
| mmsys | `0x14000000` | 0x1000 | — | crossbars, resets (`SW0_RST_B` = 0x190) |
| mutex | `0x14001000` | 0x1000 | SPI 332 | SOF 0x2C, MOD0 0x30, MOD1 0x34 |
| **OVL0** | `0x14002000` | 0x1000 | SPI 302 | 4 layers, addr base 0x0f40, `CLK_MM_DISP_OVL0_4L` |
| **RDMA0** | `0x14006000` | 0x1000 | SPI 308 | FIFO 1920, addr `0x0f00`, `CLK_MM_DISP_RDMA0` |
| **DVO0** | `0x14017000` | 0x1000 | SPI 325 | pixel = `CLK_TOP_EDP_SEL`, pll = `CLK_APMIXED_TVDPLL2` |
| eDP TX | `0x11b70000` + `0x11e10000` | 0x14000 + 0x1500 | SPI 380 | 4 lanes, 5.4 Gbps, swing 3, domaine `EDP_TX_DORMANT` |
| disp PWM0 | `0x1100e000` | 0x1000 | SPI 471 | backlight, layout mt8183 (CON0 0x18, CON1 0x1c) |
| mminfra | `0x1e800000` | 0x1000 | — | gates SMI/GCE, toujours allumé avec le display |

## Routing mmsys du chemin principal (valeurs du patch mainline)

| Reg | Valeur à poser | Masque | Sens |
|---|---|---|---|
| `0xe24` OVL0_BGCLR_MOUT_EN | `BIT(0)` | — | blendout OVL |
| `0xc10` OVL0_OUT0_MOUT_EN | `BIT(1)` | 0x7 | OVL0 → RDMA0 |
| `0xe04` RDMA0_SEL_IN | `1` | 0x3 | RDMA0 ← OVL0_OUT0_MOUT |
| `0xe00` RDMA0_RSZ0_SOUT_SEL | `0` | 0x1 | RSZ0 → PQ_CB1 |
| `0xc78` PQ_CB1_MOUT_EN | `BIT(4)` | 0x3f | PQ_CB1 → COMP_CB4 |
| `0xd80` COMP_CB4_MOUT_EN | `BIT(1)` | 0x3f | COMP_CB4 → DVO0 |

## Mutex (routage de la trame)

- `SOF (0x2C)` = `MT8189_MUTEX_SOF_DVO (5) | EOF (5<<7)` — sortie sur DVO0.
- `MOD0 (0x30)` bits : OVL0 = 0, RDMA0 = 4, DVO0 = 21.

## OVL0 (lecteur de couches, "mt8189-disp-ovl" = data 4L mt8183)

`EN 0x000c`, `INTEN 0x0004`, `ROI_SIZE 0x0020`, `BGCLR 0x0028`, `SRC_CON 0x002c`,
`CON(n) 0x0030+0x20n`, `SRC_SIZE 0x0038+0x20n`, `PITCH 0x0044+0x20n`,
`RDMA_CTRL 0x00c0+0x20n`, **`ADDR(n) 0x0f40+0x20n`**. Pitch = **pixels**.
Adresse framebuffer **physique contigue**, alignée 4 KB (pas d'IOMMU display).

## RDMA0 (passthrough du chemin, "mt8189-disp-rdma" FIFO 1920)

`INT_ENABLE 0x0000` (frame end = BIT2), `GLOBAL_CON 0x0010` (EN | MODE_MEMORY),
`SIZE_CON_0 0x0014`, `MEM_CON 0x0024` (format ARGB = 0x003<<4),
`MEM_SRC_PITCH 0x002c`, `FIFO_CON 0x0040`, `MEM_START_ADDR 0x0f00`.

## eDP panel & backlight (wiring ChromeOS skywalker)

| Signal | Broche |
|---|---|
| Backlight enable | GPIO 13 (actif haut) |
| Backlight PWM | GPIO 29 = `DISP_PWM0`, période 500 ms référencée, défaut 576/1023 (~56 %) |
| Panel power `pp3300_edp_x` | GPIO 25 (actif haut), off-on delay 500 ms |
| HPD | GPIO 28 = `EDP_TX_HPD` (input) |

Dalle : **eDP** jusqu'à 1600p interne (CM1406 : 14" 1920×1200).

## Stratégie de mise en route (l'essentiel)

1. **UEFI GOP a déjà enlacé le lien eDP** (TVDPLL2, DVO, link training) :
   au premier plan on ne touche **pas** à eDP TX ni à DVO0.
2. On alimente mmsys/mutex/OVL0/RDMA0, on pose le routing et le mutex,
   on programme OVL0 layer 0 sur le framebuffer contigu du KMD.
3. Le miniport Mali (`drivers/gpu-mali/wddm/mali_display.c`) fait ce travail :
   ce bloc KMDF reste l'outil de diagnostic (`GUID_DEVINTERFACE_CM1406_DISPLAY`).
