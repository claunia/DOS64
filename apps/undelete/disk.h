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
 * @file disk.h
 * @brief UNDELETE's reading of a FAT or exFAT volume's own structures: directories by name, the entries deleted in
 * them, which clusters are free, and the sectors a deleted file's data was in.
 */

#ifndef DOS64_UNDELETE_DISK_H
#define DOS64_UNDELETE_DISK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <fs/fs.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define DISK_EXFAT 64   ///< disk.type of an exFAT volume; FAT's are 12, 16 and 32.
#define DISK_NAME  768  ///< Bytes of a name, UTF-8, with its terminator.

    typedef struct
    {
        const fs_device *device;
        int              type;
        uint32_t         sector_size, cluster_sectors, cluster_bytes, clusters;
        uint64_t         fat_start, data_start, root_start;
        uint32_t         fat_sectors, root_sectors, root_cluster;
        uint8_t         *fat;  ///< The whole FAT.
        uint8_t         *map;  ///< exFAT's allocation bitmap; NULL on FAT.
    } disk;

    /** A deleted file found in a directory. */
    typedef struct
    {
        char     name[DISK_NAME];  ///< Its long name, or its 8.3 name; see known.
        bool     known;            ///< Its whole name is known: an 8.3 name alone lost its first character.
        uint8_t  attributes;
        uint64_t size;
        uint32_t first;       ///< Its first cluster; 0 for an empty file.
        bool     contiguous;  ///< exFAT says its clusters follow each other; FAT's are only taken to.
        fs_time  modified;
    } disk_deleted;

    /** How much of a deleted file's data is still there. */
    typedef enum
    {
        DISK_INTACT,   ///< Every cluster it needs is free.
        DISK_PARTIAL,  ///< Its first cluster is free, but not all of those after it.
        DISK_LOST,     ///< Its first cluster is another file's now.
    } disk_condition;

    /** Reads the volume's layout and its FAT or bitmap: false when it is neither FAT nor exFAT. */
    bool disk_open(const fs_device *device, disk *d);
    void disk_close(disk *d);

    bool disk_cluster_free(const disk *d, uint32_t cluster);

    /** The cluster a sector of the data area is in; 0 for a sector outside it. */
    uint32_t disk_cluster_of(const disk *d, uint64_t sector);

    /**
     * The whole of the directory @p path names, from the root, as "\DIR\SUB" with long or 8.3 names: its entries in
     * @p data, from malloc, and their bytes in @p bytes. False when it is not found.
     */
    bool disk_directory(disk *d, const char *path, uint8_t **data, size_t *bytes);

    /** The files deleted in a directory's entries, at most @p max; returns how many. */
    size_t disk_deleted_files(const disk *d, const uint8_t *data, size_t bytes, disk_deleted *out, size_t max);

    /** How much of a deleted file's data, from its first cluster on, is still there. */
    disk_condition disk_check(const disk *d, uint32_t first, uint64_t size);

    /** The same for the runs of sectors the Delete Tracker recorded. */
    disk_condition disk_check_runs(const disk *d, const fs_extent *runs, uint32_t count);

    /** Reads @p size bytes of a deleted file from its first cluster on, in clusters one after another. */
    bool disk_read_file(const disk *d, uint32_t first, uint64_t size, uint8_t *out);

    /** Reads @p size bytes from the runs of sectors the Delete Tracker recorded. */
    bool disk_read_runs(const disk *d, const fs_extent *runs, uint32_t count, uint64_t size, uint8_t *out);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_UNDELETE_DISK_H