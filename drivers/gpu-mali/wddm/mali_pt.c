// SPDX-License-Identifier: MIT
/*
 * mali_pt.c - Construction et installation des tables AArch64 4K pour la
 * MMU interne du Mali-G57 (MT8189). Les pages de tables doivent etre
 * physiquement contigues et alignees 4KB : on passe par
 * MmAllocateContiguousMemorySpecifyCache. Le shadow logiciel (L2) vit dans
 * le pool noyau et est recopie dans les pages physiques a chaque map.
 */

#include <ntddk.h>
#include "mali_pt.h"
#include "mali_hw.h"

typedef struct _MALI_PT_L2_PAGE {
    PMDL            Mdl;            /* page physique 4KB */
    ULONG64         Vr[512];        /* shadow logiciel */
    BOOLEAN         Dirty;
} MALI_PT_L2_PAGE, *PMALI_PT_L2_PAGE;

typedef struct _MALI_PT_IMPL {
    PMDL                L0Mdl;
    PVOID               L0Va;
    PHYSICAL_ADDRESS    L0Phys;
    PMDL                L1Mdl;      /* 1 page L1 (512 GB VA en AArch64 4K avec L0 entree 0) */
    PVOID               L1Va;
    PHYSICAL_ADDRESS    L1Phys;
    PMALI_PT_L2_PAGE    L2Pages[512];   /* 512 * 2MB = 1GB couvert */
    KGUARDED_MUTEX      Lock;
} MALI_PT_IMPL, *PMALI_PT_IMPL;

#define PT_OF(As)   ((PMALI_PT_IMPL)(As))

static VOID PtWriteDesc(PVOID TableVa, ULONG Index, ULONG64 Desc)
{
    volatile ULONG64 *p = (volatile ULONG64 *)TableVa;
    p[Index] = Desc;
}

static ULONG64 PtVaddrToIndex(UINT64 Va, OUT ULONG *L1Idx, OUT ULONG *L2Idx, OUT UINT64 *PageOff)
{
    /* Une seule entree L0 active : VA 0..1GB par table L1 (bit 38..30 = L0) */
    ULONG l0 = (ULONG)((Va >> 38) & 0x1ff);
    NT_ASSERT(l0 == 0);
    *L1Idx = (ULONG)((Va >> 29) & 0x1ff);       /* entree L1 = 1GB */
    *L2Idx = (ULONG)((Va >> 12) & 0x1ff);       /* entree L2 = 4KB */
    *PageOff = Va & 0xfff;
    return 0;
}

