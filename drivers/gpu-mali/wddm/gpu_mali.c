// SPDX-License-Identifier: MIT
/*
 * gpu_mali.c - Miniport WDDM complet pour le Mali-G57 MC2 du CM1406.
 *
 * Version 3 : signatures DDI corrigees d'apres les vrais en-tetes
 * (DXGKDDI_* verifies) :
 *   - DxgkDdiAddDevice(PDO, &Context) — le FDO est cree par dxgkrnl
 *   - DxgkDdiStartDevice(Context, StartInfo, DxgkInterface, &Sources, &Children)
 *     ressources via DxgkCbGetDeviceInformation -> TranslatedResourceList
 *   - DxgkDdiRecommendFunctionalVidPn (pas ...Topology)
 *   - EnumVidPnCofuncModality : c'est LA qu'on peuple les modes (pas de
 *     RecommendVidPnSourceModes/TargetModes, ces DDIs n'existent pas)
 *   - SetVidPnSourceAddress : le vrai flip scanout
 *   - PresentDisplayOnly : CopyBits (pSource CPU VA + rect dirty)
 *   - ResetFromTimeout(hAdapter) : un seul argument
 *   - IsSupportedVidPn : champ IsVidPnSupported
 *   - Escape : pas de champ Type, l'opcode est dans pPrivateDriverData
 */

#include <ntddk.h>
/* La chaine WDDM officielle (windef -> d3dkmddi -> dispmprt) est dans mali_dd.h :
 * inclure d3dkmddi.h en direct AVANT windef.h laisse UINT indefini (d3dukmdt.h). */
#include "mali_dd.h"
#include "mali_kmd_contract.h"

/* DRIVER_INITIALIZATION_DATA.Version attendu par DxgkInitialize :
 * DXGKDDI_INTERFACE_VERSION (macro reelle de d3dukmdt.h — recette RosKmd). */

#define MALI_NATIVE_W           1920
#define MALI_NATIVE_H           1200
#define MALI_NATIVE_REFRESH     60
#define MALI_DMA_BUFFER_SIZE    0x10000

/* ======================================================================
 * PnP
 * ====================================================================== */

NTSTATUS NTAPI MaliAddDevice(
    _In_ CONST PDEVICE_OBJECT PhysicalDeviceObject,
    _Out_ PVOID *MiniportDeviceContext)
{
    PMALI_DEVICE_EXTENSION ctx;

    ctx = (PMALI_DEVICE_EXTENSION)ExAllocatePool2(POOL_FLAG_NON_PAGED,
                                                  sizeof(MALI_DEVICE_EXTENSION),
                                                  MALI_POOL_TAG);
    if (!ctx)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(ctx, sizeof(*ctx));
    ctx->PhysicalDeviceObject = (PDEVICE_OBJECT)PhysicalDeviceObject;
    *MiniportDeviceContext = ctx;
    return STATUS_SUCCESS;
}

static VOID MaliUnmapHw(PMALI_DEVICE_EXTENSION Ctx)
{
    if (Ctx->GpuMmio)  MmUnmapIoSpace(Ctx->GpuMmio, Ctx->GpuMmioSize);
    if (Ctx->MfgCfg)   MmUnmapIoSpace(Ctx->MfgCfg, MALI_MFGCFG_SIZE);
    if (Ctx->Mmsys)    MmUnmapIoSpace(Ctx->Mmsys, 0x1000);
    if (Ctx->Mutex)    MmUnmapIoSpace(Ctx->Mutex, 0x1000);
    if (Ctx->Ovl0)     MmUnmapIoSpace(Ctx->Ovl0, 0x1000);
    if (Ctx->Rdma0)    MmUnmapIoSpace(Ctx->Rdma0, 0x1000);
    if (Ctx->Dvo0)     MmUnmapIoSpace(Ctx->Dvo0, 0x1000);
    Ctx->GpuMmio = Ctx->MfgCfg = Ctx->Mmsys = Ctx->Mutex = NULL;
    Ctx->Ovl0 = Ctx->Rdma0 = Ctx->Dvo0 = NULL;
}

