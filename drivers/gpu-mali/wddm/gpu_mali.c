/*
 * gpu_mali.c — Miniport WDDM 3.0 pour ARM Mali-G57 MC2 (MediaTek MT8189)
 * ASUS Chromebook CM1406 / Google tarkin.
 *
 * Étape actuelle : énumération de l'adaptateur + identification du GPU.
 * L'accélération (Job Manager Bifrost, allocations GPU) et le chemin
 * display-only sont à compléter — voir docs/roadmap.md.
 */

#include <ntddk.h>
#include <dispmprt.h>
#include <dxgk.h>
#include <dxgkddi.h>

#define MALI_G57_PROD_ID        0x9093

/* Offsets de registres Bifrost (à confirmer avec le DSDT / Panfrost). */
#define MALI_REG_COMMAND        0x0000
#define MALI_REG_STATUS         0x0004
#define MALI_REG_PROD_ID        0x0010
#define MALI_REG_IRQ_MASK       0x0060
#define MALI_REG_IRQ_STATUS     0x0064
#define MALI_REG_JOB_IRQ_MASK   0x0080
#define MALI_REG_JOB_SLOT0      0x0100

typedef struct _MALI_DEVICE {
    PVOID       RegBase;
    SIZE_T      RegLength;
    ULONG       ProductId;
    ULONG       InterruptVector;
    BOOLEAN     Started;
    HANDLE      AdapterHandle;
} MALI_DEVICE, *PMALI_DEVICE;

static ULONG MaliReadReg(PMALI_DEVICE Dev, ULONG Offset)
{
    return READ_REGISTER_ULONG((PULONG)((PUCHAR)Dev->RegBase + Offset));
}

static VOID MaliWriteReg(PMALI_DEVICE Dev, ULONG Offset, ULONG Value)
{
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)Dev->RegBase + Offset), Value);
}

/* -------------------------------------------------------------------------
 * DDI : énumération et cycle de vie
 * ------------------------------------------------------------------------- */

NTSTATUS DxgkDdiAddDevice(PDEVICE_OBJECT PhysicalDeviceObject, PVOID *MiniportDeviceContext)
{
    PMALI_DEVICE Dev;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(PhysicalDeviceObject);

    Dev = ExAllocatePoolZero(NonPagedPoolNx, sizeof(MALI_DEVICE), 'LMGA');
    if (!Dev) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    *MiniportDeviceContext = Dev;
    return STATUS_SUCCESS;
}

NTSTATUS DxgkDdiRemoveDevice(PVOID MiniportDeviceContext)
{
    PMALI_DEVICE Dev = (PMALI_DEVICE)MiniportDeviceContext;

    PAGED_CODE();

    if (Dev->RegBase) {
        MmUnmapIoSpace(Dev->RegBase, Dev->RegLength);
    }
    ExFreePoolWithTag(Dev, 'LMGA');
    return STATUS_SUCCESS;
}

