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
 * @file xdfvolume.h
 * @brief FORMAT's XDF volumes: the empty FAT12 volume of an XDF diskette, built in memory before it is written.
 *
 * An XDF diskette cannot be formatted through the drive's sectors, as its own layout is not what the drive's format
 * gives: FORMAT builds the whole volume in memory, its logical sectors in turn, marks the clusters that have no sector
 * and those whose sectors did not read back, and lays it out as an image file of the diskette, with the little volume
 * of standard sectors that tells other systems what the diskette is. lib/floppy's layouts then say where each sector
 * of the image goes.
 */

#ifndef DOS64_FORMAT_XDFVOLUME_H
#define DOS64_FORMAT_XDFVOLUME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <floppy/xdf.h>
#include <fs/fs.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define XDF_VOLUME_STANDARD 8  ///< Sectors of the little volume, the standard sectors 1 to 8 of cylinder 0.

    /** What FORMAT says of a volume it made. */
    typedef struct
    {
        uint32_t cluster_size;  ///< In bytes.
        uint32_t clusters;      ///< Of the volume.
        uint32_t bad;           ///< Marked bad: those with no sector, and those that did not read back.
        uint32_t serial;
    } xdf_volume_info;

    /**
     * Writes an empty volume of @p format in @p volume, xdf_total() sectors of 512 bytes in logical order, with
     * @p label or none, and marks bad the clusters that have no sector on the diskette. @p codepage and @p now are an
     * fs_device's. False when it cannot be made.
     */
    bool xdf_volume_build(const xdf_format *format, const char *label, const nls_codepage *codepage,
                          void (*now)(fs_time *time), uint8_t *volume);

    /**
     * Marks bad the clusters of the logical sectors @p sectors of @p volume, which did not read back. False when one
     * of them is of the boot sector, the FAT or the root directory, which nothing can stand in for.
     */
    bool xdf_volume_mark_bad(const xdf_format *format, uint8_t *volume, const uint64_t *sectors, size_t count);

    /** The volume's sizes and serial number. */
    void xdf_volume_get_info(const xdf_format *format, const uint8_t *volume, xdf_volume_info *info);

    /**
     * Lays @p volume out in @p image, of the same size, as an image file of the diskette: its logical sectors, with
     * the little volume of standard sectors, made here, in the place of the second FAT's first sectors. False when the
     * little volume cannot be made.
     */
    bool xdf_volume_image(const xdf_format *format, const uint8_t *volume, const nls_codepage *codepage,
                          void (*now)(fs_time *time), uint8_t *image);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_FORMAT_XDFVOLUME_H