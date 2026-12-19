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
 * @file volume.h
 * @brief DEFRAG's model of a FAT or exFAT volume: the clusters, every file and directory with its clusters in order
 * and where its entry is, and how fragmented they are.
 */

#ifndef DOS64_DEFRAG_VOLUME_H
#define DOS64_DEFRAG_VOLUME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <fs/fs.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define VOLUME_EXFAT 64   ///< volume.type of exFAT; FAT's are 12, 16 and 32.
#define VOLUME_PATH  520  ///< Bytes of a path, UTF-8, with its terminator.

#define CLUSTER_FREE 0
#define CLUSTER_BAD  0xFFFFFFFE  ///< volume.owner of a bad cluster; of a file's, its object's index + 1.
#define CLUSTER_END  0xFFFFFFFF  ///< volume.next of the last cluster of a chain.

    /** What an object is. */
    typedef enum
    {
        OBJECT_FILE,
        OBJECT_DIRECTORY,
        OBJECT_ROOT,    ///< FAT32's or exFAT's root directory, whose first cluster the boot sector gives.
        OBJECT_SYSTEM,  ///< exFAT's allocation bitmap or up-case table: never moved.
    } object_kind;

    /** A file or directory with clusters. */
    typedef struct
    {
        char        path[VOLUME_PATH];  ///< From the root, as "\DIR\NAME.TXT".
        object_kind kind;
        uint8_t     attributes;
        uint64_t    size;      ///< Bytes; a directory's is its clusters'.
        uint32_t   *clusters;  ///< In the file's order.
        uint32_t    count;
        uint32_t    fragments;  ///< Runs of clusters one after another: 1 when it is in one piece.
        bool        no_chain;   ///< exFAT: its clusters follow each other, and the FAT does not chain them.
        uint32_t    parent;     ///< The object of the directory its entry is in; for roots, itself.
        uint32_t    entry;      ///< The byte offset of its entry in that directory: FAT's short entry, exFAT's set.
    } object;

    typedef struct
    {
        const fs_device *device;
        int              type;
        uint32_t         sector_size, cluster_sectors, cluster_bytes, clusters;
        uint64_t         fat_start, data_start, root_start;  ///< root_start: FAT12 and FAT16's root directory.
        uint32_t         fat_sectors, fats, root_sectors, root_cluster;
        uint32_t        *next;   ///< The FAT: each cluster's next, 0 for a free one.
        uint32_t        *owner;  ///< Each cluster's object index + 1, CLUSTER_FREE or CLUSTER_BAD.
        object          *objects;
        uint32_t         object_count, object_capacity;
        uint32_t         bitmap_first, bitmap_count;  ///< exFAT's allocation bitmap's clusters.
    } volume;

    /** Fragmentation, as DEFRAG reports it. */
    typedef struct
    {
        uint32_t files, directories;
        uint32_t fragmented;    ///< Files and directories in more than one piece.
        uint64_t fragments;     ///< Pieces in all.
        uint32_t used, free;    ///< Clusters.
        uint32_t free_runs;     ///< Runs of free clusters.
        uint32_t largest_free;  ///< The longest run of them.
        unsigned percent;       ///< Of the clusters in use, the share in files of more than one piece.
    } volume_stats;

    /** Reads the volume's layout, its FAT or bitmap and every directory: false when it is no FAT or exFAT volume. */
    bool volume_open(const fs_device *device, volume *v);
    void volume_close(volume *v);

    bool volume_is_free(const volume *v, uint32_t cluster);

    void volume_stats_of(const volume *v, volume_stats *out);

    /** The object at @p index, from 0. */
    static inline object *volume_object(volume *v, uint32_t index) { return &v->objects[index]; }

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DEFRAG_VOLUME_H