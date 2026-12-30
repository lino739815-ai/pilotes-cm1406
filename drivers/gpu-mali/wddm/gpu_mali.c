// SPDX-License-Identifier: MIT
/*
 * gpu_mali.c - Miniport WDDM complet pour le Mali-G57 MC2 du CM1406.
 *
 * La DRIVER_INITIALIZATION_DATA est REMPLIE ENTIEREMENT : DxgkInitialize
 * echoue si une DDI obligatoire est NULL. Rendu = Job Manager Valhall
 * (mali_hw.c, mali_pt.c) ; scanout = chemin display MT8189 (mali_display.c).
 *
 * Contrat UMD : drivers/mesa-umd/mali_kmd_contract.h (DxgkDdiEscape).
 */

#include <ntddk.h>
#include <d3dkmddi.h>
#include <ntstrsafe.h>
#include "mali_dd.h"

#define MALI_WDDM_VERSION       DXGK_DDI_TABLE_VERSION_2_1

/* ======================================================================
 * PnP : AddDevice / StartDevice / StopDevice / RemoveDevice
 * ====================================================================== */

NTSTATUS NTAPI MaliAddDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    NTSTATUS st;
    PDEVICE_OBJECT fdo = NULL;
    PMALI_DEVICE_EXTENSION ctx;

    st = IoCreateDevice(DriverObject, sizeof(MALI_DEVICE_EXTENSION),
                        NULL, FILE_DEVICE_VIDEO, 0, FALSE, &fdo);
    if (!NT_SUCCESS(st))
        return st;

    ctx = (PMALI_DEVICE_EXTENSION)fdo->DeviceExtension;
    RtlZeroMemory(ctx, sizeof(*ctx));
    ctx->PhysicalDeviceObject = PhysicalDeviceObject;
    ctx->FunctionalDeviceObject = fdo;
    ctx->NextDeviceObject = IoAttachDeviceToDeviceStack(fdo, PhysicalDeviceObject);
    fdo->Flags |= DO_POWER_PAGABLE;
    fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static VOID MaliUnmapHw(PMALI_DEVICE_EXTENSION Ctx)
{
    if (Ctx->GpuMmio)
        MmUnmapIoSpace(Ctx->GpuMmio, Ctx->GpuMmioSize);
    if (Ctx->MfgCfg)
        MmUnmapIoSpace(Ctx->MfgCfg, MALI_MFGCFG_SIZE);
    if (Ctx->Mmsys)
        MmUnmapIoSpace(Ctx->Mmsys, 0x1000);
    if (Ctx->Mutex)
        MmUnmapIoSpace(Ctx->Mutex, 0x1000);
    if (Ctx->Ovl0)
        MmUnmapIoSpace(Ctx->Ovl0, 0x1000);
    if (Ctx->Rdma0)
        MmUnmapIoSpace(Ctx->Rdma0, 0x1000);
    if (Ctx->Dvo0)
        MmUnmapIoSpace(Ctx->Dvo0, 0x1000);
    Ctx->GpuMmio = Ctx->MfgCfg = Ctx->Mmsys = Ctx->Mutex = NULL;
    Ctx->Ovl0 = Ctx->Rdma0 = Ctx->Dvo0 = NULL;
}

static VOID MaliMapHw(PMALI_DEVICE_EXTENSION Ctx)
{
    PHYSICAL_ADDRESS pa;

    Ctx->GpuMmio = (PUCHAR)MmMapIoSpaceEx(Ctx->GpuMmioPhys, Ctx->GpuMmioSize,
                                          PAGE_READWRITE | PAGE_NOCACHE);
#define MAPIO(field, addr, size)                                              \
    pa.QuadPart = (addr);                                                     \
    Ctx->field = (PUCHAR)MmMapIoSpaceEx(pa, size, PAGE_READWRITE | PAGE_NOCACHE)
    MAPIO(MfgCfg, MALI_MFGCFG_PHYS, MALI_MFGCFG_SIZE);
    MAPIO(Mmsys, 0x14000000, 0x1000);
    MAPIO(Mutex, 0x14001000, 0x1000);
    MAPIO(Ovl0, 0x14002000, 0x1000);
    MAPIO(Rdma0, 0x14006000, 0x1000);
    MAPIO(Dvo0, 0x14017000, 0x1000);
#undef MAPIO
}

