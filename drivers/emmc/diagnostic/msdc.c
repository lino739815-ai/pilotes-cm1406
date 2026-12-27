/* MT8189 MSDC (eMMC, controller instance 0) - stage 1.
 *
 * What this driver does: it takes the resources that the bootloader's ACPI
 * namespace declares for the controller, maps the register window and prints
 * what it reads. It is READ ONLY: no register is ever written and no command is
 * ever sent to the card.
 *
 * Every offset used below is taken from drivers/mmc/host/mtk-sd.c of the Linux
 * kernel, which is a reference for how the hardware behaves (GPL-2.0). No code
 * is copied from it; the sources of every value are listed in drivers/emmc/hardware.md.
 *
 * Nothing here has been run on a CM1406 yet. See drivers/emmc/roadmap.md.
 */

#include <ntddk.h>
#include <wdf.h>

/* Register offsets: "Register Offset" block of drivers/mmc/host/mtk-sd.c. */
#define MSDC_CFG        0x00
#define MSDC_IOCON      0x04
#define MSDC_PS         0x08
#define MSDC_INT        0x0c
#define MSDC_INTEN      0x10
#define MSDC_FIFOCS     0x14
#define SDC_CFG         0x30
#define SDC_STS         0x3c

/* Smallest window we are willing to map: up to and including SDC_STS. */
#define MSDC_REGS_MIN_LEN (SDC_STS + sizeof(ULONG))

/*
 * Size of the controller window on MT8189 (U1: reg = <0 0x11230000 0 0x10000>).
 * Only used to sanity check what ACPI hands us; nothing is mapped because of it.
 */
#define MSDC_MAIN_WINDOW_EXPECTED 0x10000u

/* MSDC_CFG: bit 7 is MSDC_CFG_CKSTB ("card clock stable"), from mtk-sd.c. */
#define MSDC_CFG_CKSTB  (1u << 7)

/*
 * ERROR level on purpose: a diagnostic that nobody can see is useless, and the
 * default WPP/debugger filters drop everything below. It is a level, not a
 * severity claim about the message.
 */
#define LOG(...) DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "msdc: " __VA_ARGS__)

typedef struct _DEVICE_CONTEXT {
    PUCHAR  Regs;               /* controller register window (memory resource 0) */
    SIZE_T  RegsLength;
    PUCHAR  TopRegs;            /* "top" pad window (memory resource 1), may be NULL */
    SIZE_T  TopLength;
    ULONG   InterruptVector;    /* as declared by ACPI, 0 when absent */
    ULONG   InterruptLevel;
    ULONG   MemoryResourcesSeen;
} DEVICE_CONTEXT, *PDEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DEVICE_CONTEXT, GetContext)

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD MsdcDeviceAdd;
EVT_WDF_DEVICE_PREPARE_HARDWARE MsdcPrepare;
EVT_WDF_DEVICE_RELEASE_HARDWARE MsdcRelease;
EVT_WDF_DEVICE_D0_ENTRY MsdcD0Entry;

