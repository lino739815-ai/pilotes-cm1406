// SPDX-License-Identifier: MIT
/*
 * disp_hw.h - Registres du chemin display MT8189 (valeurs mainline quigon).
 * Ce pilote KMDF reste DIagnostIQUE : il lit l'identite du chemin et expose
 * GUID_DEVINTERFACE_CM1406_DISPLAY. Le scanout reel vit dans le miniport
 * Mali (drivers/gpu-mali/wddm/mali_display.c).
 */

#ifndef _DISP_HW_H_
#define _DISP_HW_H_

/* fenetres MMIO (reg du quigon-display.dtsi) */
#define MT8189_DISP_PWM0_BASE       0x1100e000ULL
#define MT8189_EDP_TX_BASE          0x11b70000ULL   /* 0x14000 */
#define MT8189_EDP_TX2_BASE         0x11e10000ULL   /* 0x1500 */
#define MT8189_MMSYS_BASE           0x14000000ULL
#define MT8189_MUTEX_BASE           0x14001000ULL
#define MT8189_OVL0_BASE            0x14002000ULL
#define MT8189_RDMA0_BASE           0x14006000ULL
#define MT8189_DVO0_BASE            0x14017000ULL
#define MT8189_MMINFRA_BASE         0x1e800000ULL
#define MT8189_MFGCFG_BASE          0x13fbf000ULL

/* IRQ GIC SPI */
#define MT8189_IRQ_DISP_PWM0        471
#define MT8189_IRQ_EDP_TX           380
#define MT8189_IRQ_MUTEX0           332
#define MT8189_IRQ_OVL0             302
#define MT8189_IRQ_RDMA0            308
#define MT8189_IRQ_DVO0             325

#endif /* _DISP_HW_H_ */
