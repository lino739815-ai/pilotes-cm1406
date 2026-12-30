// SPDX-License-Identifier: MIT
/*
 * display.c - Pilote KMDF diagnostique du chemin display du CM1406 (MT8189).
 *
 * Role : verifier le chemin OVL0 -> RDMA0 -> COMP_CB4 -> DVO0 -> eDP, exposer
 * l'interface GUID_DEVINTERFACE_CM1406_DISPLAY et journaliser l'etat des
 * blocs. Le scanout reel est fait par le miniport Mali ; ce pilote sert
 * d'outil de terrain pour le bring-up.
 */

#include <ntddk.h>
#include <wdf.h>
/* INITGUID : display.h fait un DEFINE_GUID qui, sans ce define, ne declare
 * qu'un extern (LNK2001 GUID_DEVINTERFACE_CM1406_DISPLAY). */
#include <initguid.h>
#include "display.h"
#include "disp_hw.h"

#define DEVICE_NAME L"\\Device\\Cm1406Display"
#define DOS_NAME    L"\\DosDevices\\Cm1406Display"

typedef struct _DEVICE_CONTEXT {
    WDFDEVICE   Device;
    PUCHAR      Mmsys;
    PUCHAR      Mutex;
    PUCHAR      Ovl0;
    PUCHAR      Rdma0;
    PUCHAR      Dvo0;
    BOOLEAN     AllMapped;
} DEVICE_CONTEXT, *PDEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DEVICE_CONTEXT, GetCtx)

static BOOLEAN MapBlock(PUCHAR *Dst, UINT64 Phys, ULONG Size)
{
    PHYSICAL_ADDRESS pa;
    pa.QuadPart = Phys;
    *Dst = (PUCHAR)MmMapIoSpaceEx(pa, Size, PAGE_READWRITE | PAGE_NOCACHE);
    return *Dst != NULL;
}

static VOID ReadId(
    _In_ WDFDEVICE Device,
    _Out_ DISPLAY_HW_INFO *Info)
{
    PDEVICE_CONTEXT ctx = GetCtx(Device);

    RtlZeroMemory(Info, sizeof(*Info));
    Info->Magic = DISPLAY_HW_INFO_MAGIC;
    Info->Ovl0En       = ctx->Ovl0  ? *(volatile ULONG32 *)(ctx->Ovl0  + 0x000c) : 0;
    Info->Rdma0En      = ctx->Rdma0 ? *(volatile ULONG32 *)(ctx->Rdma0 + 0x0010) : 0;
    Info->MutexSof     = ctx->Mutex ? *(volatile ULONG32 *)(ctx->Mutex + 0x002c) : 0;
    Info->MutexMod0    = ctx->Mutex ? *(volatile ULONG32 *)(ctx->Mutex + 0x0030) : 0;
    /* crossbars du chemin principal (valeurs attendues du patch mainline) */
    Info->Ovl0Out0Mout = ctx->Mmsys ? *(volatile ULONG32 *)(ctx->Mmsys + 0x0c10) : 0;
    Info->CompCb4Mout  = ctx->Mmsys ? *(volatile ULONG32 *)(ctx->Mmsys + 0x0d80) : 0;
    Info->Dvo0En       = ctx->Dvo0  ? *(volatile ULONG32 *)(ctx->Dvo0  + 0x0000) : 0;
}

static VOID FileEvtIoDeviceControl(
    _In_ WDFQUEUE Queue,
    _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength,
    _In_ size_t InputBufferLength,
    _In_ ULONG IoControlCode)
{
    WDFDEVICE device = WdfIoQueueGetDevice(Queue);
    NTSTATUS st = STATUS_INVALID_DEVICE_REQUEST;
    PVOID buf = NULL;
    size_t len = 0;

    UNREFERENCED_PARAMETER(InputBufferLength);

    switch (IoControlCode) {
    case IOCTL_CM1406_DISPLAY_QUERY:
        if (OutputBufferLength >= sizeof(DISPLAY_HW_INFO) &&
            NT_SUCCESS(WdfRequestRetrieveOutputBuffer(Request,
                        sizeof(DISPLAY_HW_INFO), &buf, &len))) {
            ReadId(device, (PDISPLAY_HW_INFO)buf);
            st = STATUS_SUCCESS;
        }
        break;
    default:
        break;
    }
    WdfRequestCompleteWithInformation(Request, st,
                                      NT_SUCCESS(st) ? len : 0);
}

