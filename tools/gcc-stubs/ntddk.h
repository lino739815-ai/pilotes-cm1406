/* stub ntddk.h - surface utilisee par les drivers de ce depot (syntaxe gcc) */
#ifndef STUB_NTDDK_H
#define STUB_NTDDK_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>

typedef int32_t NTSTATUS; typedef unsigned char BOOLEAN; typedef unsigned char UCHAR;
typedef unsigned short USHORT; typedef unsigned long ULONG; typedef unsigned int UINT, UINT32;
typedef unsigned long long UINT64, ULONG64; typedef unsigned int ULONG32; typedef long LONG; typedef long long LONG64, LONGLONG;
typedef unsigned long long SIZE_T; typedef unsigned long long ULONG_PTR, UINT_PTR;
typedef long long LONG_PTR; typedef signed char CHAR; typedef unsigned short WCHAR;
typedef void VOID, *PVOID; typedef void* HANDLE; typedef unsigned char* PUCHAR;
typedef char* PCHAR; typedef ULONG* PULONG; typedef uint32_t* PUINT32; typedef PVOID* PPVOID;
typedef BOOLEAN* PBOOLEAN; typedef VOID* LPVOID;
#define NTAPI __attribute__((ms_abi))
#define APIENTRY
#define CONST const
#define IN
#define OUT
#define OPTIONAL
#define TRUE 1
#define FALSE 0
#define MAXSIZE_T ((SIZE_T)~((SIZE_T)0))
#define UNREFERENCED_PARAMETER(x) (void)(x)
#define NT_ASSERT(x) (void)(x)
#define NT_SUCCESS(s) ((s) >= 0)
#define NTAPI_ NTAPI
#define _In_ 
#define _Out_ 
#define _Inout_ 
#define _Inout_updates_bytes_(x) 
#define _Field_size_bytes_(x) 
#define _Field_size_(x) 
#define _Deref_out_ 
#define _IRQL_requires_(x)
#define _IRQL_requires_max_(x)
#define _Check_return_ 
#define DEREF_OUT_ 
#define _Function_class_(x)
#define KdPrintEx(x) do { } while (0)
#define DPFLTR_IHVDRIVER_ID 0x77
#define DPFLTR_ERROR_LEVEL 3
#define DPFLTR_INFO_LEVEL 1
#define PAGE_SHIFT 12
#define PAGE_SIZE 4096
#define MAXULONG32 0xffffffffUL
#define MAKELONG(a,b) ((ULONG)(((unsigned short)(a)) | ((unsigned int)((unsigned short)(b)))<<16))
#define SHORT_TO_LONG(x) ((ULONG)(x))
#define POOL_FLAG_NON_PAGED 0x100
#define MmCached 0
#define MmNonCached 1
#define PAGE_READWRITE 0x04
#define PAGE_NOCACHE 0x200

