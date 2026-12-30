// SPDX-License-Identifier: MIT
/*
 * mali_dd.h - Structures de contexte du miniport WDDM Mali-G57 (MT8189).
 * Le contexte est alloue dans DxgkDdiAddDevice (pas de FDO : dxgkrnl le gere).
 */

#ifndef _MALI_DD_H_
#define _MALI_DD_H_

/* Chaine d'inclusion officielle d'un miniport WDDM (cf. video/KMDOD bdd.hxx
 * de microsoft/Windows-driver-samples) : ntddk -> windef (UINT, FAR) ->
 * d3dkmddi -> dispmprt (DRIVER_INITIALIZATION_DATA, DXGK_DDI_TABLE_VERSION).
 * Sous gcc (tools/gcc-stubs), windef/winerror/dispmprt sont des stubs vides :
 * ntddk.h et d3dkmddi.h stubs portent les declarations. */
#include <ntddk.h>

#ifndef FAR
#define FAR
#endif

#include <windef.h>
#include <winerror.h>
#include <d3dkmddi.h>
#include <dispmprt.h>

#include "mali_hw.h"

/* Le d3dkmddi.h du WDK declare les structs DXGKARG_* sans les typedefs P* :
 * redeclaration du meme type de pointeur (legale en C) pour nos prototypes. */
typedef struct _DXGKARG_BUILDPAGINGBUFFER *PDXGKARG_BUILDPAGINGBUFFER;
typedef struct _DXGKARG_CLOSEALLOCATION *PDXGKARG_CLOSEALLOCATION;
typedef struct _DXGKARG_COLLECTDBGINFO *PDXGKARG_COLLECTDBGINFO;
typedef struct _DXGKARG_COMMITVIDPN *PDXGKARG_COMMITVIDPN;
typedef struct _DXGKARG_CREATEALLOCATION *PDXGKARG_CREATEALLOCATION;
typedef struct _DXGKARG_CREATECONTEXT *PDXGKARG_CREATECONTEXT;
typedef struct _DXGKARG_CREATEDEVICE *PDXGKARG_CREATEDEVICE;
typedef struct _DXGKARG_DESCRIBEALLOCATION *PDXGKARG_DESCRIBEALLOCATION;
typedef struct _DXGKARG_DESTROYALLOCATION *PDXGKARG_DESTROYALLOCATION;
typedef struct _DXGKARG_ENUMVIDPNCOFUNCMODALITY *PDXGKARG_ENUMVIDPNCOFUNCMODALITY;
typedef struct _DXGKARG_ESCAPE *PDXGKARG_ESCAPE;
typedef struct _DXGKARG_GETSCANLINE *PDXGKARG_GETSCANLINE;
typedef struct _DXGKARG_GETSTANDARDALLOCATIONDRIVERDATA *PDXGKARG_GETSTANDARDALLOCATIONDRIVERDATA;
typedef struct _DXGKARG_ISSUPPORTEDVIDPN *PDXGKARG_ISSUPPORTEDVIDPN;
typedef struct _DXGKARG_OPENALLOCATION *PDXGKARG_OPENALLOCATION;
typedef struct _DXGKARG_PATCH *PDXGKARG_PATCH;
typedef struct _DXGKARG_PREEMPTCOMMAND *PDXGKARG_PREEMPTCOMMAND;
typedef struct _DXGKARG_QUERYADAPTERINFO *PDXGKARG_QUERYADAPTERINFO;
typedef struct _DXGKARG_QUERYCURRENTFENCE *PDXGKARG_QUERYCURRENTFENCE;
typedef struct _DXGKARG_QUERYVIDPNHWCAPABILITY *PDXGKARG_QUERYVIDPNHWCAPABILITY;
typedef struct _DXGKARG_RECOMMENDFUNCTIONALVIDPN *PDXGKARG_RECOMMENDFUNCTIONALVIDPN;
typedef struct _DXGKARG_RECOMMENDMONITORMODES *PDXGKARG_RECOMMENDMONITORMODES;
typedef struct _DXGKARG_RECOMMENDVIDPNTOPOLOGY *PDXGKARG_RECOMMENDVIDPNTOPOLOGY;
typedef struct _DXGKARG_RENDER *PDXGKARG_RENDER;
typedef struct _DXGKARG_SETPOINTERPOSITION *PDXGKARG_SETPOINTERPOSITION;
typedef struct _DXGKARG_SETPOINTERSHAPE *PDXGKARG_SETPOINTERSHAPE;
typedef struct _DXGKARG_SETVIDPNSOURCEADDRESS *PDXGKARG_SETVIDPNSOURCEADDRESS;
typedef struct _DXGKARG_SETVIDPNSOURCEVISIBILITY *PDXGKARG_SETVIDPNSOURCEVISIBILITY;
typedef struct _DXGKARG_SUBMITCOMMAND *PDXGKARG_SUBMITCOMMAND;
typedef struct _DXGKARG_UPDATEACTIVEVIDPNPRESENTPATH *PDXGKARG_UPDATEACTIVEVIDPNPRESENTPATH;

/* Idem pour les structs non-ARG : PDXGK_DRIVERCAPS et voisins manquent
 * aussi dans le d3dkmddi.h du WDK. */