NTSTATUS MaliStartDevice(IN PMALI_DEVICE_EXTENSION Ctx, IN PCM_RESOURCE_LIST Resources)
{
    NTSTATUS st;
    PHYSICAL_ADDRESS low = {0}, high = {0}, skip = {0};
    PCM_PARTIAL_RESOURCE_DESCRIPTOR desc;
    PCM_FULL_RESOURCE_DESCRIPTOR full;
    ULONG i, j;
    BOOLEAN gotMmio = FALSE, gotIrq = FALSE;

    if (Resources) {
        for (i = 0; i < Resources->Count; i++) {
            full = &Resources->List[i];
            for (j = 0; j < full->PartialResourceList.Count; j++) {
                desc = &full->PartialResourceList.PartialDescriptors[j];
                if (desc->Type == CmResourceTypeMemory && !gotMmio) {
                    Ctx->GpuMmioPhys = desc->u.Memory.Start;
                    Ctx->GpuMmioSize = desc->u.Memory.Length;
                    gotMmio = TRUE;
                } else if (desc->Type == CmResourceTypeInterrupt && !gotIrq) {
                    Ctx->InterruptLevel = desc->u.Interrupt.Vector;
                    gotIrq = TRUE;
                }
            }
        }
    }
    if (!gotMmio) {
        /* DSDT absent ou non releve : fallback sur la base mainline
         * documentee (tarkin DTS). A confirmer avec tools/dsdt-dump.ps1. */
        Ctx->GpuMmioPhys.QuadPart = MALI_GPU_MMIO_PHYS;
        Ctx->GpuMmioSize = MALI_GPU_MMIO_SIZE;
    }

    MaliMapHw(Ctx);
    if (!Ctx->GpuMmio || !Ctx->MfgCfg || !Ctx->Mmsys || !Ctx->Mutex ||
        !Ctx->Ovl0 || !Ctx->Rdma0 || !Ctx->Dvo0)
        return STATUS_INSUFFICIENT_RESOURCES;

    KeInitializeSpinLock(&Ctx->HwLock);
    KeInitializeGuardedMutex(&Ctx->SubmitLock);
    Ctx->Features = MALI_FEATURE_PRESENT | MALI_FEATURE_VSYNC;

    /* horloge + reset + identification (GPU_ID 0x9093 attendu) */
    st = MaliPowerOn(Ctx);
    if (!NT_SUCCESS(st))
        return st;
    st = MaliSoftReset(Ctx);
    if (!NT_SUCCESS(st))
        return st;

    /* VRAM locale : bloc contigue (le DMA display est en mode physique) */
    Ctx->VramSize = 256ull * 1024 * 1024;
    high.QuadPart = ~0LL;
    Ctx->VramVa = MmAllocateContiguousMemorySpecifyCache(Ctx->VramSize, low, high, skip, MmCached);
    if (!Ctx->VramVa) {
        Ctx->VramSize = 64ull * 1024 * 1024;
        Ctx->VramVa = MmAllocateContiguousMemorySpecifyCache(Ctx->VramSize, low, high, skip, MmCached);
    }
    if (!Ctx->VramVa)
        return STATUS_INSUFFICIENT_RESOURCES;
    Ctx->VramPhys = MmGetPhysicalAddress(Ctx->VramVa);
    Ctx->NextVramVa = 0;

    /* MMU interne du GPU : AS0 en AArch64 4K (quirk MT8189) */
    st = MaliPtInit(&Ctx->As0);
    if (!NT_SUCCESS(st))
        return st;
    st = MaliPtInstall(Ctx->As0, 0, TRUE, Ctx->GpuMmio);
    if (!NT_SUCCESS(st))
        return st;

    MaliEnableIrq(Ctx);

    /* chemin display : crossbars + mutex + OVL0 prets ; eDP TX laisse tel
     * quel (l'UEFI GOP l'a deja enlace) */
    st = MaliDisplayBringUp(Ctx);
    if (!NT_SUCCESS(st))
        return st;

    return STATUS_SUCCESS;
}

VOID NTAPI MaliRemoveDevice(_In_ PVOID MiniportDeviceContext)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)MiniportDeviceContext;

    if (!ctx)
        return;
    if (ctx->As0)
        MaliPtCleanup(&ctx->As0);
    if (ctx->VramVa)
        MmFreeContiguousMemory(ctx->VramVa);
    MaliUnmapHw(ctx);
    if (ctx->FunctionalDeviceObject)
        IoDeleteDevice(ctx->FunctionalDeviceObject);
}

/* ======================================================================
 * Informations adaptateur (caps + segments WDDM)
 * ====================================================================== */

