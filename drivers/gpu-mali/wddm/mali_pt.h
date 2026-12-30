// SPDX-License-Identifier: MIT
/*
 * mali_pt.h - Tables de pages AArch64 4K de la MMU interne du Mali-G57.
 *
 * Le quirk mainline GPU_QUIRK_FORCE_AARCH64_PGTABLE (patch mainline-mt8189-gpu)
 * impose ce format sur le MT8189 : AS_TRANSCFG_ADRMODE_AARCH64_4K.
 * Geometrie : L0 (4KB, 512 entrees de 8 octets) -> L1 -> L2 -> blocs 4KB.
 * VA 48 bits max (INA/OUTA configures dans AS_TRANSCFG).
 */

#ifndef _MALI_PT_H_
#define _MALI_PT_H_

#include <ntddk.h>

#define MALI_PT_L0_ENTRIES          512
#define MALI_PT_PAGE_SIZE           4096
#define MALI_PT_TABLE_ALIGN         4096
/* Un descripteur de table : ATTR(2) | ADDR[47:12] | NXN(2) | VALID(1) */
#define MALI_PT_DESC_VALID          0x1ull
#define MALI_PT_DESC_TABLE          0x3ull
#define MALI_PT_DESC_ADDR_MASK      0x0000fffffffff000ull
/* Blocs de niveau 2 (4KB) : ATTR[63:60] | ADDR[47:12] | perms... VALID */
#define MALI_PT_BLOCK_MEMATTR_SHIFT 60
#define MALI_PT_BLOCK_OW            (1ull << 56)   /* OW: 0=RO, 1=RW */
#define MALI_PT_BLOCK_AF            (1ull << 10)   /* Access flag */
#define MALI_PT_BLOCK_SH_SHIFT      8              /* SH: 0=NS, 2=OS, 3=IS */
#define MALI_PT_BLOCK_SH_OS         (2ull << 8)
#define MALI_PT_BLOCK_AP_SHIFT      6              /* AP: 0=RW, 1=RO */
#define MALI_PT_BLOCK_AP_RO         (1ull << 6)

/* Attributs memoire (ATTR field, memattr index) - correspond a
 * AS_MEMATTR / mair pour le PTW. On garde 3 classes : */
typedef enum _MALI_PT_MEMATTR {
    MaliPtMemattrUncached   = 0,    /* NC, partageable */
    MaliPtMemattrWriteback  = 1,    /* WB, partageable interne */
    MaliPtMemattrPassthrough= 2     /* l2 passthrough (device) */
} MALI_PT_MEMATTR;

typedef struct _MALI_PAGE_TABLE {
    /* Physique des pages de tables (chaque page = 4KB contigu) */
    PHYSICAL_ADDRESS    L0Phys;         /* table racine, 4KB */
    PHYSICAL_ADDRESS    L1Phys[16];     /* 16 tables L1 couvrant 512GB/... */
    ULONG               L1Count;
    /* Modele logiciel : tableaux d'entrees en memoire noyau */
    ULONG64             L0[1];          /* simplifie : 1 table L0 */
    ULONG64             L1[MALI_PT_L0_ENTRIES][MALI_PT_L0_ENTRIES >> 4]; /* reserve */
} MALI_PAGE_TABLE, *PMALI_PAGE_TABLE;

/* Version simple et sur : L0 -> L1 (512) -> L2 (512) -> 4K.
 * Un AS couvre au plus 512*512*4KB = 1GB par entree L0. On alloue les
 * tables L1/L2 a la demande. */

typedef struct _MALI_AS {
    PMDL                L0Mdl;                  /* racine 4KB, contigue */
    PMDL                L1Mdl[512];             /* allouees a la demande */
    /* Les entrees L2 vivent dans la page L1 -> une seule page 4KB par GB
     * ne suffit pas (512*512 entrees). Modelise en 2 niveaux logiciels :
     * L1 pointe vers des pages L2 de 4KB allouees par 2MB. */
    PVOID               L2Shadow;               /* shadow logiciel (512*512*8 = 2MB, pool) */
    ULONG64             MappedBytes;
    KGUARDED_MUTEX      Lock;
} MALI_AS, *PMALI_AS;

NTSTATUS MaliPtInit(OUT PMALI_AS *As);
VOID     MaliPtCleanup(IN OUT PMALI_AS *As);

/* Mappe une plage physique contigue (deja allouee par le KMD) dans le AS.
 * addrPhys doit etre aligne 4KB ; size multiple de 4KB. */
NTSTATUS MaliPtMap(IN PMALI_AS As,
                   IN UINT64 VaBase,
                   IN PHYSICAL_ADDRESS PhysBase,
                   IN SIZE_T Size,
                   IN MALI_PT_MEMATTR Memattr,
                   IN BOOLEAN Writable,
                   IN BOOLEAN Shareable);

/* Mappe un MDL (pages dispersees) page par page dans le AS.
 * Retourne le VA GPU alloue dans VaOut. */
NTSTATUS MaliPtMapMdl(IN PMALI_AS As,
                      IN UINT64 VaBase,
                      IN PMDL Mdl,
                      IN MALI_PT_MEMATTR Memattr,
                      IN BOOLEAN Writable,
                      IN BOOLEAN Shareable);

/* Applique les tables dans le GPU : AS_TRANSTAB + AS_TRANSCFG + UPDATE. */
NTSTATUS MaliPtInstall(IN PMALI_AS As,
                       IN ULONG AddressSpace,
                       IN BOOLEAN ForceAarch64Pgtbl,
                       IN PUCHAR MmioBase);

/* Flush : AS_CMD_FLUSH_PT + attente AS_STATUS actif == 0 */
VOID MaliPtFlush(IN ULONG AddressSpace, IN PUCHAR MmioBase);

#endif /* _MALI_PT_H_ */
