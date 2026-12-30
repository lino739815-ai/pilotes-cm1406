// SPDX-License-Identifier: MIT
/*
 * mali_hw.h - Carte des registres du bloc GPU du CM1406 (MT8189 / Mali-G57 MC2)
 *
 * Valeurs extraites des sources mainline Linux (panfrost, quigon/tarkin DTS,
 * patches mainline-mt8189-gpu) et du ChromeOS 6.6 (skywalker). Ce sont des
 * constantes MATERIELLES (offsets de registres, IDs), pas du code GPL copie.
 *
 * GPU : ARM Mali-G57 MC2, architecture Valhall "JM" (Job Manager, pas CSF).
 * Le port mainline le declare  compatible = "mediatek,mt8189-mali",
 * "arm,mali-valhall-jm"  avec le quirk GPU_QUIRK_FORCE_AARCH64_PGTABLE :
 * la MMU interne du GPU travaille en tables de pages AArch64 4K.
 */

#ifndef _MALI_HW_H_
#define _MALI_HW_H_

/* ============================================================
 * Plateforme MT8189 (CM1406, Google tarkin)
 * ============================================================ */

/* Fenetre MMIO du GPU : reg = <0 0x13000000 0 0x4000> (tarkin-mainline.dts) */
#define MALI_GPU_MMIO_PHYS          0x13000000ULL
#define MALI_GPU_MMIO_SIZE          0x4000

/* IRQ GIC SPI, level-high (tarkin-mainline.dts) :
 *   job  = GIC_SPI 271
 *   mmu  = GIC_SPI 270
 *   gpu  = GIC_SPI 269
 * Le UEFI/GIC route SPI n vers la ligne (n+32). Le KMD reçoit une ligne
 * (desc->InterruptLevel) câblée par le DSDT ACPI ; le mapping réel est
 * lu depuis DXGKARG_QUERYADAPTERINFO / CM_PARTIAL_RESOURCE_DESCRIPTOR.
 * Les valeurs GIC servent de référence et au diagnostic. */
#define MALI_GIC_SPI_JOB            271
#define MALI_GIC_SPI_MMU            270
#define MALI_GIC_SPI_GPU            269

/* Horloge et alimentation :
 *   mfgcfg   : 0x13fbf000 (0x1000), dans le domaine MFG1
 *   gate     : CLK_MFG_BG3D, set 0x4 / clr 0x8 / sta 0x0, shift 0
 *   PLL      : MFGPLL dans apmixedsys ; mux parent CLK_TOP_MFG_REF_SEL
 *   domaines : MFG0 -> MFG1 -> {MFG2 (core0), MFG3 (core1)}
 *   supply   : mt6359_vproc1_buck_reg (mali-supply)
 * Sur Windows ces blocs ne sont pas gérés par un framework clk : on
 * programme mfgcfg directement et on laisse l'UEFI/SPM en état, tant que
 * le DSDT n'a pas été relevé (tools/dsdt-dump.ps1). */
#define MALI_MFGCFG_PHYS            0x13fbf000ULL
#define MALI_MFGCFG_SIZE            0x1000

#define MFGCFG_CG_STA               0x0     /* status des gates */
#define MFGCFG_CG_SET               0x4     /* ouvrir (debloquer) le gate */
#define MFGCFG_CG_CLR               0x8     /* fermer le gate */
#define MFGCFG_BG3D_SHIFT           0       /* CLK_MFG_BG3D */

/* Protection de bus MFG1 : etape EMI/GALS dans emicfg_ao_mem (0x10270000).
 * Sans elle, apres un suspend le bus MFG revient non protege et le premier
 * acces display/GPU fait un SError (commentaire tarkin-mainline.dts). */
#define MT8189_EMICFG_AO_MEM_PHYS   0x10270000ULL

/* ID produit lu dans GPU_ID : valeur constatee sur la carte (0x9093). */
#define MALI_EXPECTED_GPU_ID        0x9093

/* ============================================================
 * Registres GPU (bloc GPU_CONTROL) - interface Valhall JM
 * ============================================================ */

#define GPU_ID                      0x0000  /* (RO) version : major<<16 | minor<<8 | rev ; produit (statut) bits 8..15 du champ produit */
#define GPU_L2_FEATURES             0x0004
#define GPU_TILER_FEATURES         0x0008
#define GPU_MEM_FEATURES            0x000c  /* LPAE / VA bits */
#define GPU_MMU_FEATURES            0x0010
#define GPU_AS_PRESENT              0x0018  /* address spaces presentes */
#define GPU_JS_PRESENT              0x001c  /* job slots presents */

#define GPU_INT_RAWSTAT             0x0020
#define GPU_INT_CLEAR               0x0024
#define GPU_INT_MASK                0x0028
#define GPU_INT_STAT                0x002c
#define GPU_CMD                     0x0030
#define GPU_STATUS                  0x0034
#define GPU_LATEST_FLUSH_ID         0x0038
#define GPU_FAULT_STATUS            0x003c
#define GPU_FAULT_ADDRESS_LO        0x0040
#define GPU_FAULT_ADDRESS_HI        0x0044

