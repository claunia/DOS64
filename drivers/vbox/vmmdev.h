// SPDX-License-Identifier: MIT
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Made from VirtualBox's VMMDev.h, VMMDevCoreTypes.h and Linux's vbox_err.h:
 * Copyright (C) 2006-2026 Oracle and/or its affiliates.
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use,
 * copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following
 * conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT.  IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
 * WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */
/**
 * @file vmmdev.h
 * @brief VirtualBox's VMM device: its generic requests and HGCM's, as VirtualBox's MIT-licensed headers give them
 * (D400).
 *
 * The device is PCI 80EE:CAFE. A request is a structure in guest memory below 4 GiB, starting with vmmdev_header,
 * whose physical address the guest writes to the device's first I/O port (BAR 0). HGCM's calls, which a host service
 * such as VBoxSharedFolders answers, may finish later: their header's flags get VMMDEV_HGCM_DONE then. Only what DOS64
 * uses is here.
 */

#ifndef DOS64_VBOX_VMMDEV_H
#define DOS64_VBOX_VMMDEV_H

#include <stdint.h>

#define VMMDEV_VENDOR_ID 0x80EE
#define VMMDEV_DEVICE_ID 0xCAFE

/// The request port's offset in BAR 0, and the interface's version, VMMDEV_VERSION.
#define VMMDEV_PORT_REQUEST    0
#define VMMDEV_VERSION         0x00010004u
#define VMMDEV_REQUEST_VERSION 0x00010001u  ///< VMMDEV_REQUEST_HEADER_VERSION.

/// Requests, VMMDevRequestType.
#define VMMDEV_GET_HOST_VERSION  4
#define VMMDEV_REPORT_GUEST_INFO 50
#define VMMDEV_HGCM_CONNECT      60
#define VMMDEV_HGCM_DISCONNECT   61
#define VMMDEV_HGCM_CALL64       63

/// VMMDevReqHostVersion's features: physical page lists for HGCM's buffers (VMMDEV_HVF_HGCM_PHYS_PAGE_LIST).
#define VMMDEV_HVF_PAGE_LIST 0x00000001u

/// VBOXOSTYPE_DOS, the guest's system as ReportGuestInfo tells it.
#define VMMDEV_OS_DOS 0x00010000u

/// HGCM's flags: the call is done, or cancelled. The service to connect to is one of the host's (LocalHost_Existing).
#define VMMDEV_HGCM_DONE          0x00000001u
#define VMMDEV_HGCM_CANCELLED     0x00000002u
#define VMMDEV_HGCM_LOCATION_HOST 2

/// HGCMFunctionParameterType: what an HGCM parameter is.
#define HGCM_PARAMETER_32BIT     1
#define HGCM_PARAMETER_64BIT     2
#define HGCM_PARAMETER_LINADDR   4  ///< Only as an empty buffer: a size and an address of 0.
#define HGCM_PARAMETER_PAGE_LIST 10

/// HGCMPageListInfo's flags: which way the buffer's data goes.
#define HGCM_TO_HOST   0x00000001u
#define HGCM_FROM_HOST 0x00000002u

#define VMMDEV_PAGE_SIZE 4096u

/// VirtualBox's status codes that DOS64 meets, from IPRT's err.h (Linux's vbox_err.h has them under the MIT license).
#define VINF_SUCCESS                0
#define VERR_GENERAL_FAILURE        (-1)
#define VERR_INVALID_PARAMETER      (-2)
#define VERR_INVALID_HANDLE         (-4)
#define VERR_NO_MEMORY              (-8)
#define VERR_PERMISSION_DENIED      (-10)
#define VERR_VERSION_MISMATCH       (-11)
#define VERR_NOT_IMPLEMENTED        (-12)
#define VERR_NOT_SUPPORTED          (-37)
#define VERR_ACCESS_DENIED          (-38)
#define VERR_BUFFER_OVERFLOW        (-41)
#define VERR_NOT_FOUND              (-78)
#define VERR_FILE_NOT_FOUND         (-102)
#define VERR_PATH_NOT_FOUND         (-103)
#define VERR_INVALID_NAME           (-104)
#define VERR_ALREADY_EXISTS         (-105)
#define VERR_TOO_MANY_OPEN_FILES    (-106)
#define VERR_WRITE_PROTECT          (-113)
#define VERR_SHARING_VIOLATION      (-114)
#define VERR_FILE_LOCK_FAILED       (-115)
#define VERR_FILE_LOCK_VIOLATION    (-116)
#define VERR_CANT_CREATE            (-117)
#define VERR_CANT_DELETE_DIR        (-118)
#define VERR_NOT_SAME_DEVICE        (-119)
#define VERR_FILENAME_TOO_LONG      (-120)
#define VERR_FILE_NOT_LOCKED        (-123)
#define VERR_DIR_NOT_EMPTY          (-125)
#define VERR_NOT_A_DIRECTORY        (-126)
#define VERR_IS_A_DIRECTORY         (-127)
#define VERR_FILE_TOO_BIG           (-128)
#define VERR_DISK_FULL              (-152)
#define VERR_NO_MORE_FILES          (-201)
#define VERR_HGCM_SERVICE_NOT_FOUND (-2900)
#define VINF_HGCM_ASYNC_EXECUTE     2903
#define VINF_BUFFER_OVERFLOW        41

