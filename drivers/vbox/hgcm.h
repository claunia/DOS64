// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file hgcm.h
 * @brief VirtualBox's VMM device and its HGCM calls: requests built in DMA memory and handed to the device (D400).
 *
 * The caller gives memory the device can read and write, below 4 GiB and physically contiguous, and the function that
 * writes a request's physical address to the device's port. Each request is built at the start of that memory and
 * each buffer an HGCM call passes is copied after it, described to the host by a page list, then copied back for the
 * buffers the host writes. One request is outstanding at a time, as the kernel runs one file system call at a time.
 */

#ifndef DOS64_VBOX_HGCM_H
#define DOS64_VBOX_HGCM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "vmmdev.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define VMMDEV_REQUEST_AREA 4096u  ///< The memory's first bytes, which the request and its page lists take.
#define HGCM_PARAMETERS_MAX 8      ///< A call's parameters, at most: SHFL_FN_LIST's eight.

    /** The device, as the driver reaches it. */
    typedef struct
    {
        /** Writes the request at @p physical to the device's request port: when it returns, the device has taken it. */
        void (*submit)(void *context, uint64_t physical);

        /** Waits a moment while an HGCM call the host finishes later runs; may be NULL. */
        void (*pause)(void *context);
        void *context;

        uint8_t *memory;    ///< Device memory, from a page boundary.
        uint64_t physical;  ///< Its physical address, below 4 GiB.
        size_t   size;      ///< At least VMMDEV_REQUEST_AREA and one page more.
    } vmmdev_link;

    /** What an HGCM parameter is, as the caller gives it. */
    typedef enum
    {
        HGCM_U32,     ///< value32, in and out.
        HGCM_U64,     ///< value64, in and out.
        HGCM_IN,      ///< A buffer the host reads.
        HGCM_OUT,     ///< A buffer the host writes.
        HGCM_IN_OUT,  ///< A buffer the host reads and writes.
        HGCM_NONE     ///< No buffer, as for an optional parameter: 0 bytes at linear address 0.
    } hgcm_kind;

    typedef struct
    {
        hgcm_kind kind;
        uint32_t  value32;
        uint64_t  value64;
        void     *data;
        uint32_t  size;  ///< Of the buffer; after the call, what the host says it used, never more.
    } hgcm_parm;

    /** The bytes of buffers one call may pass, all of them together. */
    size_t hgcm_capacity(const vmmdev_link *link);

    /** Tells the device the guest's interface version and system, without which it takes no other request. */
    int32_t vmmdev_report_guest(vmmdev_link *link);

    /** The host's VirtualBox version and features: VINF_SUCCESS, or the device's status. */
    int32_t vmmdev_get_host_version(vmmdev_link *link, vmmdev_host_version *out);

    /** Connects to the host's service @p service, such as "VBoxSharedFolders", its client's ID in @p client. */
    int32_t hgcm_connect(vmmdev_link *link, const char *service, uint32_t *client);

    int32_t hgcm_disconnect(vmmdev_link *link, uint32_t client);

    /**
     * Calls @p function of the service @p client is connected to with @p count parameters (at most
     * HGCM_PARAMETERS_MAX, their buffers hgcm_capacity() bytes at most together): the device's status when it refused
     * the request, else the service's. Values and the buffers the host writes are copied back into @p parms.
     */
    int32_t hgcm_call(vmmdev_link *link, uint32_t client, uint32_t function, hgcm_parm *parms, uint32_t count);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_VBOX_HGCM_H