#define GPU_PWR_KEY                 0x0050  /* (WO) cle d'unlock du gestionnaire d'alim */
#define GPU_PWR_UNLOCK_KEY          0x2968A819u
#define GPU_PWR_OVERRIDE0           0x0054
#define GPU_PWR_OVERRIDE1           0x0058

#define GPU_COHERENCY_FEATURES      0x0300
#define GPU_COHERENCY_ENABLE        0x0304
#define COHERENCY_NONE              31

#define GPU_THREAD_MAX_THREADS      0x00a0
#define GPU_THREAD_MAX_WORKGROUP    0x00a4
#define GPU_THREAD_FEATURES         0x00ac
#define GPU_TEXTURE_FEATURES(n)     (0x00b0 + ((n) * 4))
#define GPU_JS_FEATURES(n)          (0x00c0 + ((n) * 4))

#define GPU_SHADER_PRESENT_LO       0x0100
#define GPU_SHADER_PRESENT_HI       0x0104
#define GPU_TILER_PRESENT_LO        0x0110
#define GPU_TILER_PRESENT_HI        0x0114
#define GPU_L2_PRESENT_LO           0x0120
#define GPU_L2_PRESENT_HI           0x0124
#define GPU_STACK_PRESENT_LO        0x0e00
#define GPU_STACK_PRESENT_HI        0x0e04

#define GPU_L2_MMU_CONFIG           0x0f0c

/* Interruptions GPU */
#define GPU_IRQ_FAULT               (1u << 0)
#define GPU_IRQ_MULTIPLE_FAULT      (1u << 7)
#define GPU_IRQ_RESET_COMPLETED     (1u << 8)
#define GPU_IRQ_POWER_CHANGED       (1u << 9)
#define GPU_IRQ_POWER_CHANGED_ALL   (1u << 10)
#define GPU_IRQ_CLEAN_CACHES_DONE   (1u << 17)
#define GPU_IRQ_MASK_ALL            (GPU_IRQ_FAULT | GPU_IRQ_MULTIPLE_FAULT | \
                                     GPU_IRQ_RESET_COMPLETED | GPU_IRQ_POWER_CHANGED | \
                                     GPU_IRQ_POWER_CHANGED_ALL | GPU_IRQ_CLEAN_CACHES_DONE)
#define GPU_IRQ_MASK_ERROR          (GPU_IRQ_FAULT | GPU_IRQ_MULTIPLE_FAULT)

/* Commandes GPU */
#define GPU_CMD_SOFT_RESET          0x01
#define GPU_CMD_HARD_RESET          0x02
#define GPU_CMD_CLEAN_INV_CACHES    0x08

/* ============================================================
 * Job Manager (JS) - base 0x1800, slot 0x80
 * ============================================================ */

#define JS_BASE                     0x1800
#define JS_SLOT_STRIDE              0x80
#define JSn(n, r)                   (JS_BASE + ((n) * JS_SLOT_STRIDE) + (r))

#define JS_HEAD_LO(n)               JSn(n, 0x00)
#define JS_HEAD_HI(n)               JSn(n, 0x04)
#define JS_TAIL_LO(n)               JSn(n, 0x08)
#define JS_TAIL_HI(n)               JSn(n, 0x0c)
#define JS_AFFINITY_LO(n)           JSn(n, 0x10)
#define JS_AFFINITY_HI(n)           JSn(n, 0x14)
#define JS_CONFIG(n)                JSn(n, 0x18)
#define JS_COMMAND(n)               JSn(n, 0x20)
#define JS_STATUS(n)                JSn(n, 0x24)
#define JS_HEAD_NEXT_LO(n)          JSn(n, 0x40)
#define JS_HEAD_NEXT_HI(n)          JSn(n, 0x44)
#define JS_AFFINITY_NEXT_LO(n)      JSn(n, 0x50)
#define JS_AFFINITY_NEXT_HI(n)      JSn(n, 0x54)
#define JS_CONFIG_NEXT(n)           JSn(n, 0x58)
#define JS_COMMAND_NEXT(n)          JSn(n, 0x60)
#define JS_FLUSH_ID_NEXT(n)         JSn(n, 0x70)

/* JS_CONFIG */
#define JS_CONFIG_START_FLUSH_CLEAN_INV  (3u << 8)
#define JS_CONFIG_START_MMU              (1u << 10)
#define JS_CONFIG_JOB_CHAIN_FLAG         (1u << 11)
#define JS_CONFIG_END_FLUSH_CLEAN        (1u << 12)
#define JS_CONFIG_ENABLE_FLUSH_REDUCTION (1u << 14)
#define JS_CONFIG_DISABLE_DESC_WR_BK     (1u << 15)
#define JS_CONFIG_THREAD_PRI(n)          ((n) << 16)

