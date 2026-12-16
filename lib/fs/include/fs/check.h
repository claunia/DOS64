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
 * @file check.h
 * @brief Checking FAT and exFAT volumes: their structures, read without mounting them, and what is on them.
 *
 * CHKDSK reports what fs_check() finds; SCANDISK repairs it (D038). The check is meant to be at least as thorough as
 * fsck.vfat's and fsck.exfat's: the boot sector and its backup, FSInfo and the exFAT boot checksum, the FAT copies,
 * every directory entry (names, long-name pieces and their checksums, "." and "..", duplicates, dates, attributes,
 * exFAT entry sets with their checksums and name hashes), every cluster chain, and the allocation bitmap and up-case
 * table of exFAT. It changes nothing.
 */

#ifndef DOS64_FS_CHECK_H
#define DOS64_FS_CHECK_H

#include <fs/fs.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Where a problem is, in the order SCANDISK checks them. */
    typedef enum
    {
        FS_AREA_BOOT,         ///< The boot sector, its backup, FSInfo, the exFAT boot region.
        FS_AREA_FAT,          ///< The FATs: media byte, copies, values outside the volume.
        FS_AREA_DIRECTORIES,  ///< Directory entries: names, long names, ".", "..", dates, attributes, entry sets.
        FS_AREA_FILES,        ///< Cluster chains: invalid, cross-linked, sizes.
        FS_AREA_FREE_SPACE,   ///< Lost clusters, and the exFAT allocation bitmap and up-case table.
        FS_AREA_COUNT
    } fs_check_area;

    /** What a volume holds, and how many problems it has. Sizes are in clusters. */
    typedef struct
    {
        char     type[8];  ///< "FAT12", "FAT16", "FAT32" or "exFAT".
        char     label[64];
        fs_time  label_time;  ///< When the FAT volume label was written; a zero year when unknown.
        uint32_t serial;
        uint32_t cluster_size;  ///< In bytes.
        uint64_t clusters, free_clusters, bad_clusters;
        uint64_t files, hidden_files, directories;
        uint64_t file_clusters, hidden_clusters, directory_clusters;

        uint64_t errors;                      ///< Every problem reported.
        uint64_t fixed;                       ///< Those repaired.
        uint64_t area_errors[FS_AREA_COUNT];  ///< The problems in each area.
        uint64_t lost_clusters, lost_chains;  ///< In use, but in no file or directory.
        uint64_t cross_linked;                ///< Files or directories that share a cluster with another.
        uint64_t unreadable;                  ///< Clusters the surface scan could not read, left unmarked.
        uint64_t marked_bad;                  ///< Those marked bad, after moving what they held.
    } fs_check_report;

    /** What to do about a problem that can be repaired. */
    typedef enum
    {
        FS_FIX_SKIP,    ///< Leave it.
        FS_FIX_REPAIR,  ///< Repair it the first way offered.
        FS_FIX_OTHER,   ///< Repair it the other way, when there is one.
    } fs_fix_choice;

    typedef struct
    {
        /** A problem in @p area: in the file or directory at @p path, or the volume's own when @p path is empty. */
        void (*problem)(void *context, fs_check_area area, const char *path, const char *text);

        /** Every file and directory, with how many separate pieces its clusters are in. May be NULL. */
        void (*file)(void *context, const char *path, uint8_t attributes, uint64_t size, uint32_t fragments);

        /**
         * How far the check is: @p done of @p total in @p area, which the areas follow in order. Returning false stops
         * the check. May be NULL.
         */
        bool (*progress)(void *context, fs_check_area area, uint64_t done, uint64_t total);

        /**
         * Asked, after the problem callback, for each problem that can be repaired, when the device can be written:
         * @p fix says how it would be, @p other the other way there is, or NULL. NULL to repair nothing.
         */
        fs_fix_choice (*fix)(void *context, fs_check_area area, const char *path, const char *problem, const char *fix,
                             const char *other);

        /** Before a sector is first changed, what it held: for an undo file. May be NULL. */
        void (*saving)(void *context, uint64_t sector, const void *data, uint32_t size);

        /**
         * The clusters a surface scan could not read, one bit each from cluster 2, as in fs_surface; NULL for none.
         * What files have in them is moved to good clusters, which converts exFAT files kept without a FAT chain, and
         * they are marked bad, as the fix callback allows.
         */
        const uint8_t *unreadable;

        void *context;
    } fs_check_callbacks;

    /**
     * Checks the FAT or exFAT volume on @p device. FS_NOT_FS when it holds neither, FS_NO_MEMORY when its FAT does not
     * fit in memory, FS_END when the progress callback stopped it; otherwise FS_OK, with what was found in @p report.
     */
    fs_status fs_check(const fs_device *device, fs_check_report *report, const fs_check_callbacks *callbacks);

    /** Where a volume's clusters are, and which are in use or marked bad: what a surface scan reads and shows. */
    typedef struct
    {
        uint64_t data_start;       ///< The sector of the first cluster.
        uint32_t cluster_sectors;  ///< Sectors in each cluster.
        uint32_t clusters;         ///< Clusters, the first numbered 2.
        uint8_t *used;             ///< One bit for each cluster in use, from cluster 2.
        uint8_t *bad;              ///< One bit for each cluster marked bad.
    } fs_surface;

    /** Reads the layout and the FAT, or exFAT's allocation bitmap, of the volume on @p device. */
    fs_status fs_surface_open(const fs_device *device, fs_surface *surface);
    void      fs_surface_close(const fs_device *device, fs_surface *surface);

    static inline bool fs_surface_bit(const uint8_t *bits, uint32_t cluster)
    { return bits[(cluster - 2) / 8] & 1 << (cluster - 2) % 8; }

#ifdef __cplusplus
}
#endif

#endif  // DOS64_FS_CHECK_H