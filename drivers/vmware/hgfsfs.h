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
 * @file hgfsfs.h
 * @brief A VMware shared folder as a DOS64 volume: lib/fs's driver interface on an HGFS client, for drivers/fs's
 * adapter (D399).
 *
 * HGFS names files by their paths, as SMB2 does: the volume gives each path it meets a number, as smbfs does, and
 * keeps the path of each number. Names are found in the directories' listings without regard to case, the host's
 * spelling then sent, and long names get 8.3 aliases; a listing is kept for two seconds, until something is changed
 * through the volume. The host's attribute flags are DOS's, a Unix host's dot files hidden and its files without write
 * permission read-only; a file made read-only loses its write permissions, and one made writable gets its owner's.
 * HGFS's version 3 has no byte-range locks, so DOS64's own are the only ones; the host's other programs do not meet
 * them.
 */

#ifndef DOS64_VMWARE_HGFSFS_H
#define DOS64_VMWARE_HGFSFS_H

#include <fs/fs.h>

#include "hgfs.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** What the volume needs besides its client. */
    typedef struct
    {
        void *(*allocate)(size_t size);
        void (*free)(void *pointer);
        uint64_t (*milliseconds)(void);

        /** UTC seconds as the local time DOS keeps, and back; NULL keeps UTC. */
        int64_t (*to_local)(int64_t seconds);
        int64_t (*from_local)(int64_t seconds);

        /**
         * Opens the channel and the session again after a call found them lost, as when the virtual machine was
         * suspended: false when it cannot. May be NULL.
         */
        bool (*reconnect)(void *context);

        /** Called when the volume is unmounted; may be NULL. */
        void (*unmounted)(void *context);
        void *context;
    } hgfsfs_host;

    /** The HGFS driver: its mount() is not used, as volumes are made by hgfsfs_mount(). */
    extern const fs_driver hgfsfs_driver;

    /**
     * Makes a volume of @p base, the host's path that is its root ("share", "share\dir", or "" for the host's root,
     * whose directories are the shares, which cannot be changed), on @p client, labelled @p label.
     */
    fs_status hgfsfs_mount(hgfs_client *client, const char *base, const char *label, const hgfsfs_host *host,
                           fs_volume **volume);

    /** The fs_status of an HGFS status: FS_LOCKED for a refused access, as ERROR_ACCESS_DENIED. */
    fs_status hgfsfs_status(uint32_t status);

    /** A Windows time (UTC) as a local date and time, and back. */
    void     hgfsfs_time(const hgfsfs_host *host, uint64_t filetime, fs_time *time);
    uint64_t hgfsfs_filetime(const hgfsfs_host *host, const fs_time *time);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_VMWARE_HGFSFS_H