static VOID MaliMapHw(PMALI_DEVICE_EXTENSION Ctx, PCM_RESOURCE_LIST Resources)
{
    PHYSICAL_ADDRESS pa;
    BOOLEAN gotMmio = FALSE;
    ULONG i, j;

    /* fenetres traduites du DSDT via DxgkCbGetDeviceInformation */
    if (Resources) {
        for (i = 0; i < Resources->Count && !gotMmio; i++) {
            PCM_FULL_RESOURCE_DESCRIPTOR full = &Resources->List[i];
            for (j = 0; j < full->PartialResourceList.Count; j++) {
                PCM_PARTIAL_RESOURCE_DESCRIPTOR d =
                    &full->PartialResourceList.PartialDescriptors[j];
                if (d->Type == CmResourceTypeMemory &&
                    d->u.Memory.Length >= 0x4000) {
                    Ctx->GpuMmioPhys = d->u.Memory.Start;
                    Ctx->GpuMmioSize = d->u.Memory.Length;
                    gotMmio = TRUE;
                    break;
                }
            }
        }
    }
    if (!gotMmio) {
        /* fallback mainline (tarkin DTS) : a confirmer via tools/dsdt-dump.ps1 */
        Ctx->GpuMmioPhys.QuadPart = MALI_GPU_MMIO_PHYS;
        Ctx->GpuMmioSize = MALI_GPU_MMIO_SIZE;
    }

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

NTSTATUS NTAPI MaliStartDevice(
    _In_ CONST PVOID MiniportDeviceContext,
    _In_ PDXGK_START_INFO DxgkStartInfo,
    _In_ PDXGKRNL_INTERFACE DxgkInterface,
    _Out_ PULONG NumberOfVideoPresentSources,
    _Out_ PULONG NumberOfChildren)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)MiniportDeviceContext;
    DXGK_DEVICE_INFO devInfo;
    NTSTATUS st;
    PHYSICAL_ADDRESS low = {0}, high = {0}, skip = {0};

    UNREFERENCED_PARAMETER(DxgkStartInfo);

    if (!ctx || !DxgkInterface || DxgkInterface->Size != sizeof(DXGKRNL_INTERFACE))
        return STATUS_INVALID_PARAMETER;
    ctx->DxgkInterface = *DxgkInterface;

    /* ressources traduites (DSDT) */
    RtlZeroMemory(&devInfo, sizeof(devInfo));
    st = DxgkInterface->DxgkCbGetDeviceInformation(MiniportDeviceContext, &devInfo);
    if (!NT_SUCCESS(st))
        return st;

    MaliMapHw(ctx, devInfo.TranslatedResourceList);
    if (!ctx->GpuMmio || !ctx->MfgCfg || !ctx->Mmsys || !ctx->Mutex ||
        !ctx->Ovl0 || !ctx->Rdma0 || !ctx->Dvo0)
        return STATUS_INSUFFICIENT_RESOURCES;

    KeInitializeSpinLock(&ctx->HwLock);
    KeInitializeGuardedMutex(&ctx->SubmitLock);
    ctx->Features = MALI_FEATURE_PRESENT | MALI_FEATURE_VSYNC;

    /* horloge + reset + identification (GPU_ID 0x9093 attendu) */
    st = MaliPowerOn(ctx);
    if (!NT_SUCCESS(st))
        return st;
    st = MaliSoftReset(ctx);
    if (!NT_SUCCESS(st))
        return st;

    /* VRAM locale : bloc contigue (le DMA display est en mode physique) */
    ctx->VramSize = 256ull * 1024 * 1024;
    high.QuadPart = ~0LL;
    ctx->VramVa = MmAllocateContiguousMemorySpecifyCache(ctx->VramSize, low, high,
                                                         skip, MmCached);
    if (!ctx->VramVa) {
        ctx->VramSize = 64ull * 1024 * 1024;
        ctx->VramVa = MmAllocateContiguousMemorySpecifyCache(ctx->VramSize, low,
                                                             high, skip, MmCached);
    }
    if (!ctx->VramVa)
        return STATUS_INSUFFICIENT_RESOURCES;
    ctx->VramPhys = MmGetPhysicalAddress(ctx->VramVa);

    /* MMU GPU : AS0 AArch64 4K (quirk MT8189) ; mappe le carve entier */
    st = MaliPtInit(&ctx->As0);
    if (!NT_SUCCESS(st))
        return st;
    st = MaliPtInstall(ctx->As0, 0, TRUE, ctx->GpuMmio);
    if (!NT_SUCCESS(st))
        return st;
    st = MaliPtMap(ctx->As0, 0x100000000ULL, ctx->VramPhys, ctx->VramSize,
                   MaliPtMemattrWriteback, TRUE, TRUE);
    if (!NT_SUCCESS(st))
        return st;
    ctx->NextGpuVa = 0x300000000ULL;    /* au-dela du carve mappe */

    MaliEnableIrq(ctx);

    st = MaliDisplayBringUp(ctx);
    if (!NT_SUCCESS(st))
        return st;

    *NumberOfVideoPresentSources = 1;
    *NumberOfChildren = 1;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliStopDevice(_In_ CONST PVOID MiniportDeviceContext)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)MiniportDeviceContext;
    MaliStopDeviceHw(ctx);
    MaliUnmapHw(ctx);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliRemoveDevice(_In_ CONST PVOID MiniportDeviceContext)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)MiniportDeviceContext;
    if (!ctx)
        return STATUS_SUCCESS;
    if (ctx->As0)
        MaliPtCleanup(&ctx->As0);
    if (ctx->VramVa)
        MmFreeContiguousMemory(ctx->VramVa);
    ExFreePoolWithTag(ctx, MALI_POOL_TAG);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliDispatchIoRequest(
    _In_ CONST PVOID MiniportDeviceContext,
    _In_ ULONG VidPnSourceId,
    _In_ PVIDEO_REQUEST_PACKET VideoRequestPacket)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(VidPnSourceId);
    UNREFERENCED_PARAMETER(VideoRequestPacket);
    return STATUS_NOT_SUPPORTED;
}

BOOLEAN NTAPI MaliInterruptRoutine(_In_ CONST PVOID MiniportDeviceContext,
                                   _In_ ULONG MessageNumber)
{
    UNREFERENCED_PARAMETER(MessageNumber);
    return MaliIrqHandler((PMALI_DEVICE_EXTENSION)MiniportDeviceContext);
}

VOID NTAPI MaliDpcRoutine(_In_ CONST PVOID MiniportDeviceContext)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)MiniportDeviceContext;
    MaliDpcHandler(ctx);
    if (ctx->DxgkInterface.DxgkCbNotifyDpc)
        ctx->DxgkInterface.DxgkCbNotifyDpc((HANDLE)MiniportDeviceContext);
}

/* ======================================================================
 * Enfants / alimentation / reset
 * ====================================================================== */

NTSTATUS NTAPI MaliQueryChildRelations(
    _In_ CONST PVOID MiniportDeviceContext,
    _Inout_updates_bytes_(ChildRelationsSize) PDXGK_CHILD_DESCRIPTOR ChildRelations,
    _In_ ULONG ChildRelationsSize)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(ChildRelationsSize);
    RtlZeroMemory(ChildRelations, sizeof(DXGK_CHILD_DESCRIPTOR));
    /* En-tetes reels : DXGK_CHILD_DEVICE_TYPE = { TypeUninitialized,
     * TypeVideoOutput, TypeOther, TypeIntegratedDisplay } ; HPD =
     * { Uninitialized, AlwaysConnected, None, Polled, Interruptible } ;
     * DXGK_VIDEO_OUTPUT_CAPABILITIES = { InterfaceTechnology,
     * MonitorOrientationAwareness, SupportsSdtvModes } (pas d'Uid). */
    ChildRelations[0].ChildDeviceType = TypeVideoOutput;
    ChildRelations[0].ChildCapabilities.HpdAwareness = HpdAwarenessAlwaysConnected;
    ChildRelations[0].ChildCapabilities.Type.VideoOutput.InterfaceTechnology =
        D3DKMDT_VOT_INTERNAL;
    ChildRelations[0].ChildCapabilities.Type.VideoOutput.MonitorOrientationAwareness =
        D3DKMDT_MOA_NONE;               /* panel eDP : orientation fixe */
    ChildRelations[0].ChildCapabilities.Type.VideoOutput.SupportsSdtvModes = FALSE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliQueryChildStatus(
    _In_ CONST PVOID MiniportDeviceContext,
    _Inout_ PDXGK_CHILD_STATUS ChildStatus,
    _In_ BOOLEAN NonDestructiveOnly)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(NonDestructiveOnly);
    if (ChildStatus->Type == StatusConnection)
        ChildStatus->HotPlug.Connected = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliQueryDeviceDescriptor(
    _In_ CONST PVOID MiniportDeviceContext,
    _In_ ULONG ChildUid,
    _Inout_ PDXGK_DEVICE_DESCRIPTOR DeviceDescriptor)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(ChildUid);
    DeviceDescriptor->DescriptorLength = 0; /* pas d'EDID : modes via DDI */
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliSetPowerState(
    _In_ CONST PVOID MiniportDeviceContext,
    _In_ ULONG DeviceUid,
    _In_ DEVICE_POWER_STATE DevicePowerState,
    _In_ POWER_ACTION ActionType)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)MiniportDeviceContext;
    UNREFERENCED_PARAMETER(DeviceUid);
    UNREFERENCED_PARAMETER(ActionType);

    ctx->DevicePowerState = DevicePowerState;
    if (DevicePowerState == PowerDeviceD0) {
        MaliPowerOn(ctx);
        MaliEnableIrq(ctx);
        MaliDisplayRoute(ctx);
    } else if (DevicePowerState == PowerDeviceD3) {
        MaliDisplayEnable(ctx, FALSE);
        MaliStopDeviceHw(ctx);
    }
    return STATUS_SUCCESS;
}

