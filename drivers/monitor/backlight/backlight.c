// SPDX-License-Identifier: MIT
/*
 * backlight.c - Backlight eDP du CM1406 (MT8189 disp_pwm0, compatible mt8183).
 *
 * pwm@1100e000 ("mediatek,mt8183-disp-pwm") : layout mt8183 de pwm-mtk-disp :
 *   EN   0x00 (bit 0)
 *   CON0 0x18 : CLKDIV bits 25..16 | HIGH_WIDTH bits 11..0   (12 bits)
 *   CON1 0x1c : HIGH_WIDTH bits 28..16                        (13 bits)
 * Rappel Linux : period = high_width sur CON0[11:0], duty = CON1[28:16]?
 * (le pilote Linux ecrit clkdiv sur CON0[25:16] et high sur CON1[28:16],
 *  period sur CON0[11:0]).
 *
 * Branche enable : GPIO 13 (backlight_en), alim panel : GPIO 25
 * (pp3300_edp_x) - a router via ACPI GpioIo si le DSDT les expose
 * (tools/dsdt-dump.ps1) ; ce pilote n'adresse que le PWM.
 */

#include <ntddk.h>
#include <wdf.h>
#include "backlight.h"

#define DEVICE_NAME L"\\Device\\Cm1406Backlight"
#define DOS_NAME    L"\\DosDevices\\Cm1406Backlight"

#define PWM_EN_REG      0x00
#define PWM_EN          0x1
#define PWM_CON0_REG    0x18
#define PWM_CON1_REG    0x1c
#define PWM_CLKDIV_MAX  0x3ff

/* horloge source CLK_PERAO_DISP_PWM0 : a confirmer ; 26MHz typique mtk */
#define PWM_SRC_FREQ_HZ 26000000

typedef struct _DEVICE_CONTEXT {
    WDFDEVICE   Device;
    PUCHAR      PwmBase;
    UINT32      PeriodCounter;   /* compte de periode (12 bits) */
} DEVICE_CONTEXT, *PDEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DEVICE_CONTEXT, GetBlCtx)

static VOID PwmSetBrightness(PDEVICE_CONTEXT Ctx, UINT32 Percent)
{
    volatile ULONG32 *pwm = (volatile ULONG32 *)Ctx->PwmBase;
    UINT32 period = Ctx->PeriodCounter;
    UINT32 high, clkdiv = 0, con0, con1;

    if (period == 0)
        period = 1023;
    if (Percent > 100)
        Percent = 100;
    high = period * Percent / 100;

    /* clkdiv : division pour tenir ~100Hz..10kHz de balayage */
    while ((PWM_SRC_FREQ_HZ / ((clkdiv + 1) * period)) > 10000 && clkdiv < PWM_CLKDIV_MAX)
        clkdiv++;

    con0 = ((clkdiv & PWM_CLKDIV_MAX) << 16) | (period & 0xfff);
    con1 = ((high & 0x1fff) << 16);
    pwm[PWM_CON0_REG / 4] = con0;
    pwm[PWM_CON1_REG / 4] = con1;
    pwm[PWM_EN_REG / 4] = (Percent == 0) ? 0 : PWM_EN;
}

static VOID BlEvtIoDeviceControl(
    _In_ WDFQUEUE Queue, _In_ WDFREQUEST Request,
    _In_ size_t OutLen, _In_ size_t InLen, _In_ ULONG IoControlCode)
{
    PDEVICE_CONTEXT ctx = GetBlCtx(WdfIoQueueGetDevice(Queue));
    NTSTATUS st = STATUS_INVALID_DEVICE_REQUEST;
    PVOID buf = NULL;
    size_t len = 0;

    switch (IoControlCode) {
    case IOCTL_CM1406_BACKLIGHT_SET: {
        UINT32 percent;
        if (InLen >= sizeof(UINT32) &&
            NT_SUCCESS(WdfRequestRetrieveInputBuffer(Request, sizeof(UINT32), &buf, &len))) {
            percent = *(UINT32 *)buf;
            PwmSetBrightness(ctx, percent);
            st = STATUS_SUCCESS;
        }
        break;
    }
    case IOCTL_CM1406_BACKLIGHT_QUERY:
        if (OutLen >= sizeof(UINT32) &&
            NT_SUCCESS(WdfRequestRetrieveOutputBuffer(Request, sizeof(UINT32), &buf, &len))) {
            volatile ULONG32 *pwm = (volatile ULONG32 *)ctx->PwmBase;
            UINT32 period = pwm[PWM_CON0_REG / 4] & 0xfff;
            UINT32 high = (pwm[PWM_CON1_REG / 4] >> 16) & 0x1fff;
            *(UINT32 *)buf = period ? (high * 100 / period) : 0;
            st = STATUS_SUCCESS;
        }
        break;
    default:
        break;
    }
    UNREFERENCED_PARAMETER(OutLen);
    WdfRequestCompleteWithInformation(Request, st, NT_SUCCESS(st) ? len : 0);
}

NTSTATUS EvtDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_IO_QUEUE_CONFIG queueCfg;
    WDFDEVICE device;
    PDEVICE_CONTEXT ctx;
    UNICODE_STRING devName = RTL_CONSTANT_STRING(DEVICE_NAME);
    UNICODE_STRING dosName = RTL_CONSTANT_STRING(DOS_NAME);
    PHYSICAL_ADDRESS pa;
    DECLARE_CONST_UNICODE_STRING(sddl, L"D:P(A;;GA;;;WD)");
    NTSTATUS st;

    UNREFERENCED_PARAMETER(Driver);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, DEVICE_CONTEXT);
    /* Signatures WDF reelles (wdfdevice.h) — cf. display.c */
    WdfDeviceInitAssignName(DeviceInit, &devName);
    WdfDeviceInitAssignSDDLString(DeviceInit, &sddl);
    WdfDeviceInitSetDeviceType(DeviceInit, FILE_DEVICE_UNKNOWN);
    st = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(st))
        return st;

    ctx = GetBlCtx(device);
    ctx->Device = device;
    pa.QuadPart = 0x1100e000;              /* disp_pwm0 */
    ctx->PwmBase = (PUCHAR)MmMapIoSpaceEx(pa, 0x100, PAGE_READWRITE | PAGE_NOCACHE);
    if (!ctx->PwmBase)
        return STATUS_INSUFFICIENT_RESOURCES;
    ctx->PeriodCounter = 1023;

    st = WdfDeviceCreateSymbolicLink(device, &dosName);
    if (!NT_SUCCESS(st))
        return st;

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queueCfg, WdfIoQueueDispatchSequential);
    queueCfg.EvtIoDeviceControl = BlEvtIoDeviceControl;
    st = WdfIoQueueCreate(device, &queueCfg, WDF_NO_OBJECT_ATTRIBUTES, NULL);
    if (!NT_SUCCESS(st))
        return st;

    /* backlight "on" par defaut, niveau CSS ~56% (ChromeOS : 576/1023) */
    PwmSetBrightness(ctx, 56);
    return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject,
                     _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG cfg;
    WDF_DRIVER_CONFIG_INIT(&cfg, EvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath,
                           WDF_NO_OBJECT_ATTRIBUTES, &cfg, NULL);
}