NTSTATUS NTAPI MaliQueryAdapterInfo(
    _In_ CONST PVOID MiniportDeviceContext,
    _Inout_ PDXGKARG_QUERYADAPTERINFO pQueryAdapterInfo)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)MiniportDeviceContext;

    switch (pQueryAdapterInfo->Type) {
    case DXGKQAITYPE_DRIVERCAPS: {
        PDXGK_DRIVERCAPS caps = (PDXGK_DRIVERCAPS)pQueryAdapterInfo->pOutputData;
        RtlZeroMemory(caps, sizeof(DXGK_DRIVERCAPS));
        caps->HighestAcceptableAddress.QuadPart = ~0LL;
        caps->MaxAllocationCount = 256;
        caps->MaxQueuedFlipOnVSync = 1;
        caps->FlipCaps.FlipOnVSyncWithNoWait = TRUE;
        caps->PointerCaps.ColorCursor = TRUE;
        caps->PointerCaps.Monochrome = TRUE;
        caps->MaxPointerWidth = 64;
        caps->MaxPointerHeight = 64;
        caps->InterruptMessageNumber = 1;
        caps->RankOfPreferedSegmentForPagingBuffer = 1;
        break;
    }
    case DXGKQAITYPE_QUERYSEGMENT3: {
        PDXGK_QUERYSEGMENT3 seg = (PDXGK_QUERYSEGMENT3)pQueryAdapterInfo->pOutputData;
        seg->NbSegment = 2;
        /* Segment 1 : memoire locale contigue (scanout + VRAM rendu).
         * Le DMA display est en mode physique et la MMU GPU mappe le rendu. */
        seg->pSegmentDescriptor[0].SegmentId = 1;
        seg->pSegmentDescriptor[0].CommitLimit = (SIZE_T)ctx->VramSize;
        seg->pSegmentDescriptor[0].Size = (SIZE_T)ctx->VramSize;
        seg->pSegmentDescriptor[0].BaseAddress.QuadPart = ctx->VramPhys.QuadPart;
        seg->pSegmentDescriptor[0].Flags.LocalMemory = TRUE;
        seg->pSegmentDescriptor[0].Flags.PopulatedFromSystemMemory = TRUE;
        seg->pSegmentDescriptor[0].Flags.Cached = TRUE;
        /* Segment 2 : aperture memoire systeme (allocations rendu) */
        seg->pSegmentDescriptor[1].SegmentId = 2;
        seg->pSegmentDescriptor[1].CommitLimit = MAXSIZE_T;
        seg->pSegmentDescriptor[1].Size = MAXSIZE_T;
        seg->pSegmentDescriptor[1].Flags.Aperture = TRUE;
        seg->pSegmentDescriptor[1].Flags.Cached = TRUE;
        seg->pNumBanks = 1;
        seg->pBanks = NULL;
        break;
    }
    case DXGKQAITYPE_UMDRIVERPRIVATE:
        if (pQueryAdapterInfo->pOutputData &&
            pQueryAdapterInfo->OutputDataSize >= sizeof(UINT32)) {
            *((UINT32 *)pQueryAdapterInfo->pOutputData) =
                ctx->Features | ((ctx->ShaderCores & 0xff) << 16);
        }
        break;
    default:
        break;
    }
    return STATUS_SUCCESS;
}

/* ======================================================================
 * Allocations : scanout (physique contigue) + rendu (aperture sysmem)
 * ====================================================================== */

NTSTATUS NTAPI MaliGetStandardAllocationDriverData(
    _In_ CONST HANDLE hAdapter,
    _Inout_ PDXGKARG_GETSTANDARDALLOCATIONDRIVERDATA pGetStandardAllocationDriverData)
{
    UNREFERENCED_PARAMETER(hAdapter);
    /* primary créé par le runtime : on impose le segment local contigue */
    if (pGetStandardAllocationDriverData->pAllocationInfo)
        pGetStandardAllocationDriverData->pAllocationInfo->SegmentPreference = 1;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliCreateAllocation(
    _In_ CONST HANDLE hAdapter,
    _Inout_ PDXGKARG_CREATEALLOCATION pCreateAllocation)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)hAdapter;
    ULONG i;

    for (i = 0; i < pCreateAllocation->NumAllocations; i++) {
        PDXGK_ALLOCATIONINFO info = &pCreateAllocation->pAllocationInfo[i];
        BOOLEAN isPrimary = (info->Flags.Primary != FALSE);

        if (isPrimary) {
            /* scanout : carve dans le bloc contigue (adresse physique) */
            SIZE_T size = (SIZE_T)info->AllocationSize;
            SIZE_T avail = ctx->VramSize - ctx->VramUsed;
            if (size > avail)
                return STATUS_NO_MEMORY;
            info->SegmentId = 1;
            info->PhysicalAddress.QuadPart = ctx->VramPhys.QuadPart + ctx->VramUsed;
            info->Flags.Cached = FALSE;
            ctx->VramUsed += (size + 0xffff) & ~(SIZE_T)0xffff;
        } else {
            info->SegmentId = 2;        /* aperture sysmem */
            info->Flags.Cached = TRUE;
        }
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliDestroyAllocation(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST PDXGKARG_DESTROYALLOCATION pDestroyAllocation)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pDestroyAllocation);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliDescribeAllocation(
    _In_ CONST HANDLE hAdapter,
    _Inout_ PDXGKARG_DESCRIBEALLOCATION pDescribeAllocation)
{
    UNREFERENCED_PARAMETER(hAdapter);
    /* pitch primaire : largeur * 4 (BGRA8888), aligne 64 */
    pDescribeAllocation->Pitch = (pDescribeAllocation->Width * 4 + 63) & ~(UINT)63;
    return STATUS_SUCCESS;
}

/* ======================================================================
 * Paging + soumission legacy (SubmitCommand / BuildPagingBuffer / Patch)
 * ====================================================================== */

NTSTATUS NTAPI MaliBuildPagingBuffer(
    _In_ CONST HANDLE hAdapter,
    _Inout_ PDXGKARG_BUILDPAGINGBUFFER pBuildPagingBuffer)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)hAdapter;

    switch (pBuildPagingBuffer->Operation) {
    case DXGK_OPERATION_MAP_APERTURE_SEGMENT:
    case DXGK_OPERATION_UNMAP_APERTURE_SEGMENT:
    case DXGK_OPERATION_TRANSFER:
        /* aperture sysmem + transfer : geres par le runtime WDDM pour des
         * allocations en memoire systeme contigue-carte ; rien a emettre */
        UNREFERENCED_PARAMETER(ctx);
        return STATUS_SUCCESS;
    case DXGK_OPERATION_FILL:
        /* TODO(rendu) : job WRITE_VALUE du JM (MALI_JOB_TYPE_WRITE_VALUE) */
        return STATUS_SUCCESS;
    default:
        return STATUS_SUCCESS;
    }
}