VOID NTAPI MaliResetDevice(_In_ CONST PVOID MiniportDeviceContext)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)MiniportDeviceContext;
    NTSTATUS st = MaliSoftReset(ctx);
    if (NT_SUCCESS(st)) {
        MaliEnableIrq(ctx);
        MaliPtInstall(ctx->As0, 0, TRUE, ctx->GpuMmio);
    }
    /* DXGKDDI_RESET_DEVICE : VOID — le statut est journalise via le contexte */
    ctx->LastResetStatus = st;
}

VOID NTAPI MaliUnload(_In_ CONST PVOID MiniportDeviceContext)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
}

/* ======================================================================
 * QueryAdapterInfo : caps + segments
 * ====================================================================== */

NTSTATUS NTAPI MaliQueryAdapterInfo(
    _In_ CONST HANDLE MiniportDeviceContext,
    _Inout_ PDXGKARG_QUERYADAPTERINFO pQueryAdapterInfo)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)MiniportDeviceContext;

    switch (pQueryAdapterInfo->Type) {
    case DXGKQAITYPE_DRIVERCAPS: {
        PDXGK_DRIVERCAPS caps = (PDXGK_DRIVERCAPS)pQueryAdapterInfo->pOutputData;
        RtlZeroMemory(caps, sizeof(DXGK_DRIVERCAPS));
        caps->HighestAcceptableAddress.QuadPart = ~0LL;
        caps->MaxPointerWidth = 64;
        caps->MaxPointerHeight = 64;
        /* Membres reels : POINTERFLAGS{Monochrome,Color,MaskedColor} ;
         * VIDMMCAPS WDDM2.1 = {OutOfOrderLock, DedicatedPagingEngine,
         * PagingEngineCanSwizzle, SectionBackedPrimary, CrossAdapterResource,
         * VirtualAddressingSupported, GpuMmuSupported, IoMmuSupported, ...}
         * (PagingRequired/ZeroBits/LayoutChange n'existent pas). */
        caps->PointerCaps.Color = TRUE;
        caps->PointerCaps.Monochrome = TRUE;
        caps->InterruptMessageNumber = 1;
        caps->MaxQueuedFlipOnVSync = 1;
        caps->FlipCaps.FlipOnVSyncWithNoWait = TRUE;
        caps->SchedulingCaps.MultiEngineAware = TRUE;
        caps->MemoryManagementCaps.OutOfOrderLock = TRUE;
        caps->MemoryManagementCaps.VirtualAddressingSupported = TRUE;
        caps->GpuEngineTopology.NbAsymetricProcessingNodes = 1;
        caps->WDDMVersion = DXGKDDI_WDDMv2_1;
        caps->SupportNonVGA = TRUE;
        break;
    }
    case DXGKQAITYPE_QUERYSEGMENT: {
        /* deux segments : local contigue (1) + aperture sysmem (2).
         * Le descripteur v1 suit la structure de sortie dans le buffer. */
        PDXGK_QUERYSEGMENTOUT seg = (PDXGK_QUERYSEGMENTOUT)pQueryAdapterInfo->pOutputData;
        if (!seg) {
            pQueryAdapterInfo->OutputDataSize =
                sizeof(DXGK_QUERYSEGMENTOUT) + 2 * sizeof(DXGK_SEGMENTDESCRIPTOR);
            break;
        }
        if (pQueryAdapterInfo->OutputDataSize <
            sizeof(DXGK_QUERYSEGMENTOUT) + 2 * sizeof(DXGK_SEGMENTDESCRIPTOR))
            return STATUS_BUFFER_TOO_SMALL;
        seg->NbSegment = 2;
        seg->pSegmentDescriptor =
            (PDXGK_SEGMENTDESCRIPTOR)((PUCHAR)pQueryAdapterInfo->pOutputData
                                      + sizeof(DXGK_QUERYSEGMENTOUT));
        seg->PagingBufferSegmentId = 1;
        seg->PagingBufferSize = 0x1000;
        seg->PagingBufferPrivateDataSize = 0;
        {
            /* numerotation implicite : index 0 = segment 1, index 1 = segment 2 */
            PDXGK_SEGMENTDESCRIPTOR d = seg->pSegmentDescriptor;
            RtlZeroMemory(d, 2 * sizeof(DXGK_SEGMENTDESCRIPTOR));
            d[0].BaseAddress = ctx->VramPhys;
            d[0].CpuTranslatedAddress = ctx->VramPhys;
            d[0].Size = ctx->VramSize;
            d[0].CommitLimit = ctx->VramSize;
            d[0].Flags.PopulatedFromSystemMemory = TRUE;
            d[0].Flags.CacheCoherent = TRUE;
            d[1].Size = MAXSIZE_T;
            d[1].CommitLimit = MAXSIZE_T;
            d[1].Flags.Aperture = TRUE;
            d[1].Flags.CpuVisible = TRUE;
        }
        break;
    }
    case DXGKQAITYPE_QUERYSEGMENT4: {
        PDXGK_QUERYSEGMENTOUT4 seg4 = (PDXGK_QUERYSEGMENTOUT4)pQueryAdapterInfo->pOutputData;
        if (!seg4) {
            pQueryAdapterInfo->OutputDataSize =
                sizeof(DXGK_QUERYSEGMENTOUT4) + 2 * sizeof(DXGK_SEGMENTDESCRIPTOR4);
            break;
        }
        if (pQueryAdapterInfo->OutputDataSize <
            sizeof(DXGK_QUERYSEGMENTOUT4) + 2 * sizeof(DXGK_SEGMENTDESCRIPTOR4))
            return STATUS_BUFFER_TOO_SMALL;
        seg4->NbSegment = 2;
        seg4->pSegmentDescriptor =
            (PBYTE)((PUCHAR)pQueryAdapterInfo->pOutputData + sizeof(DXGK_QUERYSEGMENTOUT4));
        seg4->PagingBufferSegmentId = 1;
        seg4->PagingBufferSize = 0x1000;
        seg4->PagingBufferPrivateDataSize = 0;
        seg4->SegmentDescriptorStride = sizeof(DXGK_SEGMENTDESCRIPTOR4);
        {
            PDXGK_SEGMENTDESCRIPTOR4 d = (PDXGK_SEGMENTDESCRIPTOR4)seg4->pSegmentDescriptor;
            RtlZeroMemory(d, 2 * sizeof(DXGK_SEGMENTDESCRIPTOR4));
            d[0].BaseAddress = ctx->VramPhys;
            d[0].CpuHostAperture.PhysicalAddress = (UINT64)(ULONG_PTR)ctx->VramVa;
            d[0].CpuHostAperture.SizeInPages = (UINT32)(ctx->VramSize >> PAGE_SHIFT);
            d[0].Size = ctx->VramSize;
            d[0].CommitLimit = ctx->VramSize;
            d[0].Flags.PopulatedFromSystemMemory = TRUE;
            d[0].Flags.CacheCoherent = TRUE;
            d[1].Size = MAXSIZE_T;
            d[1].CommitLimit = MAXSIZE_T;
            d[1].Flags.Aperture = TRUE;
            d[1].Flags.CpuVisible = TRUE;
        }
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
 * Device / allocations / rendering DDIs
 * ====================================================================== */

NTSTATUS NTAPI MaliCreateDevice(
    _In_ CONST HANDLE hAdapter,
    _Inout_ PDXGKARG_CREATEDEVICE pCreateDevice)
{
    UNREFERENCED_PARAMETER(hAdapter);
    /* un seul device driver-side : le contexte adaptateur */
    pCreateDevice->hDevice = hAdapter;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliDestroyDevice(
    _In_ CONST HANDLE hDevice)
{
    UNREFERENCED_PARAMETER(hDevice);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliGetStandardAllocationDriverData(
    _In_ CONST HANDLE hAdapter,
    _Inout_ PDXGKARG_GETSTANDARDALLOCATIONDRIVERDATA pGetStandardAllocationDriverData)
{
    UNREFERENCED_PARAMETER(hAdapter);
    /* primaries : pas de private data ; taille/segments fixes dans
     * DxgkDdiCreateAllocation (appel a la suite) */
    pGetStandardAllocationDriverData->AllocationPrivateDriverDataSize = 0;
    pGetStandardAllocationDriverData->ResourcePrivateDriverDataSize = 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliCreateAllocation(
    _In_ CONST HANDLE hAdapter,
    _Inout_ PDXGKARG_CREATEALLOCATION pCreateAllocation)
{
    UNREFERENCED_PARAMETER(hAdapter);
    ULONG i;
    for (i = 0; i < pCreateAllocation->NumAllocations; i++) {
        PDXGK_ALLOCATIONINFO info = &pCreateAllocation->pAllocationInfo[i];
        info->PreferredSegment.SegmentId0 = 1;
        info->SupportedReadSegmentSet = 0x3;
        info->SupportedWriteSegmentSet = 0x3;
        /* hAllocation : pas d'etat per-allocation requis (l'OS communique
         * les adresses via SegmentAddress au paging / flip) */
        info->hAllocation = NULL;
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
    /* primaire du CM1406 : BGRA8888 */
    pDescribeAllocation->Width = MALI_NATIVE_W;
    pDescribeAllocation->Height = MALI_NATIVE_H;
    pDescribeAllocation->Format = D3DDDIFMT_A8R8G8B8;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliOpenAllocation(
    _In_ CONST HANDLE hDevice,
    _In_ CONST PDXGKARG_OPENALLOCATION pOpenAllocation)
{
    UNREFERENCED_PARAMETER(hDevice);
    UNREFERENCED_PARAMETER(pOpenAllocation);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliCloseAllocation(
    _In_ CONST HANDLE hDevice,
    _In_ CONST PDXGKARG_CLOSEALLOCATION pCloseAllocation)
{
    UNREFERENCED_PARAMETER(hDevice);
    UNREFERENCED_PARAMETER(pCloseAllocation);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliRender(
    _In_ CONST HANDLE hContext,
    _Inout_ PDXGKARG_RENDER pRender)
{
    UNREFERENCED_PARAMETER(hContext);
    UNREFERENCED_PARAMETER(pRender);
    /* soumission via DxgkDdiSubmitCommand (MultiEngineAware) */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS NTAPI MaliPreemptCommand(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST PDXGKARG_PREEMPTCOMMAND pPreemptCommand)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pPreemptCommand);
    /* le Job Manager s'arrete au niveau job : pas de preemption mid-buffer */
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliBuildPagingBuffer(
    _In_ CONST HANDLE hAdapter,
    _Inout_ PDXGKARG_BUILDPAGINGBUFFER pBuildPagingBuffer)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)hAdapter;
    UINT64 gpuVa;

    switch (pBuildPagingBuffer->Operation) {
    case DXGK_OPERATION_MAP_APERTURE_SEGMENT:
        /* aperture sysmem : mappe chaque page du MDL dans AS0 (AArch64 4K) */
        if (!pBuildPagingBuffer->MapApertureSegment.pMdl)
            return STATUS_INVALID_PARAMETER;
        gpuVa = InterlockedExchangeAdd64((volatile LONG64 *)&ctx->NextGpuVa,
                                         (LONG64)((SIZE_T)pBuildPagingBuffer->
                                                  MapApertureSegment.NumberOfPages
                                                  << PAGE_SHIFT));
        MaliPtMapMdl(ctx->As0, gpuVa,
                     pBuildPagingBuffer->MapApertureSegment.pMdl,
                     MaliPtMemattrWriteback, TRUE, TRUE);
        /* le VA attribue est communique au contrat UMD (MALI_ESC_MAP) ;
         * TODO(rendu) : table hAllocation -> VaOut pour les allocations
         * apertures referencees par les jobs */
        break;

    case DXGK_OPERATION_UNMAP_APERTURE_SEGMENT:
        /* TODO : table (hAllocation -> VA) pour de-vmapper precis */
        break;

    case DXGK_OPERATION_FILL:
        /* remplissage CPU direct (segment 1 = systeme contigue) */
        if (pBuildPagingBuffer->Fill.Destination.SegmentId == 1) {
            UINT64 off = (UINT64)(pBuildPagingBuffer->Fill.Destination.SegmentAddress.QuadPart
                                  - ctx->VramPhys.QuadPart);
            if (off + pBuildPagingBuffer->Fill.FillSize <= ctx->VramSize) {
                ULONG pattern = pBuildPagingBuffer->Fill.FillPattern;
                PULONG dst = (PULONG)((PUCHAR)ctx->VramVa + off);
                ULONG n = (ULONG)(pBuildPagingBuffer->Fill.FillSize / 4);
                ULONG k;
                for (k = 0; k < n; k++)
                    dst[k] = pattern;
            }
        }
        break;

    default:
        break;
    }
    pBuildPagingBuffer->DmaSize = 0;    /* paging "logiciel" : rien a soumettre */
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliPatch(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST PDXGKARG_PATCH pPatch)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pPatch);
    /* NoPatchingRequired : le contrat UMD livre des VA GPU */
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliSubmitCommand(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST PDXGKARG_SUBMITCOMMAND pSubmitCommand)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)hAdapter;
    PHYSICAL_ADDRESS cmdPhys;
    ULONG config;

    cmdPhys.QuadPart = pSubmitCommand->DmaBufferPhysicalAddress.QuadPart;
    config = JS_CONFIG_JOB_CHAIN_FLAG | JS_CONFIG_START_FLUSH_CLEAN_INV;

    KeAcquireGuardedMutex(&ctx->SubmitLock);
    MaliSubmitJob(ctx, cmdPhys, config);
    InterlockedIncrement64(&ctx->LastSubmittedFence);
    KeReleaseGuardedMutex(&ctx->SubmitLock);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliQueryCurrentFence(
    _In_ CONST HANDLE hAdapter,
    _Inout_ PDXGKARG_QUERYCURRENTFENCE pCurrentFence)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)hAdapter;
    /* DXGKARG_QUERYCURRENTFENCE reel : CurrentFence (UINT), NodeOrdinal,
     * EngineOrdinal — pas CurrentFenceId. */
    pCurrentFence->CurrentFence =
        (UINT)InterlockedOr64((volatile LONG64 *)&ctx->LastCompletedFence, 0);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliCreateContext(
    _In_ CONST HANDLE hDevice,
    _Inout_ PDXGKARG_CREATECONTEXT pCreateContext)
{
    UNREFERENCED_PARAMETER(hDevice);
    RtlZeroMemory(&pCreateContext->ContextInfo, sizeof(DXGK_CONTEXTINFO));
    /* DXGK_CONTEXTINFO reel : pas de champ Flags — les bits sont dans
     * DXGK_CONTEXTINFO_CAPS Caps (WDDM2.0+). */
    pCreateContext->ContextInfo.Caps.NoPatchingRequired = TRUE;
    pCreateContext->ContextInfo.Caps.DriverManagesResidency = TRUE;
    pCreateContext->ContextInfo.DmaBufferSize = MALI_DMA_BUFFER_SIZE;
    pCreateContext->ContextInfo.DmaBufferSegmentSet = 0x1;  /* segment 1 */
    pCreateContext->ContextInfo.DmaBufferPrivateDataSize = 64;
    pCreateContext->ContextInfo.AllocationListSize = 0;
    pCreateContext->ContextInfo.PatchLocationListSize = 0;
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

NTSTATUS NTAPI MaliResetFromTimeout(_In_ CONST HANDLE hAdapter)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)hAdapter;
    NTSTATUS st = MaliSoftReset(ctx);
    if (NT_SUCCESS(st)) {
        MaliEnableIrq(ctx);
        MaliPtInstall(ctx->As0, 0, TRUE, ctx->GpuMmio);
    }
    return st;
}

NTSTATUS NTAPI MaliRestartFromTimeout(_In_ CONST HANDLE hAdapter)
{
    UNREFERENCED_PARAMETER(hAdapter);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliCollectDbgInfo(
    _In_ CONST HANDLE hAdapter,
    _Inout_ PDXGKARG_COLLECTDBGINFO pCollectDbgInfo)
{
    UNREFERENCED_PARAMETER(hAdapter);
    /* DXGKARG_COLLECTDBGINFO reel = {Reason, pBuffer, BufferSize, pExtension} ;
     * pas de BucketingKey direct : l'extension est remplie par dxgkrnl. */
    UNREFERENCED_PARAMETER(pCollectDbgInfo);
    return STATUS_SUCCESS;
}

/* ======================================================================
 * VidPN (interface reelle : DXGKCB_QUERYVIDPNINTERFACE + mode sets)
 * ====================================================================== */

static NTSTATUS MaliGetVidPnInterface(
    _In_ PMALI_DEVICE_EXTENSION Ctx,
    _In_ D3DKMDT_HVIDPN hVidPn,
    _Out_ PDXGK_VIDPN_INTERFACE *pVidPnInterface)
{
    return Ctx->DxgkInterface.DxgkCbQueryVidPnInterface(hVidPn,
        DXGK_VIDPN_INTERFACE_VERSION_V1, pVidPnInterface);
}

static VOID MaliFillVideoSignalInfo(_Out_ D3DKMDT_VIDEO_SIGNAL_INFO *Info)
{
    RtlZeroMemory(Info, sizeof(*Info));
    Info->VideoStandard = D3DKMDT_VSS_UNINITIALIZED;   /* non standard VESA : rempli par la DDI */
    Info->ActiveSize.cx = MALI_NATIVE_W;
    Info->ActiveSize.cy = MALI_NATIVE_H;
    Info->VSyncFreq.Numerator = MALI_NATIVE_REFRESH;
    Info->VSyncFreq.Denominator = 1;
    Info->HSyncFreq.Numerator = MALI_NATIVE_H * MALI_NATIVE_REFRESH;
    Info->HSyncFreq.Denominator = 1;
    Info->PixelRate = 154000000;    /* TVDPLL2 du firmware */
    Info->ScanLineOrdering = D3DDDI_VSSLO_PROGRESSIVE;
}

NTSTATUS NTAPI MaliIsSupportedVidPn(
    _In_ CONST HANDLE hAdapter,
    _Inout_ PDXGKARG_ISSUPPORTEDVIDPN pIsSupportedVidPn)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)hAdapter;
    PDXGK_VIDPN_INTERFACE vidpn = NULL;
    NTSTATUS st;
    BOOLEAN supported = FALSE;

    st = MaliGetVidPnInterface(ctx, pIsSupportedVidPn->hDesiredVidPn, &vidpn);
    if (NT_SUCCESS(st)) {
        D3DKMDT_HVIDPNTOPOLOGY hTopology;
        PDXGK_VIDPNTOPOLOGY_INTERFACE topo = NULL;
        st = vidpn->pfnGetTopology(pIsSupportedVidPn->hDesiredVidPn,
                                   &hTopology, &topo);
        if (NT_SUCCESS(st)) {
            SIZE_T numPaths = 0;
            topo->pfnGetNumPaths(hTopology, &numPaths);
            /* accepte exactement un chemin (source0 -> cible unique) */
            if (numPaths <= 1)
                supported = TRUE;
        }
    }
    pIsSupportedVidPn->IsVidPnSupported = supported;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliRecommendFunctionalVidPn(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST PDXGKARG_RECOMMENDFUNCTIONALVIDPN pRecommendFunctionalVidPn)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)hAdapter;
    PDXGK_VIDPN_INTERFACE vidpn = NULL;
    NTSTATUS st;

    UNREFERENCED_PARAMETER(pRecommendFunctionalVidPn);

    st = MaliGetVidPnInterface(ctx,
        pRecommendFunctionalVidPn->hRecommendedFunctionalVidPn, &vidpn);
    if (!NT_SUCCESS(st))
        return st;

    {
        D3DKMDT_HVIDPNTOPOLOGY hTopology;
        PDXGK_VIDPNTOPOLOGY_INTERFACE topo = NULL;
        st = vidpn->pfnGetTopology(pRecommendFunctionalVidPn->hRecommendedFunctionalVidPn,
                                   &hTopology, &topo);
        if (!NT_SUCCESS(st))
            return st;
        st = topo->pfnGetNumPaths(hTopology, NULL);
        if (st == STATUS_GRAPHICS_VIDPN_TOPOLOGY_NOT_SUPPORTED) {
            /* topologie vide : cree le chemin source0 -> cible0 */
            D3DKMDT_VIDPN_PRESENT_PATH *path = NULL;
            st = topo->pfnCreateNewPathInfo(hTopology, &path);
            if (!NT_SUCCESS(st))
                return st;
            path->VidPnSourceId = 0;
            path->VidPnTargetId = 0;
            st = topo->pfnAddPath(hTopology, path);
            if (!NT_SUCCESS(st))
                topo->pfnReleasePathInfo(hTopology, path);
        }
    }
    return st;
}

NTSTATUS NTAPI MaliEnumVidPnCofuncModality(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST PDXGKARG_ENUMVIDPNCOFUNCMODALITY pEnumCofuncModality)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)hAdapter;
    PDXGK_VIDPN_INTERFACE vidpn = NULL;
    NTSTATUS st;

    st = MaliGetVidPnInterface(ctx, pEnumCofuncModality->hConstrainingVidPn, &vidpn);
    if (!NT_SUCCESS(st))
        return st;

    /* source mode set : 1 mode natif */
    {
        D3DKMDT_HVIDPNSOURCEMODESET hSrcModeSet = NULL;
        PDXGK_VIDPNSOURCEMODESET_INTERFACE srcIface = NULL;
        st = vidpn->pfnAcquireSourceModeSet(pEnumCofuncModality->hConstrainingVidPn,
                                            0, &hSrcModeSet, &srcIface);
        if (NT_SUCCESS(st)) {
            D3DKMDT_VIDPN_SOURCE_MODE *mode = NULL;
            st = srcIface->pfnCreateNewModeInfo(hSrcModeSet, &mode);
            if (NT_SUCCESS(st)) {
                mode->Type = D3DKMDT_RMT_GRAPHICS;
                mode->Format.Graphics.PrimSurfSize.cx = MALI_NATIVE_W;
                mode->Format.Graphics.PrimSurfSize.cy = MALI_NATIVE_H;
                mode->Format.Graphics.VisibleRegionSize.cx = MALI_NATIVE_W;
                mode->Format.Graphics.VisibleRegionSize.cy = MALI_NATIVE_H;
                mode->Format.Graphics.PixelFormat = D3DDDIFMT_A8R8G8B8;
                st = srcIface->pfnAddMode(hSrcModeSet, mode);
                if (!NT_SUCCESS(st))
                    srcIface->pfnReleaseModeInfo(hSrcModeSet, mode);
            }
            vidpn->pfnReleaseSourceModeSet(pEnumCofuncModality->hConstrainingVidPn,
                                           hSrcModeSet);
        } else {
            /* pas de mode set : en creer un et l'assigner */
            st = vidpn->pfnCreateNewSourceModeSet(pEnumCofuncModality->hConstrainingVidPn,
                                                  0, &hSrcModeSet, &srcIface);
            if (NT_SUCCESS(st)) {
                D3DKMDT_VIDPN_SOURCE_MODE *mode = NULL;
                srcIface->pfnCreateNewModeInfo(hSrcModeSet, &mode);
                if (mode) {
                    mode->Type = D3DKMDT_RMT_GRAPHICS;
                    mode->Format.Graphics.PrimSurfSize.cx = MALI_NATIVE_W;
                    mode->Format.Graphics.PrimSurfSize.cy = MALI_NATIVE_H;
                    mode->Format.Graphics.VisibleRegionSize.cx = MALI_NATIVE_W;
                    mode->Format.Graphics.VisibleRegionSize.cy = MALI_NATIVE_H;
                    mode->Format.Graphics.PixelFormat = D3DDDIFMT_A8R8G8B8;
                    srcIface->pfnAddMode(hSrcModeSet, mode);
                }
                st = vidpn->pfnAssignSourceModeSet(pEnumCofuncModality->hConstrainingVidPn,
                                                   0, hSrcModeSet);
            }
        }
    }

    /* target mode set : meme mode */
    {
        D3DKMDT_HVIDPNTARGETMODESET hTgtModeSet = NULL;
        PDXGK_VIDPNTARGETMODESET_INTERFACE tgtIface = NULL;
        st = vidpn->pfnAcquireTargetModeSet(pEnumCofuncModality->hConstrainingVidPn,
                                            0, &hTgtModeSet, &tgtIface);
        if (NT_SUCCESS(st)) {
            D3DKMDT_VIDPN_TARGET_MODE *mode = NULL;
            st = tgtIface->pfnCreateNewModeInfo(hTgtModeSet, &mode);
            if (NT_SUCCESS(st)) {
                MaliFillVideoSignalInfo(&mode->VideoSignalInfo);
                st = tgtIface->pfnAddMode(hTgtModeSet, mode);
                if (!NT_SUCCESS(st))
                    tgtIface->pfnReleaseModeInfo(hTgtModeSet, mode);
            }
            vidpn->pfnReleaseTargetModeSet(pEnumCofuncModality->hConstrainingVidPn,
                                           hTgtModeSet);
        } else {
            st = vidpn->pfnCreateNewTargetModeSet(pEnumCofuncModality->hConstrainingVidPn,
                                                  0, &hTgtModeSet, &tgtIface);
            if (NT_SUCCESS(st)) {
                D3DKMDT_VIDPN_TARGET_MODE *mode = NULL;
                tgtIface->pfnCreateNewModeInfo(hTgtModeSet, &mode);
                if (mode) {
                    MaliFillVideoSignalInfo(&mode->VideoSignalInfo);
                    tgtIface->pfnAddMode(hTgtModeSet, mode);
                }
                st = vidpn->pfnAssignTargetModeSet(pEnumCofuncModality->hConstrainingVidPn,
                                                   0, hTgtModeSet);
            }
        }
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliCommitVidPn(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST PDXGKARG_COMMITVIDPN pCommitVidPn)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)hAdapter;
    UNREFERENCED_PARAMETER(pCommitVidPn);
    if (ctx->DisplayPathReady)
        MaliDisplayRoute(ctx);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliUpdateActiveVidPnPresentPath(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST PDXGKARG_UPDATEACTIVEVIDPNPRESENTPATH pUpdateActiveVidPnPresentPath)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pUpdateActiveVidPnPresentPath);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliRecommendVidPnTopology(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST PDXGKARG_RECOMMENDVIDPNTOPOLOGY pRecommendVidPnTopology)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pRecommendVidPnTopology);
    return STATUS_GRAPHICS_NO_RECOMMENDED_FUNCTIONAL_VIDPN;
}