static NTSTATUS MsdcMapRegion(
    _In_  PHYSICAL_ADDRESS Physical,
    _In_  ULONGLONG Length,
    _In_  SIZE_T MinimumLength,
    _Out_ PUCHAR *Mapped,
    _Out_ SIZE_T *MappedLength)
{
    *Mapped = NULL;
    *MappedLength = 0;

    if (Length < MinimumLength) {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    *Mapped = (PUCHAR)MmMapIoSpaceEx(Physical, (SIZE_T)Length, PAGE_READWRITE | PAGE_NOCACHE);
    if (*Mapped == NULL) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    *MappedLength = (SIZE_T)Length;
    return STATUS_SUCCESS;
}

static ULONG MsdcRead32(_In_ PDEVICE_CONTEXT Context, _In_ ULONG Offset)
{
    return READ_REGISTER_ULONG((PULONG)(Context->Regs + Offset));
}

/*
 * Called from D0Entry: by then the device is powered, which is the first moment
 * where touching the registers is not obviously wrong. It is still not proof
 * that the functional clock runs: if ACPI/clock management left MSDC0 gated,
 * these reads may return garbage or hang the access. That is exactly what this
 * stage is meant to find out, on a machine we can recover.
 */
static VOID MsdcDumpRegisters(_In_ PDEVICE_CONTEXT Context)
{
    ULONG cfg = MsdcRead32(Context, MSDC_CFG);

    LOG("CFG=%08lx (CKSTB=%lu) PS=%08lx\n",
        cfg, (cfg & MSDC_CFG_CKSTB) ? 1ul : 0ul, MsdcRead32(Context, MSDC_PS));
    LOG("INT=%08lx INTEN=%08lx FIFOCS=%08lx\n",
        MsdcRead32(Context, MSDC_INT), MsdcRead32(Context, MSDC_INTEN),
        MsdcRead32(Context, MSDC_FIFOCS));
    LOG("IOCON=%08lx SDC_CFG=%08lx SDC_STS=%08lx\n",
        MsdcRead32(Context, MSDC_IOCON), MsdcRead32(Context, SDC_CFG),
        MsdcRead32(Context, SDC_STS));
    LOG("read only: no register written, no command sent\n");
}

NTSTATUS MsdcPrepare(WDFDEVICE Device, WDFCMRESLIST ResourcesRaw, WDFCMRESLIST ResourcesTranslated)
{
    PDEVICE_CONTEXT context = GetContext(Device);
    ULONG count;
    ULONG index;
    NTSTATUS status;

    UNREFERENCED_PARAMETER(ResourcesRaw);

    /*
     * EvtDevicePrepareHardware can run more than once on the same device
     * object: a resource rebalance, or a restart after a D0 exit, calls
     * ReleaseHardware and then PrepareHardware again. The counts below are what
     * decides which resource is "the controller window" and which is "the top
     * window", so they must start from zero every time. Leaving the old value
     * made the second Prepare see memory[2] and memory[3], choose neither, and
     * fail the start with STATUS_DEVICE_CONFIGURATION_ERROR: the device would
     * have worked once and then refused to come back.
     */
    context->MemoryResourcesSeen = 0;
    context->InterruptVector = 0;
    context->InterruptLevel = 0;

    count = WdfCmResourceListGetCount(ResourcesTranslated);
    LOG("translated resource count = %lu\n", count);

    for (index = 0; index < count; index++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR descriptor =
            WdfCmResourceListGetDescriptor(ResourcesTranslated, index);

        if (descriptor == NULL) {
            continue;
        }

        if (descriptor->Type == CmResourceTypeMemory) {
            ULONG memoryIndex = context->MemoryResourcesSeen++;

            LOG("memory[%lu]: physical=%I64x length=%I64x\n",
                memoryIndex,
                (ULONGLONG)descriptor->u.Memory.Start.QuadPart,
                (ULONGLONG)descriptor->u.Memory.Length);

            if (memoryIndex == 0) {
                /*
                 * The controller's own register window. Without it there is
                 * nothing to talk to, so a failure here fails the start.
                 */
                status = MsdcMapRegion(descriptor->u.Memory.Start,
                                       descriptor->u.Memory.Length,
                                       MSDC_REGS_MIN_LEN,
                                       &context->Regs,
                                       &context->RegsLength);
                if (!NT_SUCCESS(status)) {
                    LOG("mapping the register window failed: %08lx\n", status);
                    return status;
                }

                /*
                 * The controller window is 0x10000 bytes and the "top" window
                 * 0x1000 (drivers/emmc/hardware.md 2.1). Which one is memory resource 0
                 * depends on the order ACPI lists them, and nothing in this
                 * driver can check that. So it says what it sees: a main window
                 * far below 0x10000 is a hint that the order is reversed.
                 */
                if (descriptor->u.Memory.Length < MSDC_MAIN_WINDOW_EXPECTED) {
                    LOG("warning: memory[0] is 0x%I64x bytes; the controller window is 0x%lx, so ACPI may list the top window first\n",
                        (ULONGLONG)descriptor->u.Memory.Length,
                        (ULONG)MSDC_MAIN_WINDOW_EXPECTED);
                }
            } else if (memoryIndex == 1) {
                /*
                 * On MT8189 the node carries a second, small window: the "top"
                 * pad/tuning registers. Not needed by stage 1, so a failure is
                 * only reported, never fatal.
                 */
                status = MsdcMapRegion(descriptor->u.Memory.Start,
                                       descriptor->u.Memory.Length,
                                       sizeof(ULONG),
                                       &context->TopRegs,
                                       &context->TopLength);
                if (!NT_SUCCESS(status)) {
                    LOG("top window not mapped: %08lx\n", status);
                }
            }
        } else if (descriptor->Type == CmResourceTypeInterrupt) {
            context->InterruptVector = descriptor->u.Interrupt.Vector;
            context->InterruptLevel = descriptor->u.Interrupt.Level;

            LOG("interrupt: vector=%lu level=%lu affinity=%I64x flags=0x%lx\n",
                context->InterruptVector,
                context->InterruptLevel,
                (ULONGLONG)(ULONG_PTR)descriptor->u.Interrupt.Affinity,
                (ULONG)descriptor->Flags);
        }
    }

    if (context->Regs == NULL) {
        LOG("no usable memory resource: is the ACPI node really this controller?\n");
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    return STATUS_SUCCESS;
}

NTSTATUS MsdcD0Entry(WDFDEVICE Device, WDF_POWER_DEVICE_STATE PreviousState)
{
    PDEVICE_CONTEXT context = GetContext(Device);

    UNREFERENCED_PARAMETER(PreviousState);

    if (context->Regs != NULL) {
        MsdcDumpRegisters(context);
    }

    return STATUS_SUCCESS;
}

NTSTATUS MsdcRelease(WDFDEVICE Device, WDFCMRESLIST ResourcesTranslated)
{
    PDEVICE_CONTEXT context = GetContext(Device);

    UNREFERENCED_PARAMETER(ResourcesTranslated);

    if (context->TopRegs != NULL) {
        MmUnmapIoSpace(context->TopRegs, context->TopLength);
        context->TopRegs = NULL;
        context->TopLength = 0;
    }

    if (context->Regs != NULL) {
        MmUnmapIoSpace(context->Regs, context->RegsLength);
        context->Regs = NULL;
        context->RegsLength = 0;
    }

    context->MemoryResourcesSeen = 0;
    context->InterruptVector = 0;
    context->InterruptLevel = 0;

    return STATUS_SUCCESS;
}

NTSTATUS MsdcDeviceAdd(WDFDRIVER Driver, PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS pnpCallbacks;
    WDF_OBJECT_ATTRIBUTES attributes;
    WDFDEVICE device;
    NTSTATUS status;

    UNREFERENCED_PARAMETER(Driver);

    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnpCallbacks);
    pnpCallbacks.EvtDevicePrepareHardware = MsdcPrepare;
    pnpCallbacks.EvtDeviceReleaseHardware = MsdcRelease;
    pnpCallbacks.EvtDeviceD0Entry = MsdcD0Entry;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnpCallbacks);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attributes, DEVICE_CONTEXT);

    status = WdfDeviceCreate(&DeviceInit, &attributes, &device);
    if (!NT_SUCCESS(status)) {
        LOG("WdfDeviceCreate failed: %08lx\n", status);
        return status;
    }

    return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;
    NTSTATUS status;

    WDF_DRIVER_CONFIG_INIT(&config, MsdcDeviceAdd);

    status = WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES,
                             &config, WDF_NO_HANDLE);
    if (!NT_SUCCESS(status)) {
        LOG("WdfDriverCreate failed: %08lx\n", status);
    }

    return status;
}