NTSTATUS DxgkDdiStartDevice(PVOID MiniportDeviceContext,
                            DXGK_START_INFO *DxgkStartInfo,
                            DXGKRNL_INTERFACE *DxgkInterface,
                            ULONG *NumberOfVideoPresentSources,
                            ULONG *NumberOfChildren)
{
    PMALI_DEVICE Dev = (PMALI_DEVICE)MiniportDeviceContext;
    DXGK_DEVICE_INFO DeviceInfo;
    CM_RESOURCE_LIST *Resources;
    NTSTATUS Status;
    ULONG i, j;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(DxgkStartInfo);

    Dev->AdapterHandle = DxgkInterface->DeviceHandle;

    Status = DxgkInterface->DxgkCbGetDeviceInformation(
        DxgkInterface->DeviceHandle, &DeviceInfo);
    if (!NT_SUCCESS(Status)) {
        return Status;
    }

    Resources = (CM_RESOURCE_LIST *)DeviceInfo.MiniportDeviceDescriptor;
    if (!Resources) {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    /* Une seule fenêtre de registres mappée pour le Mali. */
    for (i = 0; i < Resources->Count; i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Desc =
            Resources->List[i].PartialResourceList.PartialDescriptors;

        for (j = 0; j < Resources->List[i].PartialResourceList.Count; j++, Desc++) {
            if (Desc->Type == CmResourceTypeMemory && !Dev->RegBase) {
                Dev->RegLength = Desc->u.Memory.Length;
                Dev->RegBase = MmMapIoSpace(Desc->u.Memory.Start,
                                            Dev->RegLength, MmNonCached);
                if (!Dev->RegBase) {
                    return STATUS_INSUFFICIENT_RESOURCES;
                }
            } else if (Desc->Type == CmResourceTypeInterrupt) {
                Dev->InterruptVector = Desc->u.Interrupt.Vector;
            }
        }
    }

    if (!Dev->RegBase) {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    Dev->ProductId = MaliReadReg(Dev, MALI_REG_PROD_ID) & 0xFFFF;
    if (Dev->ProductId != MALI_G57_PROD_ID) {
        /* Refuser de faire tourner un pilote Mali-G57 sur un autre GPU. */
        MmUnmapIoSpace(Dev->RegBase, Dev->RegLength);
        Dev->RegBase = NULL;
        return STATUS_NOT_SUPPORTED;
    }

    /* Masquer les interruptions jusqu'à l'initialisation du Job Manager. */
    MaliWriteReg(Dev, MALI_REG_IRQ_MASK, 0);
    MaliWriteReg(Dev, MALI_REG_JOB_IRQ_MASK, 0);

    Dev->Started = TRUE;
    *NumberOfVideoPresentSources = 1;
    *NumberOfChildren = 0;      /* eDP interne : pas d'enfant PnP */
    return STATUS_SUCCESS;
}

NTSTATUS DxgkDdiStopDevice(PVOID MiniportDeviceContext)
{
    PMALI_DEVICE Dev = (PMALI_DEVICE)MiniportDeviceContext;

    PAGED_CODE();

    if (Dev->RegBase) {
        MaliWriteReg(Dev, MALI_REG_IRQ_MASK, 0);
        MaliWriteReg(Dev, MALI_REG_JOB_IRQ_MASK, 0);
        MmUnmapIoSpace(Dev->RegBase, Dev->RegLength);
        Dev->RegBase = NULL;
    }
    Dev->Started = FALSE;
    return STATUS_SUCCESS;
}

/* -------------------------------------------------------------------------
 * DDI : capacités de l'adaptateur
 * ------------------------------------------------------------------------- */

NTSTATUS DxgkDdiQueryAdapterInfo(PVOID MiniportDeviceContext,
                                 DXGK_QUERYADAPTERINFO *QueryAdapterInfo)
{
    PMALI_DEVICE Dev = (PMALI_DEVICE)MiniportDeviceContext;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    switch (QueryAdapterInfo->Type) {
    case DXGKQAITYPE_DRIVERCAPS:
    {
        DXGK_DRIVERCAPS *Caps = (DXGK_DRIVERCAPS *)QueryAdapterInfo->pvData;
        RtlZeroMemory(Caps, sizeof(*Caps));
        /* Tant que le Job Manager n'est pas implémenté, seul le chemin
         * display-only est annoncé. */
        Caps->WDDMVersion = DXGKDDI_WDDMv3_0;
        break;
    }
    default:
        Status = STATUS_NOT_IMPLEMENTED;
        break;
    }

    UNREFERENCED_PARAMETER(Dev);
    return Status;
}

/* -------------------------------------------------------------------------
 * DDI : présentation display-only (framebuffer sans accélération)
 * ------------------------------------------------------------------------- */

NTSTATUS DxgkDdiPresentDisplayOnly(PVOID MiniportDeviceContext,
                                   DXGK_PRESENTDISPLAYONLY *PresentDisplayOnly)
{
    PMALI_DEVICE Dev = (PMALI_DEVICE)MiniportDeviceContext;

    if (!Dev->Started || !PresentDisplayOnly->MappedFrameBuffer) {
        return STATUS_DEVICE_NOT_READY;
    }

    /*
     * Étape 2 : copier le framebuffer source dans le tampon de balayage
     * une fois le contrôleur d'affichage MT8189 programmé (drivers/display).
     */
    return STATUS_NOT_IMPLEMENTED;
}

/* -------------------------------------------------------------------------
 * DDI : gestion de l'énergie
 * ------------------------------------------------------------------------- */

NTSTATUS DxgkDdiSetPowerState(PVOID MiniportDeviceContext,
                              ULONG DeviceUid,
                              DEVICE_POWER_STATE DevicePowerState,
                              POWER_ACTION Action)
{
    PMALI_DEVICE Dev = (PMALI_DEVICE)MiniportDeviceContext;

    PAGED_CODE();

    /* D0 : activer clk-mt8189-mfg (gate CLK_MFG_BG3D) et le domaine
     * mt8189-mfgcfg ; D3 : les désactiver. Registres à confirmer dans
     * le DSDT. */
    UNREFERENCED_PARAMETER(Dev);
    UNREFERENCED_PARAMETER(DeviceUid);
    UNREFERENCED_PARAMETER(DevicePowerState);
    UNREFERENCED_PARAMETER(Action);
    return STATUS_SUCCESS;
}

/* -------------------------------------------------------------------------
 * Point d'entrée
 * ------------------------------------------------------------------------- */

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    DRIVER_INITIALIZATION_DATA Ddi = { 0 };

    PAGED_CODE();

    Ddi.Version = DXGKDDI_INTERFACE_VERSION_WDDM3_0;

    Ddi.DxgkDdiAddDevice            = DxgkDdiAddDevice;
    Ddi.DxgkDdiRemoveDevice         = DxgkDdiRemoveDevice;
    Ddi.DxgkDdiStartDevice          = DxgkDdiStartDevice;
    Ddi.DxgkDdiStopDevice           = DxgkDdiStopDevice;
    Ddi.DxgkDdiQueryAdapterInfo     = DxgkDdiQueryAdapterInfo;
    Ddi.DxgkDdiPresentDisplayOnly   = DxgkDdiPresentDisplayOnly;
    Ddi.DxgkDdiSetPowerState        = DxgkDdiSetPowerState;

    /*
     * TODO (étapes 1 à 4) : renseigner les autres DDIs obligatoires de
     * DRIVER_INITIALIZATION_DATA (QueryDeviceName, GetChildDescriptor,
     * CreateDevice/DestroyDevice, CreateAllocation/DestroyAllocation,
     * CreateContext/DestroyContext, Present, SubmitCommandBuffer,
     * InterruptDpc, etc.) avant l'appel à DxgkInitialize, qui vérifie
     * que tous les DDIs requis sont non-NULL.
     */

    return DxgkInitialize(DriverObject, RegistryPath, &Ddi);
}