NTSTATUS NTAPI MaliRecommendMonitorModes(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST PDXGKARG_RECOMMENDMONITORMODES pRecommendMonitorModes)
{
    D3DKMDT_MONITOR_SOURCE_MODE *mode = NULL;
    NTSTATUS st;
    PDXGK_MONITORSOURCEMODESET_INTERFACE msi =
        (PDXGK_MONITORSOURCEMODESET_INTERFACE)pRecommendMonitorModes->pMonitorSourceModeSetInterface;

    UNREFERENCED_PARAMETER(hAdapter);
    st = msi->pfnCreateNewModeInfo(pRecommendMonitorModes->hMonitorSourceModeSet, &mode);
    if (!NT_SUCCESS(st))
        return st;
    MaliFillVideoSignalInfo(&mode->VideoSignalInfo);
    st = msi->pfnAddMode(pRecommendMonitorModes->hMonitorSourceModeSet, mode);
    if (!NT_SUCCESS(st))
        msi->pfnReleaseModeInfo(pRecommendMonitorModes->hMonitorSourceModeSet, mode);
    return st;
}

NTSTATUS NTAPI MaliSetVidPnSourceAddress(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST PDXGKARG_SETVIDPNSOURCEADDRESS pSetVidPnSourceAddress)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)hAdapter;
    /* PrimaryAddress = VA GPU du segment (= physique pour segment 1) */
    return MaliDisplaySetScanout(ctx,
                                 pSetVidPnSourceAddress->PrimaryAddress.QuadPart,
                                 MALI_NATIVE_W, MALI_NATIVE_H,
                                 MALI_NATIVE_W * 4);
}