static NTSTATUS PtAllocTable(OUT PMDL *MdlOut, OUT PVOID *VaOut, OUT PHYSICAL_ADDRESS *PhysOut)
{
    PHYSICAL_ADDRESS low = {0}, high = {0}, skip = {0};
    PVOID va;
    PMDL mdl;

    low.QuadPart = 0;
    /* Tables sous 4GB : le descripteur L0/L1 du GPU accepte 48 bits mais
     * rester sous 4GB evite toute surprise de PTW. */
    high.QuadPart = 0xFFFFFFFF;
    va = MmAllocateContiguousMemorySpecifyCache(PAGE_SIZE, low, high, skip, MmCached);
    if (!va) {
        /* Repli : tout l'espace physique */
        high.QuadPart = ~0LL;
        va = MmAllocateContiguousMemorySpecifyCache(PAGE_SIZE, low, high, skip, MmCached);
        if (!va)
            return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlZeroMemory(va, PAGE_SIZE);
    mdl = IoAllocateMdl(va, PAGE_SIZE, FALSE, FALSE, NULL);
    if (!mdl) {
        MmFreeContiguousMemory(va);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    *PhysOut = MmGetPhysicalAddress(va);
    *MdlOut = mdl;
    *VaOut = va;
    return STATUS_SUCCESS;
}

NTSTATUS MaliPtInit(OUT PMALI_AS *As)
{
    PMALI_PT_IMPL impl;
    NTSTATUS st;

    impl = (PMALI_PT_IMPL)ExAllocatePool2(POOL_FLAG_NON_PAGED, sizeof(MALI_PT_IMPL), 'MPT0');
    if (!impl)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(impl, sizeof(*impl));

    st = PtAllocTable(&impl->L0Mdl, &impl->L0Va, &impl->L0Phys);
    if (!NT_SUCCESS(st)) {
        ExFreePoolWithTag(impl, 'MPT0');
        return st;
    }
    st = PtAllocTable(&impl->L1Mdl, &impl->L1Va, &impl->L1Phys);
    if (!NT_SUCCESS(st)) {
        MmFreeContiguousMemory(impl->L0Va);
        IoFreeMdl(impl->L0Mdl);
        ExFreePoolWithTag(impl, 'MPT0');
        return st;
    }
    /* L0[0] -> table L1 */
    PtWriteDesc(impl->L0Va, 0, impl->L1Phys.QuadPart | MALI_PT_DESC_TABLE);

    KeInitializeGuardedMutex(&impl->Lock);
    *As = (PMALI_AS)impl;
    return STATUS_SUCCESS;
}

VOID MaliPtCleanup(IN OUT PMALI_AS *As)
{
    PMALI_PT_IMPL impl = PT_OF(*As);
    ULONG i;

    if (!impl)
        return;
    for (i = 0; i < 512; i++) {
        if (impl->L2Pages[i]) {
            MmFreeContiguousMemory(impl->L2Pages[i]->Mdl->MappedSystemVa);
            IoFreeMdl(impl->L2Pages[i]->Mdl);
            ExFreePoolWithTag(impl->L2Pages[i], 'MPT1');
        }
    }
    MmFreeContiguousMemory(impl->L1Va);
    IoFreeMdl(impl->L1Mdl);
    MmFreeContiguousMemory(impl->L0Va);
    IoFreeMdl(impl->L0Mdl);
    ExFreePoolWithTag(impl, 'MPT0');
    *As = NULL;
}

static NTSTATUS MaliPtMapLocked(IN PMALI_PT_IMPL Impl,
                                IN UINT64 VaBase,
                                IN PHYSICAL_ADDRESS PhysBase,
                                IN SIZE_T Size,
                                IN MALI_PT_MEMATTR Memattr,
                                IN BOOLEAN Writable,
                                IN BOOLEAN Shareable);

NTSTATUS MaliPtMap(IN PMALI_AS As,
                   IN UINT64 VaBase,
                   IN PHYSICAL_ADDRESS PhysBase,
                   IN SIZE_T Size,
                   IN MALI_PT_MEMATTR Memattr,
                   IN BOOLEAN Writable,
                   IN BOOLEAN Shareable)
{
    PMALI_PT_IMPL impl = (PMALI_PT_IMPL)As;
    NTSTATUS st;

    KeAcquireGuardedMutex(&impl->Lock);
    st = MaliPtMapLocked(impl, VaBase, PhysBase, Size, Memattr, Writable, Shareable);
    KeReleaseGuardedMutex(&impl->Lock);
    return st;
}

static NTSTATUS MaliPtMapLocked(IN PMALI_PT_IMPL Impl,
                                IN UINT64 VaBase,
                                IN PHYSICAL_ADDRESS PhysBase,
                                IN SIZE_T Size,
                                IN MALI_PT_MEMATTR Memattr,
                                IN BOOLEAN Writable,
                                IN BOOLEAN Shareable)
{
    PMALI_PT_IMPL impl = Impl;
    NTSTATUS st = STATUS_SUCCESS;
    SIZE_T mapped = 0;
    ULONG i;
    ULONG64 attr = (ULONG64)Memattr << MALI_PT_BLOCK_MEMATTR_SHIFT;

    if (!Writable)
        attr |= MALI_PT_BLOCK_AP_RO;
    if (Shareable)
        attr |= MALI_PT_BLOCK_SH_OS;
    if ((VaBase & 0xfff) || (PhysBase.QuadPart & 0xfff) || (Size & 0xfff))
        return STATUS_INVALID_PARAMETER;

    while (mapped < Size) {
        UINT64 va = VaBase + mapped;
        UINT64 pa = PhysBase.QuadPart + mapped;
        ULONG l1Idx, l2Idx;
        UINT64 off;
        PMALI_PT_L2_PAGE page;

        PtVaddrToIndex(va, &l1Idx, &l2Idx, &off);

        page = impl->L2Pages[l1Idx];
        if (!page) {
            PVOID l2Va;
            PHYSICAL_ADDRESS l2Phys;
            page = (PMALI_PT_L2_PAGE)ExAllocatePool2(POOL_FLAG_NON_PAGED,
                                                     sizeof(MALI_PT_L2_PAGE), 'MPT1');
            if (!page) { st = STATUS_INSUFFICIENT_RESOURCES; break; }
            RtlZeroMemory(page, sizeof(*page));
            st = PtAllocTable(&page->Mdl, &l2Va, &l2Phys);
            if (!NT_SUCCESS(st)) {
                ExFreePoolWithTag(page, 'MPT1');
                break;
            }
            /* entree L1 -> table L2 */
            PtWriteDesc(impl->L1Va, l1Idx, l2Phys.QuadPart | MALI_PT_DESC_TABLE);
            impl->L2Pages[l1Idx] = page;
        }
        /* Bloc L2 4KB */
        impl->L2Pages[l1Idx]->Vr[l2Idx] =
            attr | pa | MALI_PT_BLOCK_AF | MALI_PT_DESC_VALID;
        impl->L2Pages[l1Idx]->Dirty = TRUE;
        mapped += 0x1000;
    }
    /* Recopie des pages sales dans la memoire physique des tables */
    for (i = 0; i < 512; i++) {
        if (impl->L2Pages[i] && impl->L2Pages[i]->Dirty) {
            RtlCopyMemory(impl->L2Pages[i]->Mdl->MappedSystemVa,
                          impl->L2Pages[i]->Vr, 4096);
            impl->L2Pages[i]->Dirty = FALSE;
        }
    }
    return st;
}

NTSTATUS MaliPtInstall(IN PMALI_AS As,
                       IN ULONG AddressSpace,
                       IN BOOLEAN ForceAarch64Pgtbl,
                       IN PUCHAR MmioBase)
{
    PMALI_PT_IMPL impl = (PMALI_PT_IMPL)As;
    volatile ULONG32 *mmio = (volatile ULONG32 *)MmioBase;
    ULONG64 transcfg;

    UNREFERENCED_PARAMETER(ForceAarch64Pgtbl); /* toujours AArch64 4K sur MT8189 */

    /* AS_TRANSTAB : adresse L0 | ADRMODE_TABLE (3) | READ_INNER | SHARE_OUTER
     * (meme encodage que panfrost pour le format AArch64) */
    mmio[AS_TRANSTAB_LO(AddressSpace) / 4] = (ULONG32)(impl->L0Phys.QuadPart & 0xffffffff);
    mmio[AS_TRANSTAB_HI(AddressSpace) / 4] = (ULONG32)(impl->L0Phys.QuadPart >> 32);

    transcfg = AS_TRANSCFG_ADRMODE_AARCH64_4K
             | AS_TRANSCFG_INA_BITS(48)
             | AS_TRANSCFG_OUTA_BITS(40)      /* PhysBase 40 bits sur ce SoC */
             | AS_TRANSCFG_PTW_MEMATTR_NC
             | AS_TRANSCFG_PTW_SH_OS
             | AS_TRANSCFG_PTW_RA;
    mmio[AS_TRANSCFG_LO(AddressSpace) / 4] = (ULONG32)(transcfg & 0xffffffff);
    mmio[AS_TRANSCFG_HI(AddressSpace) / 4] = (ULONG32)(transcfg >> 32);

    /* UPDATE : le GPU relit TRANSTAB/TRANSCFG */
    mmio[AS_COMMAND(AddressSpace) / 4] = AS_CMD_UPDATE;
    /* attente courte de desactivation du AS */
    for (ULONG spin = 0; spin < 100000; spin++) {
        if (!(mmio[AS_STATUS(AddressSpace) / 4] & AS_STATUS_AS_ACTIVE))
            break;
    }
    return STATUS_SUCCESS;
}

NTSTATUS MaliPtMapMdl(IN PMALI_AS As,
                      IN UINT64 VaBase,
                      IN PMDL Mdl,
                      IN MALI_PT_MEMATTR Memattr,
                      IN BOOLEAN Writable,
                      IN BOOLEAN Shareable)
{
    PMALI_PT_IMPL impl = (PMALI_PT_IMPL)As;
    NTSTATUS st = STATUS_SUCCESS;
    ULONG i, npages = (Mdl->ByteCount + PAGE_SIZE - 1) >> PAGE_SHIFT;
    PPFN_NUMBER pages = (PPFN_NUMBER)(Mdl + 1);

    KeAcquireGuardedMutex(&impl->Lock);
    for (i = 0; i < npages; i++) {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = (LONGLONG)pages[i];
        pa.QuadPart <<= PAGE_SHIFT;
        st = MaliPtMapLocked(impl, VaBase + (UINT64)i * PAGE_SIZE, pa,
                             PAGE_SIZE, Memattr, Writable, Shareable);
        if (!NT_SUCCESS(st))
            break;
    }
    KeReleaseGuardedMutex(&impl->Lock);
    return st;
}

VOID MaliPtFlush(IN ULONG AddressSpace, IN PUCHAR MmioBase)
{
    volatile ULONG32 *mmio = (volatile ULONG32 *)MmioBase;
    mmio[AS_COMMAND(AddressSpace) / 4] = AS_CMD_FLUSH_PT;
    for (ULONG spin = 0; spin < 100000; spin++) {
        if (!(mmio[AS_STATUS(AddressSpace) / 4] & AS_STATUS_AS_ACTIVE))
            break;
    }
}