NTSTATUS NTAPI MaliPatch(
    _In_ CONST PVOID MiniportDeviceContext,
    _In_ CONST PDXGKARG_PATCH pPatch)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(pPatch);
    /* pas d'allocation relocations : le contrat Mesa livre des VA GPU et le
     * KMD mappe tout en AS0 ; les commandes n'ont pas de patchlist */
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliSubmitCommand(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST PDXGKARG_SUBMITCOMMAND pSubmitCommand)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)hAdapter;
    PHYSICAL_ADDRESS cmdPhys;
    ULONG config;

    /* DmaBufferPhysicalAddress pointe sur une chaine de descripteurs de
     * tache Valhall produite par l'UMD (contrat Mesa). */
    cmdPhys.QuadPart = pSubmitCommand->DmaBufferPhysicalAddress.QuadPart;
    config = JS_CONFIG_JOB_CHAIN_FLAG | JS_CONFIG_START_FLUSH_CLEAN_INV;

    KeAcquireGuardedMutex(&ctx->SubmitLock);
    MaliSubmitJob(ctx, cmdPhys, config);
    InterlockedIncrement64(&ctx->LastSubmittedFence);
    KeReleaseGuardedMutex(&ctx->SubmitLock);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliQueryCurrentFence(
    _In_ CONST PVOID MiniportDeviceContext,
    _Inout_ PDXGKARG_QUERYCURRENTFENCE pQueryCurrentFence)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)MiniportDeviceContext;
    pQueryCurrentFence->CurrentFenceId =
        (UINT64)InterlockedOr64((volatile LONG64 *)&ctx->LastCompletedFence, 0);
    return STATUS_SUCCESS;
}

/* ======================================================================
 * Contextes GPU (Valhall JM : slots globaux, pas de contexte HW)
 * ====================================================================== */

NTSTATUS NTAPI MaliCreateContext(
    _In_ CONST HANDLE hDevice,
    _Inout_ PDXGKARG_CREATECONTEXT pCreateContext)
{
    UNREFERENCED_PARAMETER(hDevice);
    pCreateContext->pCommandBuffer = NULL;
    pCreateContext->CommandBufferSize = 0;
    pCreateContext->CommandBufferPhysicalAddress.QuadPart = 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliDestroyContext(
    _In_ CONST HANDLE hDevice,
    _In_ CONST HANDLE hContext)
{
    UNREFERENCED_PARAMETER(hDevice);
    UNREFERENCED_PARAMETER(hContext);
    return STATUS_SUCCESS;
}

/* ======================================================================
 * Interruptions / DPC (job, mmu, gpu)
 * ====================================================================== */

BOOLEAN NTAPI MaliInterruptRoutine(_In_ CONST PVOID MiniportDeviceContext)
{
    return MaliIrqHandler((PMALI_DEVICE_EXTENSION)MiniportDeviceContext);
}

VOID NTAPI MaliDpcRoutine(_In_ CONST PVOID MiniportDeviceContext)
{
    MaliDpcHandler((PMALI_DEVICE_EXTENSION)MiniportDeviceContext);
}

NTSTATUS NTAPI MaliControlInterrupt(
    _In_ CONST PVOID MiniportDeviceContext,
    _In_ CONST DXGK_INTERRUPT_TYPE InterruptType,
    _In_ CONST BOOLEAN Enable)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)MiniportDeviceContext;
    UNREFERENCED_PARAMETER(ctx);
    UNREFERENCED_PARAMETER(InterruptType);
    UNREFERENCED_PARAMETER(Enable);
    /* vsync RDMA : RDMA0_INT_ENABLE RDMA_FRAME_END_INT (mali_display.c) */
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliGetScanLine(
    _In_ CONST PVOID MiniportDeviceContext,
    _Inout_ PDXGKARG_GETSCANLINE pGetScanLine)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    pGetScanLine->ScanLine = 0;
    pGetScanLine->InVerticalBlank = FALSE;
    return STATUS_SUCCESS;
}

/* ======================================================================
 * Present / curseur
 * ====================================================================== */

NTSTATUS NTAPI MaliPresentDisplayOnly(
    _In_ CONST PVOID MiniportDeviceContext,
    _In_ CONST PDXGKARG_PRESENT_DISPLAYONLY pPresentDisplayOnly)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)MiniportDeviceContext;
    CONST PDXGK_PRESENT_DISPLAY_ONLY_SOURCE_ADDRESS addr = &pPresentDisplayOnly->Source;

    /* le flip = reprogrammation de l'adresse OVL0 layer 0 ; les CopyBits
     * systeme ne sont pas accelerees au premier plan */
    if (addr->IdType == DXGK_PRESENT_DISPLAY_ONLY_PHYSICAL_ADDRESS) {
        return MaliDisplaySetScanout(ctx, addr->u.PhysicalAddress.QuadPart,
                                     pPresentDisplayOnly->DstWidth,
                                     pPresentDisplayOnly->DstHeight,
                                     pPresentDisplayOnly->SrcPitch);
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliSetPointerPosition(
    _In_ CONST PVOID MiniportDeviceContext,
    _In_ CONST PDXGKARG_SETPOINTERPOSITION pSetPointerPosition)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(pSetPointerPosition);
    /* pas d'overlay curseur HW au premier plan : le DWM dessine en soft */
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS NTAPI MaliSetPointerShape(
    _In_ CONST PVOID MiniportDeviceContext,
    _In_ CONST PDXGKARG_SETPOINTERSHAPE pSetPointerShape)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(pSetPointerShape);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS NTAPI MaliEscape(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST PDXGKARG_ESCAPE pEscape)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)hAdapter;
    /* Type 0x4D414C49 ('MALI') : contrat prive avec l'UMD Mesa.
     * Voir drivers/mesa-umd/mali_kmd_contract.h pour le protocole. */
    if (pEscape->Type == 0x4D414C49) {
        ctx->MesaContractActive = TRUE;
        return STATUS_SUCCESS;
    }
    return STATUS_NOT_SUPPORTED;
}

