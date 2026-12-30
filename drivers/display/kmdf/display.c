/*
 * display.c — Pilote KMDF du contrôleur d'affichage MT8189 (DDP / eDP)
 * ASUS Chromebook CM1406 / Google tarkin.
 *
 * Étape actuelle : énumération + mapping des fenêtres de registres DDP.
 * La programmation de OVL0 -> RDMA0 -> COMP0_OUT_CB4 -> eDP est l'étape 2
 * de docs/roadmap.md.
 */

#include <ntddk.h>
#include <wdf.h>
#include "display.h"

typedef struct _DISP_DEVICE {
    WDFDEVICE   WdfDevice;
    PVOID       OvlBase;
    SIZE_T      OvlLength;
    PVOID       RdmaBase;
    SIZE_T      RdmaLength;
    PVOID       EdpBase;
    SIZE_T      EdpLength;
} DISP_DEVICE, *PDISP_DEVICE;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DISP_DEVICE, DispGetDeviceContext);

EVT_WDF_DRIVER_DEVICE_ADD DispEvtDeviceAdd;
EVT_WDF_DEVICE_PREPARE_HARDWARE DispEvtDevicePrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE DispEvtDeviceReleaseHardware;

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG Config;

    WDF_DRIVER_CONFIG_INIT(&Config, DispEvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath,
                           WDF_NO_OBJECT_ATTRIBUTES, &Config,
                           WDF_NO_HANDLE);
}

NTSTATUS DispEvtDeviceAdd(WDFDRIVER Driver, PWDFDEVICE_INIT DeviceInit)
{
    WDFDEVICE Device;
    NTSTATUS Status;
    WDF_OBJECT_ATTRIBUTES Attributes;

    UNREFERENCED_PARAMETER(Driver);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, DISP_DEVICE);
    Status = WdfDeviceCreate(&DeviceInit, &Attributes, &Device);
    if (!NT_SUCCESS(Status)) {
        return Status;
    }

    return WdfDeviceCreateDeviceInterface(
        Device, &GUID_DEVINTERFACE_CM1406_DISPLAY, NULL);
}

NTSTATUS DispEvtDevicePrepareHardware(WDFDEVICE Device,
                                      WDFCMRESLIST ResourcesRaw,
                                      WDFCMRESLIST ResourcesTranslated)
{
    PDISP_DEVICE Ctx = DispGetDeviceContext(Device);
    ULONG i, Count;

    Count = WdfCmResourceListGetCount(ResourcesTranslated);
    for (i = 0; i < Count; i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Desc =
            WdfCmResourceListGetDescriptor(ResourcesTranslated, i);

        if (!Desc) {
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        }
        if (Desc->Type != CmResourceTypeMemory) {
            continue;
        }

        /*
         * Répartir les fenêtres selon l'ordre du DSDT une fois les adresses
         * confirmées : OVL0, RDMA0, COMP0, contrôleur eDP.
         * Pour l'instant, mapper la première fenêtre dans OvlBase.
         */
        if (!Ctx->OvlBase) {
            Ctx->OvlLength = Desc->u.Memory.Length;
            Ctx->OvlBase = MmMapIoSpace(Desc->u.Memory.Start,
                                        Ctx->OvlLength, MmNonCached);
            if (!Ctx->OvlBase) {
                return STATUS_INSUFFICIENT_RESOURCES;
            }
        }
    }

    /*
     * TODO (étape 2) :
     *  1. activer le domaine MTCMOS display et les horloges DDP/eDP ;
     *  2. lire l'EDID de la dalle eDP et programmer ses timings ;
     *  3. programmer OVL0 -> RDMA0 -> COMP0_OUT_CB4 -> eDP ;
     *  4. démarrer le balayage sur un framebuffer linéaire.
     */

    UNREFERENCED_PARAMETER(ResourcesRaw);
    return STATUS_SUCCESS;
}

NTSTATUS DispEvtDeviceReleaseHardware(WDFDEVICE Device,
                                      WDFCMRESLIST ResourcesTranslated)
{
    PDISP_DEVICE Ctx = DispGetDeviceContext(Device);

    if (Ctx->OvlBase) {
        MmUnmapIoSpace(Ctx->OvlBase, Ctx->OvlLength);
        Ctx->OvlBase = NULL;
    }
    if (Ctx->RdmaBase) {
        MmUnmapIoSpace(Ctx->RdmaBase, Ctx->RdmaLength);
        Ctx->RdmaBase = NULL;
    }
    if (Ctx->EdpBase) {
        MmUnmapIoSpace(Ctx->EdpBase, Ctx->EdpLength);
        Ctx->EdpBase = NULL;
    }

    UNREFERENCED_PARAMETER(ResourcesTranslated);
    return STATUS_SUCCESS;
}
