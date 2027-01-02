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
 * @file format.h
 * @brief Formatting volumes with the DOS64 filesystems.
 *
 * Formatting writes the structures of an empty filesystem; it neither checks nor clears the data area, which is the
 * work of the FORMAT program.
 */

#ifndef DOS64_FS_FORMAT_H
#define DOS64_FS_FORMAT_H

#include <fs/fs.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** How to format a FAT volume. Zeros choose the usual values for the size of the device. */
    typedef struct
    {
        uint32_t    type;          ///< 12, 16 or 32; 0 chooses by size.
        uint32_t    cluster_size;  ///< In bytes, a power of two up to 64 KiB.
        uint32_t    root_entries;  ///< FAT12 and FAT16 root directory entries.
        uint32_t    fats;          ///< Copies of the FAT, usually 2.
        uint32_t    fat_sectors;  ///< Sectors of each FAT12 or FAT16 FAT, when more than the volume needs; 0 for those.
        uint32_t    serial;       ///< 0 makes one from the date and time.
        const char *label;        ///< UTF-8, or NULL for none.
        uint64_t    hidden;       ///< Sectors before the volume, such as its partition's start.
        uint16_t    sectors_per_track;
        uint16_t    heads;
        uint8_t     media;  ///< Media descriptor byte.
        uint8_t     drive;  ///< BIOS drive number: 0x00 for floppies, 0x80 for disks.
    } fs_fat_format_options;

    /**
     * Writes an empty FAT filesystem over the whole device. Standard floppy sizes get their standard layout.
     * Returns FS_UNSUPPORTED when the options do not fit the device, such as FAT32 on a disk too small for it.
     */
    fs_status fs_fat_format(const fs_device *device, const fs_fat_format_options *options);

    /**
     * Marks the clusters that hold @p sectors bad in every FAT of the FAT volume on @p device, as FORMAT does with the
     * sectors it cannot read; @p marked counts them. FS_IO_ERROR when a sector is in the boot sector, the FATs or the
     * root directory, which nothing can stand in for.
     */
    fs_status fs_fat_mark_bad(const fs_device *device, const uint64_t *sectors, size_t count, uint32_t *marked);

    /** How to format an exFAT volume. Zeros choose the usual values for the size of the device. */
    typedef struct
    {
        uint32_t    cluster_size;  ///< In bytes, a power of two from the sector size up to 32 MiB.
        uint32_t    serial;        ///< 0 makes one from the date and time.
        const char *label;         ///< UTF-8, up to 11 characters, or NULL for none.
        uint64_t    hidden;        ///< Sectors before the volume, such as its partition's start.
    } fs_exfat_format_options;

    /**
     * Writes an empty exFAT filesystem over the whole device, with its allocation bitmap, up-case table and root
     * directory. Returns FS_UNSUPPORTED when the device is smaller than 1 MiB or the options do not fit it.
     */
    fs_status fs_exfat_format(const fs_device *device, const fs_exfat_format_options *options);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_FS_FORMAT_H