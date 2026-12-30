// SPDX-License-Identifier: MIT
/*
 * mali_dd.h - Structures de contexte du miniport WDDM Mali-G57 (MT8189).
 */

#ifndef _MALI_DD_H_
#define _MALI_DD_H_

#include <ntddk.h>
#include <d3dkmddi.h>
#include <displib.h>
#include "mali_hw.h"
#include "mali_pt.h"

#define MALI_POOL_TAG 'MGLK'

/* Mode de fonctionnement, reflete les caps announces au DWM */
#define MALI_FEATURE_RENDER         0x0001  /* job manager operationnel */
#define MALI_FEATURE_PRESENT        0x0002  /* scanout OVL0 operationnel */
#define MALI_FEATURE_VSYNC          0x0004  /* interruption RDMA/DVO */
#define MALI_FEATURE_VULKAN_ICD     0x0008  /* ICD panvk present (mesa-umd) */

typedef struct _MALI_DEVICE_EXTENSION {
    /* ressources du WDM */
    PDEVICE_OBJECT                  PhysicalDeviceObject;
    PDEVICE_OBJECT                  FunctionalDeviceObject;
    PDEVICE_OBJECT                  NextDeviceObject;
    DEVICE_POWER_STATE              DevicePowerState;

    /* registres */
    PUCHAR                          GpuMmio;            /* 0x13000000 */
    PUCHAR                          MfgCfg;             /* 0x13fbf000 */
    PHYSICAL_ADDRESS                GpuMmioPhys;
    ULONG                           GpuMmioSize;

    /* identite materielle */
    ULONG32                         GpuId;              /* 0x9093 attendu */
    ULONG32                         Revision;
    ULONG32                         ShaderCores;        /* popcount(SHADER_PRESENT) */
    ULONG32                         JobSlots;           /* JS_PRESENT */
    ULONG32                         Features;

    /* memoire locale (segment 1) : bloc contigue reserve au StartDevice */
    PVOID                           VramVa;
    PHYSICAL_ADDRESS                VramPhys;
    SIZE_T                          VramSize;
    SIZE_T                          VramUsed;

    /* MMU GPU : un seul address space (AS0) pour tout le rendu */
    PMALI_AS                        As0;
    ULONG64                         NextVramVa;

    /* interruption */
    ULONG                           InterruptLevel;

    /* display */
    PUCHAR                          Mmsys;              /* 0x14000000 */
    PUCHAR                          Mutex;              /* 0x14001000 */
    PUCHAR                          Ovl0;               /* 0x14002000 */
    PUCHAR                          Rdma0;              /* 0x14006000 */
    PUCHAR                          Dvo0;               /* 0x14017000 */
    BOOLEAN                         DisplayPathReady;

    /* etat scanout */
    UINT64                          PrimaryPhys;
    ULONG                           PrimaryWidth;
    ULONG                           PrimaryHeight;
    ULONG                           PrimaryPitch;
    BOOLEAN                         SourceVisible;

    /* fences rendu : compteur JS0 completion */
    volatile LONG64                 LastSubmittedFence;
    volatile LONG64                 LastCompletedFence;

    /* contexte UMD (contract mesadrv, voir drivers/mesa-umd/) */
    BOOLEAN                         MesaContractActive;

    /* sync */
    KSPIN_LOCK                      HwLock;
    KGUARDED_MUTEX                  SubmitLock;
} MALI_DEVICE_EXTENSION, *PMALI_DEVICE_EXTENSION;

/* gpu_mali.c - PnP / DDI racine */
NTSTATUS MaliStartDevice(IN PMALI_DEVICE_EXTENSION Ctx, IN PCM_RESOURCE_LIST Resources);
NTSTATUS MaliStopDevice(IN PMALI_DEVICE_EXTENSION Ctx);
ULONG32  MaliReadGpuId(IN PUCHAR Mmio);

/* mali_hw.c - bring-up / job manager */
NTSTATUS MaliPowerOn(IN PMALI_DEVICE_EXTENSION Ctx);
NTSTATUS MaliSoftReset(IN PMALI_DEVICE_EXTENSION Ctx);
NTSTATUS MaliEnableIrq(IN PMALI_DEVICE_EXTENSION Ctx);
VOID     MaliSubmitJob(IN PMALI_DEVICE_EXTENSION Ctx,
                       IN PHYSICAL_ADDRESS JobDescPhys,
                       IN ULONG Config);
VOID     MaliCacheFlush(IN PMALI_DEVICE_EXTENSION Ctx, IN ULONG FlushId);
BOOLEAN  MaliIrqHandler(IN PMALI_DEVICE_EXTENSION Ctx);
VOID     MaliDpcHandler(IN PMALI_DEVICE_EXTENSION Ctx);
ULONG32  MaliJobSlotStatus(IN PMALI_DEVICE_EXTENSION Ctx, IN ULONG Slot);
VOID     MaliStopDeviceHw(IN PMALI_DEVICE_EXTENSION Ctx);

/* mali_display.c - chemin OVL0->RDMA0->DVO0->eDP */
NTSTATUS MaliDisplayBringUp(IN PMALI_DEVICE_EXTENSION Ctx);
NTSTATUS MaliDisplaySetScanout(IN PMALI_DEVICE_EXTENSION Ctx,
                               IN UINT64 PhysAddr, IN ULONG Width,
                               IN ULONG Height, IN ULONG Pitch);
NTSTATUS MaliDisplayRoute(IN PMALI_DEVICE_EXTENSION Ctx);
NTSTATUS MaliDisplayEnable(IN PMALI_DEVICE_EXTENSION Ctx, IN BOOLEAN Enable);
VOID     MaliDisplayClearFifo(IN PMALI_DEVICE_EXTENSION Ctx);

#endif /* _MALI_DD_H_ */