/** VMMDevRequestHeader: every request starts with it. */
typedef struct
{
    uint32_t size;     ///< Of the whole request.
    uint32_t version;  ///< VMMDEV_REQUEST_VERSION.
    uint32_t type;     ///< VMMDEV_GET_HOST_VERSION...
    int32_t  rc;       ///< The device's status, VINF_SUCCESS or a VERR_*.
    uint32_t reserved;
    uint32_t requestor;  ///< 0: the kernel, whose trust the host does not question.
} vmmdev_header;

/** VMMDevReqHostVersion. */
typedef struct
{
    vmmdev_header header;
    uint16_t      major;
    uint16_t      minor;
    uint32_t      build;
    uint32_t      revision;
    uint32_t      features;  ///< VMMDEV_HVF_*.
} vmmdev_host_version;

/** VMMDevReportGuestInfo: the interface version and the guest's system. The device takes no other request first. */
typedef struct
{
    vmmdev_header header;
    uint32_t      interface_version;  ///< VMMDEV_VERSION.
    uint32_t      os_type;            ///< VMMDEV_OS_DOS.
} vmmdev_guest_info;

/** VMMDevHGCMRequestHeader. */
typedef struct
{
    vmmdev_header header;
    uint32_t      flags;   ///< VMMDEV_HGCM_DONE, set by the host when it has finished.
    int32_t       result;  ///< The service's status.
} vmmdev_hgcm_header;

/** VMMDevHGCMConnect. */
typedef struct
{
    vmmdev_hgcm_header header;
    uint32_t           location;  ///< VMMDEV_HGCM_LOCATION_HOST.
    char               service[128];
    uint32_t           client;  ///< Out: the client's ID.
} vmmdev_hgcm_connect;

/** VMMDevHGCMDisconnect. */
typedef struct
{
    vmmdev_hgcm_header header;
    uint32_t           client;
} vmmdev_hgcm_disconnect;

/** VMMDevHGCMCall: its parameters, hgcm_parameter each, follow it. */
typedef struct
{
    vmmdev_hgcm_header header;
    uint32_t           client;
    uint32_t           function;
    uint32_t           count;
} vmmdev_hgcm_call;

/** HGCMFunctionParameter64, packed to four bytes as VirtualBox has it: 16 bytes. */
typedef struct __attribute__((packed, aligned(4)))
{
    uint32_t type;  ///< HGCM_PARAMETER_*.

    union __attribute__((packed))
    {
        uint32_t value32;
        uint64_t value64;

        struct __attribute__((packed))
        {
            uint32_t size;    ///< Of the buffer.
            uint32_t offset;  ///< Of its hgcm_page_list, from the request's start.
        } page_list;

        uint8_t bytes[12];
    } u;
} hgcm_parameter;

/** HGCMPageListInfo: a buffer's pages, at least one. */
typedef struct
{
    uint32_t flags;         ///< HGCM_TO_HOST, HGCM_FROM_HOST or both.
    uint16_t first_offset;  ///< Where the data starts in the first page.
    uint16_t count;         ///< Pages.
    uint64_t pages[];       ///< Their physical addresses.
} hgcm_page_list;

_Static_assert(sizeof(vmmdev_header) == 24, "VMMDevRequestHeader is 24 bytes");
_Static_assert(sizeof(vmmdev_host_version) == 40, "VMMDevReqHostVersion is 40 bytes");
_Static_assert(sizeof(vmmdev_hgcm_header) == 32, "VMMDevHGCMRequestHeader is 32 bytes");
_Static_assert(sizeof(vmmdev_hgcm_connect) == 168, "VMMDevHGCMConnect is 168 bytes");
_Static_assert(sizeof(vmmdev_hgcm_call) == 44, "VMMDevHGCMCall is 44 bytes");
_Static_assert(sizeof(hgcm_parameter) == 16, "HGCMFunctionParameter64 is 16 bytes");
_Static_assert(sizeof(hgcm_page_list) == 8, "HGCMPageListInfo's header is 8 bytes");

#endif  // DOS64_VBOX_VMMDEV_H