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
 * @file btrfsfs.h
 * @brief btrfs as one of lib/fs's file systems, read only, on DOS64's btrfs reader: what BTRFS.IFS gives the adapter.
 *
 * The volume is the reader's, its entries lib/fs's: names found without regard to case, 8.3 aliases made for the long
 * names as Windows makes them, unique in their directory, times in local time, DOS's attributes. Symbolic links are
 * shown as what they name, a file or a directory, resolved where they are; those that name nothing, devices, FIFOs and
 * sockets are left out. Each directory's entries are read once and kept, a few directories at a time, as lookups and
 * searches go through them from the start again and again: the volume never changes, as nothing writes to it.
 */

#ifndef DOS64_BTRFS_BTRFSFS_H
#define DOS64_BTRFS_BTRFSFS_H

#include <fs/fs.h>

#include "reader.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** What a volume is mounted with. */
    typedef struct
    {
        /** The subvolume shown as the root, by its ID: 0 for the default one, 5 for the top level. */
        uint64_t subvolume;

        /**
         * Or by its path from the top level, as Linux's subvol= option names it, its names separated by '/' or '\' and
         * found without regard to case; NULL or "" when @c subvolume chooses. The path must name a subvolume.
         */
        const char *subvolume_path;

        /** The volume's other devices, besides the one it is mounted from, in any order; may be NULL. */
        const btrfs_device *others;
        unsigned            other_count;

        /** Turns seconds since 1970 in UTC into local time; NULL keeps UTC. */
        int64_t (*local_time)(int64_t utc);

        /**
         * Whether a volume that cannot be mounted now, as one whose other devices are not all there yet, is mounted
         * when it is first used, and at each use after until it is: its label and UUID read from its superblock.
         */
        bool put_off;
    } btrfsfs_options;

    /** The driver; its mount takes the default subvolume of a volume on one device. */
    extern const fs_driver btrfsfs_driver;

    /**
     * Mounts the btrfs volume on @p device, which reads sectors of 512, 1024, 2048 or 4096 bytes, with @p options,
     * which may be NULL: FS_NOT_FS when it holds none, FS_NOT_FOUND when the subvolume asked for is not there.
     */
    fs_status btrfsfs_mount(const fs_device *device, const btrfsfs_options *options, fs_volume **volume);

    /** The reader's information of a volume btrfsfs_mount() mounted; only its label and UUID while it is put off. */
    void btrfsfs_info(fs_volume *volume, btrfs_info *info);

    /** Whether the volume is mounted, rather than put off. */
    bool btrfsfs_is_mounted(fs_volume *volume);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_BTRFS_BTRFSFS_H