typedef struct _DXGK_DRIVERCAPS *PDXGK_DRIVERCAPS;
typedef struct _DXGK_ALLOCATIONINFO *PDXGK_ALLOCATIONINFO;
typedef struct _DXGK_START_INFO *PDXGK_START_INFO;
typedef struct _DXGK_QUERYSEGMENTOUT *PDXGK_QUERYSEGMENTOUT;
typedef struct _DXGK_QUERYSEGMENTOUT4 *PDXGK_QUERYSEGMENTOUT4;
typedef struct _DXGK_SEGMENTDESCRIPTOR *PDXGK_SEGMENTDESCRIPTOR;
typedef struct _DXGK_SEGMENTDESCRIPTOR4 *PDXGK_SEGMENTDESCRIPTOR4;
typedef struct _DXGK_VIDPN_INTERFACE *PDXGK_VIDPN_INTERFACE;
typedef struct _DXGK_VIDPNTOPOLOGY_INTERFACE *PDXGK_VIDPNTOPOLOGY_INTERFACE;
typedef struct _DXGK_VIDPNSOURCEMODESET_INTERFACE *PDXGK_VIDPNSOURCEMODESET_INTERFACE;
typedef struct _DXGK_VIDPNTARGETMODESET_INTERFACE *PDXGK_VIDPNTARGETMODESET_INTERFACE;
typedef struct _DXGK_MONITORSOURCEMODESET_INTERFACE *PDXGK_MONITORSOURCEMODESET_INTERFACE;

#include "mali_pt.h"

#define MALI_POOL_TAG 'MGLK'

#define MALI_FEATURE_RENDER         0x0001  /* job manager operationnel */
#define MALI_FEATURE_PRESENT        0x0002  /* scanout OVL0 operationnel */
#define MALI_FEATURE_VSYNC          0x0004  /* interruption RDMA/DVO */

typedef struct _MALI_DEVICE_EXTENSION {
    /* PnP */
    PDEVICE_OBJECT              PhysicalDeviceObject;
    DEVICE_POWER_STATE          DevicePowerState;
    DXGKRNL_INTERFACE           DxgkInterface;

    /* registres */
    PUCHAR                      GpuMmio;            /* 0x13000000 */
    PUCHAR                      MfgCfg;             /* 0x13fbf000 */
    PHYSICAL_ADDRESS            GpuMmioPhys;
    ULONG                       GpuMmioSize;

    /* identite materielle */
    UINT32                      GpuId;              /* 0x9093 attendu */
    NTSTATUS                    LastResetStatus;    /* statut dernier reset (DxgkDdiResetDevice est VOID) */
    UINT32                      Revision;
    UINT32                      ShaderCores;
    UINT32                      JobSlots;
    UINT32                      Features;

    /* memoire locale (segment 1) : bloc contigue reserve au StartDevice */
    PVOID                       VramVa;
    PHYSICAL_ADDRESS            VramPhys;
    SIZE_T                      VramSize;

    /* MMU GPU : AS0 pour le rendu ; NextGpuVa = allocateur VA GPU */
    PMALI_AS                    As0;
    UINT64                      NextGpuVa;

    /* display */
    PUCHAR                      Mmsys;              /* 0x14000000 */
    PUCHAR                      Mutex;              /* 0x14001000 */
    PUCHAR                      Ovl0;               /* 0x14002000 */
    PUCHAR                      Rdma0;              /* 0x14006000 */
    PUCHAR                      Dvo0;               /* 0x14017000 */
    BOOLEAN                     DisplayPathReady;

    /* etat scanout */
    UINT64                      PrimaryPhys;
    ULONG                       PrimaryWidth;
    ULONG                       PrimaryHeight;
    ULONG                       PrimaryPitch;
    BOOLEAN                     SourceVisible;

    /* fences rendu */
    volatile LONG64             LastSubmittedFence;
    volatile LONG64             LastCompletedFence;

    /* sync */
    KSPIN_LOCK                  HwLock;
    KGUARDED_MUTEX              SubmitLock;
} MALI_DEVICE_EXTENSION, *PMALI_DEVICE_EXTENSION;

/* gpu_mali.c : les DDIs sont definies avec leurs signatures WDDM dans gpu_mali.c */

/* mali_hw.c */
NTSTATUS MaliPowerOn(IN PMALI_DEVICE_EXTENSION Ctx);
NTSTATUS MaliSoftReset(IN PMALI_DEVICE_EXTENSION Ctx);
NTSTATUS MaliEnableIrq(IN PMALI_DEVICE_EXTENSION Ctx);
VOID     MaliSubmitJob(IN PMALI_DEVICE_EXTENSION Ctx,
                       IN PHYSICAL_ADDRESS JobDescPhys,
                       IN ULONG Config);
VOID     MaliCacheFlush(IN PMALI_DEVICE_EXTENSION Ctx, IN ULONG FlushId);
BOOLEAN  MaliIrqHandler(IN PMALI_DEVICE_EXTENSION Ctx);
VOID     MaliDpcHandler(IN PMALI_DEVICE_EXTENSION Ctx);
UINT32   MaliJobSlotStatus(IN PMALI_DEVICE_EXTENSION Ctx, IN ULONG Slot);
VOID     MaliStopDeviceHw(IN PMALI_DEVICE_EXTENSION Ctx);

/* mali_display.c */
NTSTATUS MaliDisplayBringUp(IN PMALI_DEVICE_EXTENSION Ctx);
NTSTATUS MaliDisplaySetScanout(IN PMALI_DEVICE_EXTENSION Ctx,
                               IN UINT64 PhysAddr, IN ULONG Width,
                               IN ULONG Height, IN ULONG Pitch);
NTSTATUS MaliDisplayRoute(IN PMALI_DEVICE_EXTENSION Ctx);
NTSTATUS MaliDisplayEnable(IN PMALI_DEVICE_EXTENSION Ctx, IN BOOLEAN Enable);
VOID     MaliDisplayClearFifo(IN PMALI_DEVICE_EXTENSION Ctx);

#endif /* _MALI_DD_H_ */
