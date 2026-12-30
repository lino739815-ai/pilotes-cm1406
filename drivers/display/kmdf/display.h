// SPDX-License-Identifier: MIT
/* display.h - interface utilisateur du pilote diagnostique display CM1406 */

#ifndef _DISPLAY_H_
#define _DISPLAY_H_

#define DISPLAY_HW_INFO_MAGIC 0x434D3134 /* "CM14" */

#define IOCTL_CM1406_DISPLAY_QUERY \
    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x810, METHOD_BUFFERED, FILE_ANY_ACCESS)

typedef struct _DISPLAY_HW_INFO {
    UINT32 Magic;
    UINT32 Ovl0En;
    UINT32 Rdma0En;
    UINT32 MutexSof;
    UINT32 MutexMod0;
    UINT32 Ovl0Out0Mout;
    UINT32 CompCb4Mout;
    UINT32 Dvo0En;
} DISPLAY_HW_INFO, *PDISPLAY_HW_INFO;

DEFINE_GUID(GUID_DEVINTERFACE_CM1406_DISPLAY,
    0x3948a1b2, 0x7c2d, 0x4e5f, 0xa0, 0xb1, 0x3c, 0x9d, 0x11, 0x22, 0x33, 0x44);

#endif /* _DISPLAY_H_ */