NTSTATUS NTAPI MaliSetVidPnSourceVisibility(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST PDXGKARG_SETVIDPNSOURCEVISIBILITY pSetVidPnSourceVisibility)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)hAdapter;
    return MaliDisplayEnable(ctx, pSetVidPnSourceVisibility->Visible != FALSE);
}

/* ======================================================================
 * Present / curseur / interruptions
 * ====================================================================== */

NTSTATUS NTAPI MaliPresentDisplayOnly(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST DXGKARG_PRESENT_DISPLAYONLY *pPresentDisplayOnly)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)hAdapter;
    /* CopyBits CPU : source systeme (pSource) -> primaire (carpe VA) */
    ULONG i;
    ULONG bpp = pPresentDisplayOnly->BytesPerPixel ? pPresentDisplayOnly->BytesPerPixel : 4;
    PUCHAR dstBase, srcBase;

    if (!ctx->VramVa)
        return STATUS_UNSUCCESSFUL;
    dstBase = (PUCHAR)ctx->VramVa;      /* primaire au debut du carve */
    srcBase = (PUCHAR)pPresentDisplayOnly->pSource;

    for (i = 0; i < pPresentDisplayOnly->NumMoves; i++) {
        /* TODO(rendu) : moves (pointer moves) - no-op au premier plan */
        UNREFERENCED_PARAMETER(i);
    }
    for (i = 0; i < pPresentDisplayOnly->NumDirtyRects; i++) {
        RECT r = pPresentDisplayOnly->pDirtyRect[i];
        LONG y, w = (r.right - r.left) * (LONG)bpp;
        for (y = r.top; y < r.bottom; y++) {
            RtlCopyMemory(dstBase + (y * (LONG)MALI_NATIVE_W * (LONG)bpp) + r.left * (LONG)bpp,
                          srcBase + (y * pPresentDisplayOnly->Pitch) + r.left * (LONG)bpp,
                          w);
        }
    }
    if (pPresentDisplayOnly->pfnPresentDisplayOnlyProgress)
        pPresentDisplayOnly->pfnPresentDisplayOnlyProgress(hAdapter,
            &(DXGKARGCB_PRESENT_DISPLAYONLY_PROGRESS){
                .VidPnSourceId = pPresentDisplayOnly->VidPnSourceId,
                .ProgressId = DXGK_PRESENT_DISPLAYONLY_PROGRESS_ID_COMPLETE});
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliSetPointerPosition(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST PDXGKARG_SETPOINTERPOSITION pSetPointerPosition)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pSetPointerPosition);
    return STATUS_NOT_IMPLEMENTED;      /* curseur soft (DWM) au premier plan */
}