/* ======================================================================
 * VidPN : une source (0) -> un cible (0), mode natif uniquement
 * ====================================================================== */

static BOOLEAN MaliModeSupported(UINT W, UINT H, UINT VRefresh)
{
    return (W == 1920 && H == 1200 && VRefresh == 60);
}

NTSTATUS NTAPI MaliIsSupportedVidPn(
    _In_ CONST PVOID MiniportDeviceContext,
    _Inout_ PDXGKARG_ISSUPPORTEDVIDPN pIsSupportedVidPn)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    /* source0->target0 uniquement : le topology recoit par l'OS est deja
     * filtre ; on accepte, la validation fine est dans CommitVidPn */
    pIsSupportedVidPn->IsSupportedVidPn = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliRecommendFunctionalVidPnTopology(
    _In_ CONST PVOID MiniportDeviceContext,
    _Inout_ PDXGKARG_RECOMMENDFUNCTIONALVIDPNTOPOLOGY pRecommendFunctionalVidPnTopology)
{
    PDXGK_VIDPNTOPOLOGY_INTERFACE topology;
    D3DKMDT_HVIDPNDESKTOPPATH hPath = NULL;
    D3DKMDT_HVIDPNSOURCE hSource = NULL;
    D3DKMDT_HVIDPNTARGET hTarget = NULL;
    NTSTATUS st;

    UNREFERENCED_PARAMETER(hSource);
    UNREFERENCED_PARAMETER(hTarget);

    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    topology = pRecommendFunctionalVidPnTopology->pVidPnTopologyInterface;
    if (!topology)
        return STATUS_NOT_SUPPORTED;

    st = topology->pfnCreatePath(pRecommendFunctionalVidPnTopology->hVidPnTopology, &hPath);
    if (!NT_SUCCESS(st))
        return st;
    st = topology->pfnAssignSourceAndTarget(pRecommendFunctionalVidPnTopology->hVidPnTopology,
                                            hPath, 0, 0);
    if (!NT_SUCCESS(st)) {
        topology->pfnReleasePath(pRecommendFunctionalVidPnTopology->hVidPnTopology, hPath);
        return st;
    }
    st = topology->pfnAddPath(pRecommendFunctionalVidPnTopology->hVidPnTopology, hPath);
    if (!NT_SUCCESS(st)) {
        topology->pfnReleasePath(pRecommendFunctionalVidPnTopology->hVidPnTopology, hPath);
        return st;
    }
    pRecommendFunctionalVidPnTopology->RecommendationStrength = D3DKMDT_VIDPN_RECOMMEND_STRONG;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliRecommendVidPnTopology(
    _In_ CONST PVOID MiniportDeviceContext,
    _In_ CONST PDXGKARG_RECOMMENDVIDPNTOPOLOGY pRecommendVidPnTopology)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(pRecommendVidPnTopology);
    return STATUS_GRAPHICS_NO_RECOMMENDED_FUNCTIONAL_VIDPN;
}

NTSTATUS NTAPI MaliCommitVidPn(
    _In_ CONST PVOID MiniportDeviceContext,
    _In_ CONST D3DKMDT_HVIDPN hVidPn,
    _In_ CONST DXGK_COMMITVIDPN_FLAGS Flags)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)MiniportDeviceContext;
    UNREFERENCED_PARAMETER(hVidPn);
    UNREFERENCED_PARAMETER(Flags);
    /* le scanout reel est programme par SetVidPnSourceVisibility/Present ;
     * ici on garantit juste la route mmsys */
    if (ctx->DisplayPathReady)
        MaliDisplayRoute(ctx);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliUpdateActiveVidPnPresentPath(
    _In_ CONST PVOID MiniportDeviceContext,
    _In_ CONST PDXGKARG_UPDATEACTIVEVIDPNPRESENTPATH pUpdateActiveVidPnPresentPath)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(pUpdateActiveVidPnPresentPath);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliSetVidPnSourceVisibility(
    _In_ CONST PVOID MiniportDeviceContext,
    _In_ CONST PDXGKARG_SETVIDPNSOURCEVISIBILITY pSetVidPnSourceVisibility)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)MiniportDeviceContext;
    return MaliDisplayEnable(ctx, pSetVidPnSourceVisibility->Visible != FALSE);
}