static VOID FileEvtFileCleanup(_In_ WDFFILEOBJECT FileObject)
{
    UNREFERENCED_PARAMETER(FileObject);
}

static VOID DisplayEvtDeviceCleanup(_In_ WDFOBJECT Object)
{
    PDEVICE_CONTEXT ctx = GetCtx((WDFDEVICE)Object);
    UNICODE_STRING dosName = RTL_CONSTANT_STRING(DOS_NAME);

    if (ctx->Mmsys)  MmUnmapIoSpace(ctx->Mmsys, 0x1000);
    if (ctx->Mutex)  MmUnmapIoSpace(ctx->Mutex, 0x1000);
    if (ctx->Ovl0)   MmUnmapIoSpace(ctx->Ovl0, 0x1000);
    if (ctx->Rdma0)  MmUnmapIoSpace(ctx->Rdma0, 0x1000);
    if (ctx->Dvo0)   MmUnmapIoSpace(ctx->Dvo0, 0x1000);
    IoDeleteSymbolicLink(&dosName);
}

NTSTATUS EvtDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    UNREFERENCED_PARAMETER(Driver);
    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_FILEOBJECT_CONFIG fileCfg;
    WDF_IO_QUEUE_CONFIG queueCfg;
    WDFDEVICE device;
    PDEVICE_CONTEXT ctx;
    UNICODE_STRING devName = RTL_CONSTANT_STRING(DEVICE_NAME);
    UNICODE_STRING dosName = RTL_CONSTANT_STRING(DOS_NAME);
    DECLARE_CONST_UNICODE_STRING(sddl, L"D:P(A;;GA;;;WD)");
    NTSTATUS st;

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, DEVICE_CONTEXT);
    attrs.EvtCleanupCallback = DisplayEvtDeviceCleanup;
    /* Signatures WDF reelles (wdfdevice.h) : WdfDeviceInitAssignName ne prend
     * qu'un UNICODE_STRING ; WdfDeviceInitAssignSDDLString n'a PAS de
     * parametre de type d'objet (contrairement aux vieux stubs). */
    st = WdfDeviceInitAssignName(DeviceInit, &devName);
    if (!NT_SUCCESS(st))
        return st;
    st = WdfDeviceInitAssignSDDLString(DeviceInit, &sddl);
    if (!NT_SUCCESS(st))
        return st;

    WDF_FILEOBJECT_CONFIG_INIT(&fileCfg, NULL, FileEvtFileCleanup, NULL);
    WdfDeviceInitSetFileObjectConfig(DeviceInit, &fileCfg, WDF_NO_OBJECT_ATTRIBUTES);
    WdfDeviceInitSetDeviceType(DeviceInit, FILE_DEVICE_UNKNOWN);

    st = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(st))
        return st;

    ctx = GetCtx(device);
    ctx->Device = device;
    ctx->AllMapped =
        MapBlock(&ctx->Mmsys, MT8189_MMSYS_BASE, 0x1000) &&
        MapBlock(&ctx->Mutex, MT8189_MUTEX_BASE, 0x1000) &&
        MapBlock(&ctx->Ovl0, MT8189_OVL0_BASE, 0x1000) &&
        MapBlock(&ctx->Rdma0, MT8189_RDMA0_BASE, 0x1000) &&
        MapBlock(&ctx->Dvo0, MT8189_DVO0_BASE, 0x1000);
    if (!ctx->AllMapped)
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "Cm1406Display: mapping MMIO incomplet (DSDT a confirmer)\n"));

    st = WdfDeviceCreateSymbolicLink(device, &dosName);
    if (!NT_SUCCESS(st))
        return st;

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queueCfg, WdfIoQueueDispatchSequential);
    queueCfg.EvtIoDeviceControl = FileEvtIoDeviceControl;
    st = WdfIoQueueCreate(device, &queueCfg, WDF_NO_OBJECT_ATTRIBUTES, NULL);
    if (!NT_SUCCESS(st))
        return st;

    return WdfDeviceCreateDeviceInterface(device,
        &GUID_DEVINTERFACE_CM1406_DISPLAY, NULL);
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject,
                     _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG cfg;

    WDF_DRIVER_CONFIG_INIT(&cfg, EvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath,
                           WDF_NO_OBJECT_ATTRIBUTES, &cfg, NULL);
}
