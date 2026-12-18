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
 * @file smbfs.h
 * @brief A share as a DOS64 volume: lib/fs's driver interface on an SMB2 tree, for the redirector's drive letters.
 */

#ifndef DOS64_SMB_SMBFS_H
#define DOS64_SMB_SMBFS_H

#include <fs/fs.h>
#include <smb/smb2.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** What the volume needs besides the connection: memory, the time, and who to tell when it is unmounted. */
    typedef struct
    {
        void *(*allocate)(size_t size);
        void (*free)(void *pointer);
        uint64_t (*milliseconds)(void);

        /** Turns a FILETIME (UTC) into the local time DOS keeps, and back; NULL keeps UTC. */
        int64_t (*to_local)(int64_t seconds);
        int64_t (*from_local)(int64_t seconds);

        /** Called when the volume is unmounted, to end the connection; may be NULL. */
        void (*unmounted)(void *context);
        void *context;
    } smbfs_host;

    /** The SMB driver: its mount() is not used, as volumes are made by smbfs_mount(). */
    extern const fs_driver smbfs_driver;

    /** Makes a volume of tree @p tree of @p client, named @p label (the share's name). */
    fs_status smbfs_mount(smb_client *client, uint32_t tree, const char *label, const smbfs_host *host,
                          fs_volume **volume);

    /** The fs_status of an NTSTATUS. */
    fs_status smbfs_status(smb_status status);

    /** A FILETIME as a local date and time, and back. */
    void     smbfs_time(const smbfs_host *host, uint64_t filetime, fs_time *time);
    uint64_t smbfs_filetime(const smbfs_host *host, const fs_time *time);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SMB_SMBFS_H