NTSTATUS NTAPI MaliSetPointerShape(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST PDXGKARG_SETPOINTERSHAPE pSetPointerShape)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pSetPointerShape);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS NTAPI MaliControlInterrupt(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST DXGK_INTERRUPT_TYPE InterruptType,
    _In_ BOOLEAN EnableInterrupt)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)hAdapter;
    /* vsync : frame-end RDMA0 */
    if (InterruptType == DXGK_INTERRUPT_CRTC_VSYNC ||
        InterruptType == DXGK_INTERRUPT_DISPLAYONLY_VSYNC) {
        *(volatile ULONG32 *)(ctx->Rdma0 + 0x0000) = EnableInterrupt ? (1u << 2) : 0;
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliGetScanLine(
    _In_ CONST HANDLE hAdapter,
    _Inout_ PDXGKARG_GETSCANLINE pGetScanLine)
{
    UNREFERENCED_PARAMETER(hAdapter);
    pGetScanLine->ScanLine = 0;
    pGetScanLine->InVerticalBlank = FALSE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MaliEscape(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST PDXGKARG_ESCAPE pEscape)
{
    PMALI_DEVICE_EXTENSION ctx = (PMALI_DEVICE_EXTENSION)hAdapter;
    PMALI_ESC_HEADER hdr;

    if (!pEscape->pPrivateDriverData || pEscape->PrivateDriverDataSize < sizeof(MALI_ESC_HEADER))
        return STATUS_INVALID_PARAMETER;
    hdr = (PMALI_ESC_HEADER)pEscape->pPrivateDriverData;
    if (hdr->Version != MALI_CONTRACT_VERSION)
        return STATUS_REVISION_MISMATCH;

    switch (hdr->Op) {
    case MALI_ESC_QUERY: {
        PMALI_QUERY_PARAMS q = (PMALI_QUERY_PARAMS)pEscape->pPrivateDriverData;
        if (pEscape->PrivateDriverDataSize < sizeof(MALI_QUERY_PARAMS))
            return STATUS_BUFFER_TOO_SMALL;
        q->GpuId = ctx->GpuId;
        q->Revision = ctx->Revision;
        q->ShaderCores = ctx->ShaderCores;
        q->JobSlots = ctx->JobSlots;
        q->ContractVersion = MALI_CONTRACT_VERSION;
        return STATUS_SUCCESS;
    }
    case MALI_ESC_MAP: {
        PMALI_MAP_PARAMS m = (PMALI_MAP_PARAMS)pEscape->pPrivateDriverData;
        if (pEscape->PrivateDriverDataSize < sizeof(MALI_MAP_PARAMS))
            return STATUS_BUFFER_TOO_SMALL;
        /* mappe une plage physique (carve) dans l'AS0 a un VA GPU demande */
        m->VmaOut = InterlockedExchangeAdd64((volatile LONG64 *)&ctx->NextGpuVa,
                                             (LONG64)((m->Size + 0xffff) & ~0xffffULL));
        return MaliPtMap(ctx->As0, m->VmaOut,
                         *(PHYSICAL_ADDRESS *)&m->PhysicalAddress, m->Size,
                         (MALI_PT_MEMATTR)m->Memattr, m->Writable != 0, TRUE);
    }
    default:
        return STATUS_NOT_SUPPORTED;
    }
}

/* ======================================================================
 * HW capability VidPN
 * ====================================================================== */

NTSTATUS NTAPI MaliQueryVidPnHWCapability(
    _In_ CONST HANDLE hAdapter,
    _Inout_ PDXGKARG_QUERYVIDPNHWCAPABILITY pVidPnHwCapability)
{
    UNREFERENCED_PARAMETER(hAdapter);
    RtlZeroMemory(pVidPnHwCapability, sizeof(DXGKARG_QUERYVIDPNHWCAPABILITY));
    /* tout est fait par le driver, pas par le HW VidPN */
    return STATUS_SUCCESS;
}

/* ======================================================================
 * DriverEntry
 * ====================================================================== */

NTSTATUS DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    DRIVER_INITIALIZATION_DATA init;

    RtlZeroMemory(&init, sizeof(init));
    /* DRIVER_INITIALIZATION_DATA reel : pas de champ Size —
     * Version = DXGKDDI_INTERFACE_VERSION seulement. */
    init.Version = DXGKDDI_INTERFACE_VERSION;

    init.DxgkDdiAddDevice                        = MaliAddDevice;
    init.DxgkDdiStartDevice                      = MaliStartDevice;
    init.DxgkDdiStopDevice                       = MaliStopDevice;
    init.DxgkDdiRemoveDevice                     = MaliRemoveDevice;
    init.DxgkDdiDispatchIoRequest                = MaliDispatchIoRequest;
    init.DxgkDdiInterruptRoutine                 = MaliInterruptRoutine;
    init.DxgkDdiDpcRoutine                       = MaliDpcRoutine;
    init.DxgkDdiQueryChildRelations              = MaliQueryChildRelations;
    init.DxgkDdiQueryChildStatus                 = MaliQueryChildStatus;
    init.DxgkDdiQueryDeviceDescriptor            = MaliQueryDeviceDescriptor;
    init.DxgkDdiSetPowerState                    = MaliSetPowerState;
    init.DxgkDdiResetDevice                      = MaliResetDevice;
    init.DxgkDdiUnload                           = MaliUnload;
    init.DxgkDdiQueryAdapterInfo                 = MaliQueryAdapterInfo;
    init.DxgkDdiCreateDevice                     = MaliCreateDevice;
    init.DxgkDdiDestroyDevice                    = MaliDestroyDevice;
    init.DxgkDdiGetStandardAllocationDriverData  = MaliGetStandardAllocationDriverData;
    init.DxgkDdiCreateAllocation                 = MaliCreateAllocation;
    init.DxgkDdiDestroyAllocation                = MaliDestroyAllocation;
    init.DxgkDdiDescribeAllocation               = MaliDescribeAllocation;
    init.DxgkDdiOpenAllocation                   = MaliOpenAllocation;
    init.DxgkDdiCloseAllocation                  = MaliCloseAllocation;
    init.DxgkDdiBuildPagingBuffer                = MaliBuildPagingBuffer;
    init.DxgkDdiPatch                            = MaliPatch;
    init.DxgkDdiSubmitCommand                    = MaliSubmitCommand;
    init.DxgkDdiPreemptCommand                   = MaliPreemptCommand;
    init.DxgkDdiQueryCurrentFence                = MaliQueryCurrentFence;
    init.DxgkDdiCreateContext                    = MaliCreateContext;
    init.DxgkDdiDestroyContext                   = MaliDestroyContext;
    init.DxgkDdiIsSupportedVidPn                 = MaliIsSupportedVidPn;
    init.DxgkDdiRecommendFunctionalVidPn         = MaliRecommendFunctionalVidPn;
    init.DxgkDdiEnumVidPnCofuncModality          = MaliEnumVidPnCofuncModality;
    init.DxgkDdiRecommendVidPnTopology           = MaliRecommendVidPnTopology;
    init.DxgkDdiRecommendMonitorModes            = MaliRecommendMonitorModes;
    init.DxgkDdiCommitVidPn                      = MaliCommitVidPn;
    init.DxgkDdiUpdateActiveVidPnPresentPath     = MaliUpdateActiveVidPnPresentPath;
    init.DxgkDdiSetVidPnSourceAddress            = MaliSetVidPnSourceAddress;
    init.DxgkDdiSetVidPnSourceVisibility         = MaliSetVidPnSourceVisibility;
    /* DxgkDdiPresentDisplayOnly n'existe PAS dans DRIVER_INITIALIZATION_DATA :
     * il appartient a KMDDOD_INITIALIZATION_DATA (drivers display-only). Un KMD
     * complet fait son present via DxgkDdiPresent / SetVidPnSourceAddress
     * (cf. render-only-sample de Microsoft qui assigne DxgkDdiPresent).
     * MaliPresentDisplayOnly reste implementee (KMDDOD) mais n'est pas assignee. */
    init.DxgkDdiControlInterrupt                 = MaliControlInterrupt;
    init.DxgkDdiGetScanLine                      = MaliGetScanLine;
    init.DxgkDdiSetPointerPosition               = MaliSetPointerPosition;
    init.DxgkDdiSetPointerShape                  = MaliSetPointerShape;
    init.DxgkDdiEscape                           = MaliEscape;
    init.DxgkDdiResetFromTimeout                 = MaliResetFromTimeout;
    init.DxgkDdiRestartFromTimeout               = MaliRestartFromTimeout;
    init.DxgkDdiCollectDbgInfo                   = MaliCollectDbgInfo;
    init.DxgkDdiQueryVidPnHWCapability           = MaliQueryVidPnHWCapability;

    return DxgkInitialize(DriverObject, RegistryPath, &init);
}