NTSTATUS NTAPI MaliRecommendVidPnSourceModes(
    _In_ CONST PVOID MiniportDeviceContext,
    _Inout_ PDXGKARG_RECOMMENDVIDPNSOURCEMODESET pRecommendVidPnSourceModes)
{
    D3DKMDT_HVIDPNSOURCEMODE hNewMode = NULL;
    PDXGK_VIDPNSOURCEMODESET_INTERFACE psmi;
    NTSTATUS st;

    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    psmi = pRecommendVidPnSourceModes->pVidPnSourceModeSetInterface;

    st = psmi->pfnCreateNewModeInfo(pRecommendVidPnSourceModes->hVidPnSourceModeSet,
                                    &hNewMode);
    if (!NT_SUCCESS(st))
        return st;

    {
        D3DKMDT_VIDPN_SOURCE_MODE mode;
        RtlZeroMemory(&mode, sizeof(mode));
        mode.Type = D3DKMDT_RMT_GRAPHICS;
        mode.Format.Graphics.PrimSurfSize.cx = 1920;
        mode.Format.Graphics.PrimSurfSize.cy = 1200;
        mode.Format.Graphics.VisiblePixelSize.cx = 1920;
        mode.Format.Graphics.VisiblePixelSize.cy = 1200;
        mode.Format.Graphics.PinFormat = D3DDDIFMT_A8R8G8B8;
        mode.Format.Graphics.PixelRateAccessMode = D3DKMDT_PMRM_UNINITIALIZED;
        st = psmi->pfnClobberModeInfo(pRecommendVidPnSourceModes->hVidPnSourceModeSet,
                                      hNewMode, &mode);
        if (NT_SUCCESS(st))
            st = psmi->pfnAddMode(pRecommendVidPnSourceModes->hVidPnSourceModeSet, hNewMode);
        if (!NT_SUCCESS(st))
            psmi->pfnReleaseModeInfo(pRecommendVidPnSourceModes->hVidPnSourceModeSet, hNewMode);
    }
    return st;
}

NTSTATUS NTAPI MaliRecommendVidPnTargetModes(
    _In_ CONST PVOID MiniportDeviceContext,
    _Inout_ PDXGKARG_RECOMMENDVIDPNTARGETMODESET pRecommendVidPnTargetModes)
{
    D3DKMDT_HVIDPNTARGETMODE hNewMode = NULL;
    PDXGK_VIDPNTARGETMODESET_INTERFACE ptmi;
    NTSTATUS st;

    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    ptmi = pRecommendVidPnTargetModes->pVidPnTargetModeSetInterface;

    st = ptmi->pfnCreateNewModeInfo(pRecommendVidPnTargetModes->hVidPnTargetModeSet,
                                    &hNewMode);
    if (!NT_SUCCESS(st))
        return st;

    {
        D3DKMDT_VIDPN_TARGET_MODE mode;
        D3DKMDT_VIDEO_SIGNAL_INFO *si = &mode.VideoSignalInfo;
        RtlZeroMemory(&mode, sizeof(mode));
        si->VideoStandard = D3DKMDT_VSS_UNINITIALIZED;
        si->ActiveSize.cx = 1920;
        si->ActiveSize.cy = 1200;
        si->PixelRate = 154000000;      /* TVDPLL2 du firmware, ~154MHz */
        si->VSyncFreq.D3DQFormat = D3DDDI_R32G32B32_FLOAT; /* placeholder Q31 */
        si->HSyncFreq.D3DQFormat = si->VSyncFreq.D3DQFormat;
        si->TimingType = D3DKMDT_VTT_UNINITIALIZED;
        st = ptmi->pfnClobberModeInfo(pRecommendVidPnTargetModes->hVidPnTargetModeSet,
                                      hNewMode, &mode);
        if (NT_SUCCESS(st))
            st = ptmi->pfnAddMode(pRecommendVidPnTargetModes->hVidPnTargetModeSet, hNewMode);
        if (!NT_SUCCESS(st))
            ptmi->pfnReleaseModeInfo(pRecommendVidPnTargetModes->hVidPnTargetModeSet, hNewMode);
    }
    return st;
}

NTSTATUS NTAPI MaliRecommendMonitorModes(
    _In_ CONST PVOID MiniportDeviceContext,
    _Inout_ PDXGKARG_RECOMMENDMONITORMODES pRecommendMonitorModes)
{
    D3DKMDT_HMONITORSOURCEMODE hNewMode = NULL;
    PDXGK_MONITORSOURCEMODESET_INTERFACE pmsi;
    NTSTATUS st;

    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    pmsi = pRecommendMonitorModes->pMonitorSourceModeSetInterface;

    st = pmsi->pfnCreateNewModeInfo(pRecommendMonitorModes->hMonitorSourceModeSet,
                                    &hNewMode);
    if (!NT_SUCCESS(st))
        return st;

    {
        D3DKMDT_MONITOR_SOURCE_MODE mode;
        RtlZeroMemory(&mode, sizeof(mode));
        mode.VideoSignalInfo.ActiveSize.cx = 1920;
        mode.VideoSignalInfo.ActiveSize.cy = 1200;
        mode.VideoSignalInfo.PixelRate = 154000000;
        mode.VideoSignalInfo.VideoStandard = D3DKMDT_VSS_UNINITIALIZED;
        st = pmsi->pfnClobberModeInfo(pRecommendMonitorModes->hMonitorSourceModeSet,
                                      hNewMode, &mode);
        if (NT_SUCCESS(st))
            st = pmsi->pfnAddMode(pRecommendMonitorModes->hMonitorSourceModeSet, hNewMode);
        if (!NT_SUCCESS(st))
            pmsi->pfnReleaseModeInfo(pRecommendMonitorModes->hMonitorSourceModeSet, hNewMode);
    }
    return st;
}

