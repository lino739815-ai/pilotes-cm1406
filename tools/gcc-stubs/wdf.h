/* stub wdf.h - surface KMDF utilisee (syntaxe gcc) */
#ifndef STUB_WDF_H
#define STUB_WDF_H
#include "ntddk.h"

typedef PVOID WDFDRIVER, WDFDEVICE, WDFOBJECT, WDFQUEUE, WDFREQUEST, WDFFILEOBJECT, WDFKMUTEX;
typedef PVOID WDFDEVICE_INIT, *PWDFDEVICE_INIT;
typedef PVOID WDFOBJECT_DUMMY;
#define WDF_NO_OBJECT_ATTRIBUTES ((PVOID)-1)
#define WDF_NO_HANDLE ((PVOID)-2)
#define WDF_NO_EVENT_CALLBACK ((PVOID)-3)

typedef struct _WDF_OBJECT_ATTRIBUTES { ULONG Size; PVOID EvtCleanupCallback; PVOID EvtDestructionCallback; PVOID ContextTypeInfo; } WDF_OBJECT_ATTRIBUTES, *PWDF_OBJECT_ATTRIBUTES;
#define WDF_OBJECT_ATTRIBUTES_INIT(a) do { RtlZeroMemory((a), sizeof(WDF_OBJECT_ATTRIBUTES)); (a)->Size = sizeof(WDF_OBJECT_ATTRIBUTES); } while (0)
#define WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(a, T) WDF_OBJECT_ATTRIBUTES_INIT(a)

typedef NTSTATUS (*PFN_WDF_DEVICE_ADD)(WDFDRIVER, PWDFDEVICE_INIT);
typedef struct _WDF_DRIVER_CONFIG { ULONG Size; PFN_WDF_DEVICE_ADD EvtDeviceAdd; } WDF_DRIVER_CONFIG, *PWDF_DRIVER_CONFIG;
#define WDF_DRIVER_CONFIG_INIT(c, f) do { RtlZeroMemory((c), sizeof(WDF_DRIVER_CONFIG)); (c)->Size = sizeof(WDF_DRIVER_CONFIG); (c)->EvtDeviceAdd = (f); } while (0)
NTSTATUS WdfDriverCreate(PDRIVER_OBJECT, PUNICODE_STRING, PWDF_OBJECT_ATTRIBUTES, PWDF_DRIVER_CONFIG, PVOID*);

#define DECLARE_CONST_UNICODE_STRING(var, str) static UNICODE_STRING var = RTL_CONSTANT_STRING(str)

typedef struct _WDF_FILEOBJECT_CONFIG { ULONG Size; PVOID EvtDeviceFileCreate; PVOID EvtFileCleanup; PVOID EvtFileClose; } WDF_FILEOBJECT_CONFIG, *PWDF_FILEOBJECT_CONFIG;
#define WDF_FILEOBJECT_CONFIG_INIT(c, fc, cu, cc) do { RtlZeroMemory((c), sizeof(WDF_FILEOBJECT_CONFIG)); (c)->Size = sizeof(WDF_FILEOBJECT_CONFIG); (c)->EvtDeviceFileCreate = (fc); (c)->EvtFileCleanup = (cu); (c)->EvtFileClose = (cc); } while (0)

typedef enum _WDF_IO_QUEUE_DISPATCH_TYPE { WdfIoQueueDispatchInvalid = 0, WdfIoQueueDispatchSequential = 1, WdfIoQueueDispatchParallel = 2 } WDF_IO_QUEUE_DISPATCH_TYPE;
typedef VOID (*PFN_WDF_IO_QUEUE_IO_DEVICE_CONTROL)(WDFQUEUE, WDFREQUEST, size_t, size_t, ULONG);
typedef struct _WDF_IO_QUEUE_CONFIG { ULONG Size; WDF_IO_QUEUE_DISPATCH_TYPE DispatchType; PVOID EvtIoRead; PVOID EvtIoWrite; PVOID EvtIoDeviceControl; PVOID EvtIoInternalDeviceControl; } WDF_IO_QUEUE_CONFIG, *PWDF_IO_QUEUE_CONFIG;
#define WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(c, d) do { RtlZeroMemory((c), sizeof(WDF_IO_QUEUE_CONFIG)); (c)->Size = sizeof(WDF_IO_QUEUE_CONFIG); (c)->DispatchType = (d); } while (0)

#define WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(T, FN) \
    static inline T* FN(WDFOBJECT o) { return (T*)o; }

NTSTATUS WdfDeviceCreate(PWDFDEVICE_INIT*, PWDF_OBJECT_ATTRIBUTES, WDFDEVICE*);
NTSTATUS WdfDeviceInitSetName(PWDFDEVICE_INIT, PUNICODE_STRING);
NTSTATUS WdfDeviceInitAssignSDDLString(PWDFDEVICE_INIT, PUNICODE_STRING, LPCWSTR);
VOID WdfDeviceInitSetDeviceType(PWDFDEVICE_INIT, ULONG);
VOID WdfDeviceInitSetFileObjectConfig(PWDFDEVICE_INIT, PWDF_FILEOBJECT_CONFIG, PWDF_OBJECT_ATTRIBUTES);
NTSTATUS WdfDeviceCreateSymbolicLink(WDFDEVICE, PUNICODE_STRING);
NTSTATUS WdfDeviceCreateDeviceInterface(WDFDEVICE, CONST GUID*, PCWSTR);
NTSTATUS WdfIoQueueCreate(WDFDEVICE, PWDF_IO_QUEUE_CONFIG, PWDF_OBJECT_ATTRIBUTES, WDFQUEUE*);
WDFDEVICE WdfIoQueueGetDevice(WDFQUEUE);
NTSTATUS WdfRequestRetrieveInputBuffer(WDFREQUEST, SIZE_T, PVOID*, size_t*);
NTSTATUS WdfRequestRetrieveOutputBuffer(WDFREQUEST, SIZE_T, PVOID*, size_t*);
VOID WdfRequestCompleteWithInformation(WDFREQUEST, NTSTATUS, ULONG_PTR);
#endif