/* JS_COMMAND */
#define JS_CMD_NOP                  0x00
#define JS_CMD_START                0x01
#define JS_CMD_SOFT_STOP            0x02
#define JS_CMD_HARD_STOP            0x03

/* ============================================================
 * MMU interne du GPU - MMU_INT base 0x2000, AS base 0x2400, stride 0x100
 * (Valhall : MMU_BASE 0x2400 ; sur Bifrost ancien c'etait 0x2000)
 * ============================================================ */

#define MMU_INT_RAWSTAT             0x2000
#define MMU_INT_CLEAR               0x2004
#define MMU_INT_MASK                0x2008
#define MMU_INT_STAT                0x200c
#define MMU_INT_EMPTY_ALL           0xffffffffu

#define MMU_AS_BASE                 0x2400
#define MMU_AS_STRIDE               0x100
#define MMU_ASn(n, r)               (MMU_AS_BASE + ((n) * MMU_AS_STRIDE) + (r))

#define AS_TRANSTAB_LO(n)           MMU_ASn(n, 0x00)
#define AS_TRANSTAB_HI(n)           MMU_ASn(n, 0x04)
#define AS_MEMATTR_LO(n)            MMU_ASn(n, 0x08)
#define AS_MEMATTR_HI(n)            MMU_ASn(n, 0x0c)
#define AS_LOCKADDR_LO(n)           MMU_ASn(n, 0x10)
#define AS_LOCKADDR_HI(n)           MMU_ASn(n, 0x14)
#define AS_COMMAND(n)               MMU_ASn(n, 0x18)
#define AS_FAULTSTATUS(n)           MMU_ASn(n, 0x1c)
#define AS_FAULTADDRESS_LO(n)       MMU_ASn(n, 0x20)
#define AS_FAULTADDRESS_HI(n)       MMU_ASn(n, 0x24)
#define AS_STATUS(n)                MMU_ASn(n, 0x28)
#define AS_TRANSCFG_LO(n)           MMU_ASn(n, 0x30)
#define AS_TRANSCFG_HI(n)           MMU_ASn(n, 0x34)

/* AS_COMMAND */
#define AS_CMD_NOP                  0x00
#define AS_CMD_UPDATE               0x01
#define AS_CMD_LOCK                 0x02
#define AS_CMD_UNLOCK               0x03
#define AS_CMD_FLUSH_PT             0x04

/* AS_TRANSCFG : le quirk mainline FORCE_AARCH64_PGTABLE impose AARCH64_4K */
#define AS_TRANSCFG_ADRMODE_AARCH64_4K  (6u << 0)
#define AS_TRANSCFG_INA_BITS(x)         ((x) << 6)
#define AS_TRANSCFG_OUTA_BITS(x)        ((x) << 14)
#define AS_TRANSCFG_PTW_MEMATTR_NC      (1u << 24)
#define AS_TRANSCFG_PTW_SH_OS           (2u << 28)
#define AS_TRANSCFG_PTW_RA              (1u << 30)

/* AS_STATUS / AS_FAULTSTATUS */
#define AS_STATUS_AS_ACTIVE         0x01
#define AS_FAULTSTATUS_ACCESS_TYPE_MASK  (0x3 << 8)

/* ============================================================
 * Descripteurs de tache Valhall JM (job chain) - 64 octets
 * ============================================================ */

#define MALI_JOB_DESC_SIZE          64

/* Bits communs de JOB_DESCRIPTOR_HEADER[0] */
#define MALI_JOB_TYPE_NULL          0x0
#define MALI_JOB_TYPE_WRITE_VALUE   0x1
#define MALI_JOB_TYPE_CACHE_FLUSH   0x2
#define MALI_JOB_TYPE_FRAGMENT      0x4
#define MALI_JOB_TYPE_TILER         0x5

#define MALI_JOB_EXCEPTION_SHIFT    0   /* octet 0 bits 0..7 */
#define MALI_JOB_FAULT_SHIFT        8   /* octet 0 bits 8..15 (fault status attendu 0) */
#define MALI_JOB_TYPE_SHIFT         16
#define MALI_JOB_TYPE_MASK          (0xfu << MALI_JOB_TYPE_SHIFT)
#define MALI_JOB_ENDIANNESS_SHIFT   20
#define MALI_JOB_BARRIER            (1u << 30)
#define MALI_JOB_STATE_ALLOWED      (1u << 31)

/* WRITE_VALUE job : restaure/propage une valeur en memoire (utilise pour
 * les fences) - d3-6 : address, value, type. */
#define MALI_WRITE_VALUE_TYPE_NONE  0
#define MALI_WRITE_VALUE_TYPE_ADD   1

#endif /* _MALI_HW_H_ */