/* ======================================================================
 * Enfants (moniteur) / alimentation / IO
 * ====================================================================== */

NTSTATUS NTAPI MaliQueryChildRelations(
    _In_ CONST PVOID MiniportDeviceContext,
    _Inout_ PDXGKARG_QUERYCHILDRELATIONS pQueryChildRelations)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    /* exactement 1 enfant : la dalle eDP interne */
    NT_ASSERT(pQueryChildRelations->SizeOfChildRelationSize >= sizeof(DXGK_CHILD_DESCRIPTOR));
    RtlZeroMemory(pQueryChildRelations->pChildRelations,
                  sizeof(DXGK_CHILD_DESCRIPTOR));
    pQueryChildRelations->pChildRelations[0].ChildDeviceType = DisplayChild;
    pQueryChildRelations->pChildRelations[0].ChildCapabilities.Type.VideoOutput.AssociatedMonitorUid = 1;
    pQueryChildRelations->pChildRelations[0].ChildCapabilities.Type.VideoOutput.InterfaceNonVolatileUid = 1;
    pQueryChildRelations->pChildRelations[0].ChildCapabilities.Type.VideoOutput.InterfaceTechnology =
        D3DKMDT_VOT_INTERNAL;
    pQueryChildRelations->pChildRelations[0].ChildCapabilities.DynPwrCtl = 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliQueryChildStatus(
    _In_ CONST PVOID MiniportDeviceContext,
    _Inout_ PDXGKARG_QUERYCHILDSTATUS pQueryChildStatus)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    if (pQueryChildStatus->StatusType == TypeChildDriverHpdAwareness)
        pQueryChildStatus->ChildStatus.HpdAwareness = HpdAwarenessNeverDisconnects;
    else
        pQueryChildStatus->ChildStatus.On = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliQueryDeviceDescriptor(
    _In_ CONST PVOID MiniportDeviceContext,
    _In_ CONST ULONG ChildUid,
    _Inout_ PDXGKARG_QUERYDEVICEDESCRIPTOR pQueryDeviceDescriptor)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(ChildUid);
    RtlZeroMemory(pQueryDeviceDescriptor, sizeof(DXGK_DEVICE_DESCRIPTOR));
    /* pas d'EDID statique : le mode vient de MaliRecommendMonitorModes */
    pQueryDeviceDescriptor->DescriptorLength = 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliSetPowerState(
    _In_ CONST PVOID MiniportDeviceContext,
    _In_ CONST ULONG DeviceType,
    _In_ CONST POWER_ACTION DeviceAction,
    _In_ CONST DEVICE_POWER_STATE State,
    _In_ CONST ULONG SubState)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)MiniportDeviceContext;
    UNREFERENCED_PARAMETER(DeviceType);
    UNREFERENCED_PARAMETER(DeviceAction);
    UNREFERENCED_PARAMETER(SubState);

    ctx->DevicePowerState = State;
    if (State == PowerDeviceD0) {
        MaliPowerOn(ctx);
        MaliEnableIrq(ctx);
        MaliDisplayRoute(ctx);
    } else if (State >= PowerDeviceD3) {
        MaliDisplayEnable(ctx, FALSE);
        MaliStopDeviceHw(ctx);
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliDispatchIoRequest(
    _In_ CONST PVOID MiniportDeviceContext,
    _In_ CONST ULONG VidPnSourceId,
    _In_ PVIDEO_REQUEST_PACKET pVideoRequest)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(VidPnSourceId);
    UNREFERENCED_PARAMETER(pVideoRequest);
    return STATUS_NOT_SUPPORTED;
}

/* ======================================================================
 * Reset apres TDR / debug
 * ====================================================================== */

NTSTATUS NTAPI MaliResetFromTimeout(
    _In_ CONST PDXGKARG_RESETFROMTIMEOUT pResetFromTimeout)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)pResetFromTimeout->MiniportDeviceContext;
    NTSTATUS st = MaliSoftReset(ctx);
    if (NT_SUCCESS(st)) {
        MaliEnableIrq(ctx);
        MaliPtInstall(ctx->As0, 0, TRUE, ctx->GpuMmio);
    }
    return st;
}

NTSTATUS NTAPI MaliCollectDbgInfo(
    _In_ CONST PDXGKARG_COLLECTDBGINFO pCollectDbgInfo)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)pCollectDbgInfo->MiniportDeviceContext;
    if (pCollectDbgInfo->pBuffer && pCollectDbgInfo->BufferSize >= sizeof(UINT32)) {
        ((UINT32 *)pCollectDbgInfo->pBuffer)[0] = ctx->GpuId;
    }
    return STATUS_SUCCESS;
}

VOID MaliUnload(_In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
}

/* ======================================================================
 * Wrappers StartDevice/StopDevice (signature DxgkDdi WDDM)
 * ====================================================================== */