typedef union _LARGE_INTEGER { struct { ULONG LowPart; LONG HighPart; } u; LONGLONG QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
typedef union _PHYSICAL_ADDRESS { struct { ULONG LowPart; LONG HighPart; } u; LONGLONG QuadPart; } PHYSICAL_ADDRESS, *PPHYSICAL_ADDRESS;
typedef WCHAR *PWSTR;
typedef struct _UNICODE_STRING { USHORT Length; USHORT MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef const WCHAR* LPCWSTR;
#define RTL_CONSTANT_STRING(s) { (USHORT)(sizeof(s)-sizeof(WCHAR)), (USHORT)sizeof(s), (PWSTR)(s) }
typedef struct _GUID { unsigned long Data1; unsigned short Data2; unsigned short Data3; unsigned char Data4[8]; } GUID;
typedef GUID *PGUID;
#define DEFINE_GUID(name, a, b, c, d, e, f, g, h, i, j, k) const GUID name = {a, b, c, {d,e,f,g,h,i,j,k}}

typedef struct _DRIVER_OBJECT { PVOID Dummy; } DRIVER_OBJECT, *PDRIVER_OBJECT;
typedef struct _DEVICE_OBJECT { PVOID DeviceExtension; ULONG Flags; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct _MDL { SIZE_T ByteCount; PVOID MappedSystemVa; } MDL, *PMDL;
typedef ULONG *PPFN_NUMBER;
typedef struct _MDL_EXTRA { PPFN_NUMBER Pages; } MDL_EXTRA;

#define DO_DEVICE_INITIALIZING 0x1
#define DO_POWER_PAGABLE 0x2

typedef struct _CM_PARTIAL_RESOURCE_DESCRIPTOR {
    UCHAR Type; UCHAR ShareDisposition; ULONG Flags;
    union { struct { PHYSICAL_ADDRESS Start; ULONG Length; } Memory;
            struct { ULONG Vector; ULONG Level; ULONG Affinity; ULONG Group; } Interrupt;
            struct { ULONG Data[3]; } Generic; } u;
} CM_PARTIAL_RESOURCE_DESCRIPTOR, *PCM_PARTIAL_RESOURCE_DESCRIPTOR;
#define CmResourceTypeMemory 3
#define CmResourceTypeInterrupt 2
#define CM_RESOURCE_INTERRUPT_MESSAGE 0x800
#define CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE 0x4
typedef struct _CM_PARTIAL_RESOURCE_LIST { USHORT Version; USHORT Revision; ULONG Count; CM_PARTIAL_RESOURCE_DESCRIPTOR PartialDescriptors[1]; } CM_PARTIAL_RESOURCE_LIST;
typedef struct _CM_FULL_RESOURCE_LIST { USHORT Version; USHORT Revision; ULONG Count; CM_PARTIAL_RESOURCE_DESCRIPTOR PartialDescriptors[1]; } CM_PARTIAL_RESOURCE_LIST_;
typedef struct _CM_FULL_RESOURCE_DESCRIPTOR { CM_PARTIAL_RESOURCE_LIST_ PartialResourceList; } CM_FULL_RESOURCE_DESCRIPTOR;
typedef struct _CM_RESOURCE_LIST { ULONG Count; CM_FULL_RESOURCE_DESCRIPTOR List[1]; } CM_RESOURCE_LIST, *PCM_RESOURCE_LIST;
typedef CM_FULL_RESOURCE_DESCRIPTOR *PCM_FULL_RESOURCE_DESCRIPTOR;
typedef CM_PARTIAL_RESOURCE_DESCRIPTOR *PCM_PARTIAL_RESOURCE_DESCRIPTOR;
typedef struct _VIDEO_REQUEST_PACKET { ULONG IoControlCode; } VIDEO_REQUEST_PACKET, *PVIDEO_REQUEST_PACKET;

typedef enum _DEVICE_POWER_STATE { PowerDeviceUnspecified, PowerDeviceD0, PowerDeviceD1, PowerDeviceD2, PowerDeviceD3, PowerDeviceMaximum } DEVICE_POWER_STATE;
typedef enum _POWER_ACTION { PowerActionNone, PowerActionReserved, PowerActionSleep, PowerActionHibernate, PowerActionShutdown } POWER_ACTION;

typedef ULONG KSPIN_LOCK, *PKSPIN_LOCK; typedef ULONG KGUARDED_MUTEX, *PKGUARDED_MUTEX;
typedef ULONG KIRQL;
#define PASSIVE_LEVEL 0

#define STATUS_SUCCESS ((NTSTATUS)0x00000000)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_NO_MEMORY ((NTSTATUS)0xC0000017)
#define STATUS_DEVICE_POWER_FAILURE ((NTSTATUS)0xC00000A4)
#define STATUS_DEVICE_HARDWARE_ERROR ((NTSTATUS)0xC0000250)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#define STATUS_REVISION_MISMATCH ((NTSTATUS)0xC0000059)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_NOT_IMPLEMENTED ((NTSTATUS)0xC0000002)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xC0000010)
#define STATUS_GRAPHICS_NO_RECOMMENDED_FUNCTIONAL_VIDPN ((NTSTATUS)0xC01E0562)
#define STATUS_GRAPHICS_VIDPNTOPOLOGY_NOT_SUPPORTED ((NTSTATUS)0xC01E0586)

VOID RtlZeroMemory(PVOID, SIZE_T); VOID RtlCopyMemory(PVOID, const PVOID, SIZE_T);
PVOID ExAllocatePool2(ULONG Flags, SIZE_T Size, ULONG Tag);
VOID ExFreePoolWithTag(PVOID, ULONG);
VOID KeInitializeSpinLock(PKSPIN_LOCK);
VOID KeInitializeGuardedMutex(PKGUARDED_MUTEX);
VOID KeAcquireGuardedMutex(PKGUARDED_MUTEX);
VOID KeReleaseGuardedMutex(PKGUARDED_MUTEX);
LONG64 InterlockedIncrement64(volatile LONG64*);
LONG64 InterlockedExchangeAdd64(volatile LONG64*, LONG64);
LONG64 InterlockedOr64(volatile LONG64*, LONG64);
PVOID MmAllocateContiguousMemorySpecifyCache(SIZE_T, PHYSICAL_ADDRESS, PHYSICAL_ADDRESS, PHYSICAL_ADDRESS, ULONG);
VOID MmFreeContiguousMemory(PVOID);
PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID);
PVOID MmMapIoSpaceEx(PHYSICAL_ADDRESS, SIZE_T, ULONG);
VOID MmUnmapIoSpace(PVOID, SIZE_T);
PMDL IoAllocateMdl(PVOID, ULONG, BOOLEAN, BOOLEAN, PVOID);
VOID IoFreeMdl(PMDL);
ULONG InterlockedExchange(volatile ULONG*, ULONG);

#define CTL_CODE(t, f, m, a) (((t)<<16)|((f)<<2)|(m)|(a))
#define METHOD_BUFFERED 0
#define FILE_ANY_ACCESS 0
#define FILE_DEVICE_UNKNOWN 0x22
#define FILE_DEVICE_VIDEO 0x23
#endif
typedef const WCHAR *PCWSTR;

VOID IoDeleteSymbolicLink(PUNICODE_STRING);

#define STATUS_GRAPHICS_VIDPN_TOPOLOGY_NOT_SUPPORTED ((NTSTATUS)0xC01E0301L)
