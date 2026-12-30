// SPDX-License-Identifier: MIT
/*
 * mali_kmd_contract.h - ABI prive KMD <-> UMD/IICD Mesa (panvk/panfrost).
 *
 * L'UMD Mesa ne parle pas WDDM : il parle au KMD via DxgkDdiEscape
 * (private escape type 0x4D414C49 'MALI'). Ce header definit les opcodes
 * et structures echangées dans pEscape->pPrivateDriverData.
 *
 * Cote UMD (Mesa), le winsys Win-WDDM implemente kbase-equivalents :
 *   panfrost panfrost_open_device  -> Escape(MALI_ESC_OPEN)
 *   pan_kmod_map / alloc           -> Escape(MALI_ESC_ALLOC / MAP / UNMAP)
 *   panfrost job submission        -> DxgkDdiSubmitCommand (WDDM standard)
 *   fences                         -> Escape(MALI_ESC_FENCE)
 */

#ifndef _MALI_KMD_CONTRACT_H_
#define _MALI_KMD_CONTRACT_H_

#define MALI_ESCAPE_TYPE            0x4D414C49  /* 'MALI' */

/* Version du contrat (bump a chaque changement cassant) */
#define MALI_CONTRACT_VERSION       1

typedef enum _MALI_ESCAPE_OP {
    MALI_ESC_OPEN           = 1,    /* ouvre une session GPU (retourne session_id) */
    MALI_ESC_CLOSE          = 2,
    MALI_ESC_ALLOC          = 3,    /* alloue un objet GPU (VA + handle WDDM) */
    MALI_ESC_FREE           = 4,
    MALI_ESC_MAP            = 5,    /* mappe (VA, PA) dans la MMU AS0 */
    MALI_ESC_UNMAP          = 6,
    MALI_ESC_FENCE          = 7,    /* fence WRITE_VALUE : adresse + increment */
    MALI_ESC_QUERY          = 8,    /* caps GPU (id, cores, features) */
    MALI_ESC_PERFCNT        = 9     /* compteurs (panvk perf) - plus tard */
} MALI_ESCAPE_OP;

typedef struct _MALI_ESC_HEADER {
    UINT32  Op;
    UINT32  Version;
    UINT32  SessionId;
    UINT32  Reserved;
    /* structures op specifiques suivent */
} MALI_ESC_HEADER, *PMALI_ESC_HEADER;

typedef struct _MALI_QUERY_PARAMS {
    MALI_ESC_HEADER Hdr;
    UINT32  GpuId;          /* 0x9093 attendu */
    UINT32  Revision;
    UINT32  ShaderCores;
    UINT32  JobSlots;
    UINT32  ContractVersion;
} MALI_QUERY_PARAMS, *PMALI_QUERY_PARAMS;

typedef struct _MALI_ALLOC_PARAMS {
    MALI_ESC_HEADER Hdr;
    UINT64  Size;
    UINT64  Flags;          /* bit0 = GPU readable, bit1 = writable, bit2 = exec */
    UINT64  VmaOut;         /* VA GPU attribue (AS0) */
    UINT64  WddmHandleOut;  /* handle allocation WDDM (interop D3D) */
} MALI_ALLOC_PARAMS, *PMALI_ALLOC_PARAMS;

typedef struct _MALI_MAP_PARAMS {
    MALI_ESC_HEADER Hdr;
    UINT64  Vma;            /* VA GPU demande ; 0 = attribution automatique */
    UINT64  PhysicalAddress;/* physique contigue (VA systeme du KMD accepte) */
    UINT64  Size;
    UINT32  Memattr;        /* 0=NC, 1=WB, 2=passthrough */
    UINT32  Writable;
    UINT64  VmaOut;         /* out : VA GPU reellement attribue */
} MALI_MAP_PARAMS, *PMALI_MAP_PARAMS;

typedef struct _MALI_FENCE_PARAMS {
    MALI_ESC_HEADER Hdr;
    UINT64  SignalAddress;  /* adresse d'un bloc ALLOC */
    UINT64  SignalValue;
    UINT64  FenceIdOut;
} MALI_FENCE_PARAMS, *PMALI_FENCE_PARAMS;

/* Le job chain Valhall envoye par SubmitCommand :
 *   DmaBufferPhysicalAddress = descripteur de tache (64 octets, voir
 *   mali_hw.h) mis en page dans une allocation ALLOC avec flag exec.
 *   panvk produit les descripteurs via Mesa genxml v10 (pan_gen). */

#endif /* _MALI_KMD_CONTRACT_H_ */