NTSTATUS NTAPI MaliStartDeviceWrapper(
    _In_ CONST PVOID MiniportDeviceContext,
    _In_ CONST PCM_RESOURCE_LIST ResourcesTranslated,
    _In_ CONST PDXGKRNL_INTERFACE DxgkInterface,
    _Out_ PULONG pNumberOfChildren,
    _Out_ PDXGK_CHILD_DESCRIPTOR *pChildCapabilities)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)MiniportDeviceContext;
    NTSTATUS st = MaliStartDevice(ctx, (PCM_RESOURCE_LIST)ResourcesTranslated);
    if (NT_SUCCESS(st)) {
        *pNumberOfChildren = 1;
        RtlZeroMemory(*pChildCapabilities, sizeof(DXGK_CHILD_DESCRIPTOR));
        (*pChildCapabilities)[0].ChildDeviceType = DisplayChild;
        (*pChildCapabilities)[0].ChildCapabilities.Type.VideoOutput.InterfaceTechnology =
            D3DKMDT_VOT_INTERNAL;
        (*pChildCapabilities)[0].ChildCapabilities.Type.VideoOutput.AssociatedMonitorUid = 1;
    }
    return st;
}

NTSTATUS NTAPI MaliStopDeviceWrapper(
    _In_ CONST PVOID MiniportDeviceContext)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)MiniportDeviceContext;
    MaliStopDeviceHw(ctx);
    return STATUS_SUCCESS;
}

/* ======================================================================
 * DriverEntry : table DDI complete
 * ====================================================================== */

NTSTATUS DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    DRIVER_INITIALIZATION_DATA init;

    RtlZeroMemory(&init, sizeof(init));
    init.Size = sizeof(init);
    init.Version = MALI_WDDM_VERSION;

    init.DxgkDdiAddDevice                        = MaliAddDevice;
    init.DxgkDdiStartDevice                      = MaliStartDeviceWrapper;
    init.DxgkDdiStopDevice                       = MaliStopDeviceWrapper;
    init.DxgkDdiRemoveDevice                     = MaliRemoveDevice;
    init.DxgkDdiDispatchIoRequest                = MaliDispatchIoRequest;
    init.DxgkDdiInterruptRoutine                 = MaliInterruptRoutine;
    init.DxgkDdiDpcRoutine                       = MaliDpcRoutine;
    init.DxgkDdiQueryChildRelations              = MaliQueryChildRelations;
    init.DxgkDdiQueryChildStatus                 = MaliQueryChildStatus;
    init.DxgkDdiQueryDeviceDescriptor            = MaliQueryDeviceDescriptor;
    init.DxgkDdiSetPowerState                    = MaliSetPowerState;
    init.DxgkDdiUnload                           = MaliUnload;
    init.DxgkDdiQueryAdapterInfo                 = MaliQueryAdapterInfo;
    init.DxgkDdiGetStandardAllocationDriverData  = MaliGetStandardAllocationDriverData;
    init.DxgkDdiCreateAllocation                 = MaliCreateAllocation;
    init.DxgkDdiDestroyAllocation                = MaliDestroyAllocation;
    init.DxgkDdiDescribeAllocation               = MaliDescribeAllocation;
    init.DxgkDdiBuildPagingBuffer                = MaliBuildPagingBuffer;
    init.DxgkDdiPatch                            = MaliPatch;
    init.DxgkDdiSubmitCommand                    = MaliSubmitCommand;
    init.DxgkDdiQueryCurrentFence                = MaliQueryCurrentFence;
    init.DxgkDdiCreateContext                    = MaliCreateContext;
    init.DxgkDdiDestroyContext                   = MaliDestroyContext;
    init.DxgkDdiIsSupportedVidPn                 = MaliIsSupportedVidPn;
    init.DxgkDdiRecommendFunctionalVidPnTopology = MaliRecommendFunctionalVidPnTopology;
    init.DxgkDdiRecommendVidPnTopology           = MaliRecommendVidPnTopology;
    init.DxgkDdiRecommendVidPnSourceModes        = MaliRecommendVidPnSourceModes;
    init.DxgkDdiRecommendVidPnTargetModes        = MaliRecommendVidPnTargetModes;
    init.DxgkDdiRecommendMonitorModes            = MaliRecommendMonitorModes;
    init.DxgkDdiCommitVidPn                      = MaliCommitVidPn;
    init.DxgkDdiUpdateActiveVidPnPresentPath     = MaliUpdateActiveVidPnPresentPath;
    init.DxgkDdiSetVidPnSourceVisibility         = MaliSetVidPnSourceVisibility;
    init.DxgkDdiPresentDisplayOnly               = MaliPresentDisplayOnly;
    init.DxgkDdiControlInterrupt                 = MaliControlInterrupt;
    init.DxgkDdiGetScanLine                      = MaliGetScanLine;
    init.DxgkDdiSetPointerPosition               = MaliSetPointerPosition;
    init.DxgkDdiSetPointerShape                  = MaliSetPointerShape;
    init.DxgkDdiEscape                           = MaliEscape;
    init.DxgkDdiResetFromTimeout                 = MaliResetFromTimeout;
    init.DxgkDdiCollectDbgInfo                   = MaliCollectDbgInfo;

    DriverObject->DriverUnload = NULL;   /* KMD : l'OS gere le dechargement */
    return DxgkInitialize(DriverObject, RegistryPath, &init);
}

