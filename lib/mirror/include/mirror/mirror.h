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
 * @file mirror.h
 * @brief The unformat image (D196): MIRROR.FIL, the old contents of a volume's sectors that a format overwrites or
 * that MIRROR keeps, and MIRORSAV.FIL, which finds it after a format. MIRROR, FORMAT and UNFORMAT share it.
 *
 * MIRROR.FIL is a header of MIRROR_HEADER bytes, then the table of the ranges of the volume's sectors saved, then the
 * table of the image file's own runs on the volume, each table padded to whole sectors, then the saved sectors, range
 * after range. MIRORSAV.FIL is a header naming the image file's runs, so that UNFORMAT reads it with the volume
 * locked, whatever the filesystem on the volume is by then. Numbers are little-endian.
 */

#ifndef DOS64_MIRROR_MIRROR_H
#define DOS64_MIRROR_MIRROR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define MIRROR_HEADER     512   ///< Bytes of MIRROR.FIL's header, and of MIRORSAV.FIL's.
#define MIRROR_RANGES_MAX 4096  ///< Ranges of an image.
#define MIRROR_RUNS_MAX   4096  ///< Runs of the image file.

    /** What saved the image. */
    enum
    {
        MIRROR_BY_MIRROR = 1,  ///< MIRROR: the boot area, FATs and root directory, to put back after damage.
        MIRROR_BY_FORMAT = 2,  ///< FORMAT: every sector its format writes, to undo it.
    };

    /** The filesystem the image is of. */
    enum
    {
        MIRROR_FAT12 = 12,
        MIRROR_FAT16 = 16,
        MIRROR_FAT32 = 32,
        MIRROR_EXFAT = 64,
    };

    /** A run of a volume's sectors. */
    typedef struct
    {
        uint64_t sector, count;
    } mirror_range;

    /** MIRROR.FIL's header. */
    typedef struct
    {
        uint32_t sector_size;
        uint64_t volume_sectors;
        uint32_t serial;      ///< The volume's serial number when saved.
        uint8_t  filesystem;  ///< MIRROR_FAT12 and so on.
        uint8_t  by;          ///< MIRROR_BY_*.
        uint16_t year;
        uint8_t  month, day, hour, minute, second;
        char     label[12];     ///< The volume's label, or empty.
        uint32_t range_count;   ///< Ranges of sectors saved.
        uint32_t run_count;     ///< Runs of the image file.
        uint64_t data_sectors;  ///< Sectors saved, in all.
        uint32_t data_crc;      ///< CRC-32 of the saved sectors, in order.
    } mirror_info;

    /** Writes the header. */
    void mirror_header_write(uint8_t out[MIRROR_HEADER], const mirror_info *info);

    /** Reads a header: false when the bytes are not one, or its checksum or counts are wrong. */
    bool mirror_header_read(const uint8_t in[MIRROR_HEADER], mirror_info *info);

    /** Sectors a table of @p count ranges or runs takes, padded. */
    uint64_t mirror_table_sectors(uint32_t count, uint32_t sector_size);

    /** Sectors of the whole image: header, both tables and data. */
    uint64_t mirror_image_sectors(const mirror_info *info);

    /** Where the saved data starts, in sectors from the image's start. */
    uint64_t mirror_data_start(const mirror_info *info);

    /** Writes a table of @p count ranges into @p out, of mirror_table_sectors() sectors, zero padded. */
    void mirror_table_write(uint8_t *out, const mirror_range *ranges, uint32_t count, uint32_t sector_size);

    /** Reads a table of @p count ranges. */
    void mirror_table_read(const uint8_t *in, mirror_range *ranges, uint32_t count);

    /** MIRORSAV.FIL: the image file's runs, in @p out of MIRROR_HEADER bytes; false when they do not fit. */
    bool mirror_save_write(uint8_t out[MIRROR_HEADER], const mirror_range *runs, uint32_t count);

    /** Reads MIRORSAV.FIL: false when it is not one. At most @p max runs, how many in @p count. */
    bool mirror_save_read(const uint8_t in[MIRROR_HEADER], mirror_range *runs, uint32_t max, uint32_t *count);

    /** A volume's layout, from its boot sector. */
    typedef struct
    {
        uint8_t  filesystem;  ///< MIRROR_FAT12 and so on, 0 when the boot sector is neither FAT's nor exFAT's.
        uint32_t sector_size;
        uint64_t sectors;         ///< Of the volume.
        uint64_t system_sectors;  ///< Up to the first cluster: boot area, FATs, FAT12 and FAT16's root directory.
        uint32_t cluster_sectors;
        uint32_t serial;
        char     label[12];  ///< FAT's boot sector label, or empty.
    } mirror_layout;

    /** Reads a FAT or exFAT boot sector: false when it is neither. */
    bool mirror_layout_read(const uint8_t *boot, size_t length, mirror_layout *layout);

    /** The start of a volume up to @p clusters clusters past its system area, in sectors, within the volume. */
    uint64_t mirror_head_sectors(const mirror_layout *layout, uint32_t clusters);

    /** Whether @p sector is the first of an image's header: its magic and checksum. */
    bool mirror_is_header(const uint8_t in[MIRROR_HEADER]);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_MIRROR_MIRROR_H