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
 * @file vboxsffs.h
 * @brief A VirtualBox shared folder as a DOS64 volume: lib/fs's driver interface on the shared folders service, for
 * drivers/fs's adapter (D400).
 *
 * The volume names entries by numbers and keeps the host's path of each; names are found without regard to case in the
 * directories' listings, with 8.3 aliases, and sent to the host as it spells them; DOS's sharing modes become the
 * service's deny flags, and DOS's locks its locks.
 */

#ifndef DOS64_VBOX_VBOXSFFS_H
#define DOS64_VBOX_VBOXSFFS_H

#include <fs/fs.h>

#include "shflcall.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** What the volume needs besides the service. */
    typedef struct
    {
        void *(*allocate)(size_t size);
        void (*free)(void *pointer);
        uint64_t (*milliseconds)(void);

        /** UTC seconds as the local time DOS keeps, and back; NULL keeps UTC. */
        int64_t (*to_local)(int64_t seconds);
        int64_t (*from_local)(int64_t seconds);

        /** Tells the log what the host refused, with VirtualBox's status; may be NULL. */
        void (*refused)(void *context, const char *what, const char *path, int32_t rc);

        /** Called when the volume is unmounted, to unmap the folder; may be NULL. */
        void (*unmounted)(void *context);
        void *context;
    } vboxsffs_host;

    /** The folder. */
    typedef struct
    {
        const char *label;  ///< The folder's name, UTF-8: the drive's label.
        const char *path;   ///< The directory below the folder that is the drive's root, '\' between names; "".
        uint32_t    root;   ///< SHFL_FN_MAP_FOLDER's.
    } vboxsffs_options;

    /** The driver: its mount() is not used, as volumes are made by vboxsffs_mount(). */
    extern const fs_driver vboxsffs_driver;

    /** Makes a volume of the folder @p options names on @p client, which it keeps using until it is unmounted. */
    fs_status vboxsffs_mount(shfl_client *client, const vboxsffs_options *options, const vboxsffs_host *host,
                             fs_volume **volume);

    /** The fs_status of a VirtualBox status @p rc. */
    fs_status vboxsffs_status(int32_t rc);

    /** The DOS error of the volume's last call that lib/fs has no status for, then forgotten: 0 for none. */
    int vboxsffs_take_error(void);

    /** SHFL_FN_FLUSH of @p file: 0, or a DOS error. */
    int vboxsffs_commit(fs_file *file);

    /** The file's size and times as the host had them when it was opened, or as its writes left them. */
    void vboxsffs_attributes(fs_file *file, uint64_t *size, fs_time *created, fs_time *modified, fs_time *accessed);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_VBOX_VBOXSFFS_H