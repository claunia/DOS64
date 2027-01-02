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
 * @file xdf.h
 * @brief IBM's eXtended Density Format: where each logical sector of an XDF disk is, and how its tracks are formatted.
 *
 * An XDF disk holds 1.52 MB on a 5.25" high density disk, 1.86 MB on a 3.5" one and 3.68 MB on a 3.5" extra-high
 * density one, as 19, 23 and 46 logical sectors a track, by recording sectors of 1 to 16 KB, which waste less of a
 * track on gaps than 512-byte ones. Its tracks past cylinder 0 hold a few such sectors, numbered 80h plus their size
 * code, some of a logical track on the other head. Cylinder 0 holds 512-byte sectors from 81h on, and on head 0 eight
 * standard ones, 1 to 8, a little FAT volume that tells other systems what the disk is. Its logical second FAT is read
 * from the first, and five logical sectors of it, four of a 3.68 MB disk, have no sector at all: XDF's FAT marks their
 * clusters bad.
 *
 * The layouts are those of XDF.COM and XDFCOPY, PC-DOS 7's, and the 3.68 MB one that of OS/2's XDFCOPY and
 * XDFLOPPY.FLT (D596): the floppy controller driver reads and writes an XDF disk through them, and XDFCOPY copies one
 * and formats one with them. An image file of an XDF disk holds its logical sectors, but the eight standard sectors in
 * the place of the second FAT, and again those from 4 in that of the sectors with none, as images of XDF disks have
 * been made.
 */

#ifndef DOS64_FLOPPY_XDF_H
#define DOS64_FLOPPY_XDF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define XDF_CYLINDERS   80
#define XDF_HEADS       2
#define XDF_FILL        0x69   ///< What XDFCOPY's FORMAT TRACK fills sectors with.
#define XDF_BIG_SIZES   4      ///< Most sectors a track past cylinder 0 has on one head.
#define XDF_MAX_SECTORS 46     ///< Most logical sectors a track.
#define XDF_MAX_TRACK   37     ///< Most sectors xdf_track_sectors() gives: a head of a 3.68 MB disk's cylinder 0.
#define XDF_MAX_SLOTS   117    ///< Most sectors xdf_format_track() gives.
#define XDF_MAX_SECTOR  16384  ///< The biggest sector, in bytes.

    /** One of the XDF formats. */
    typedef struct
    {
        const char *name;              ///< "1.52M 5.25\"", "1.86M 3.5\"" or "3.68M 3.5\"".
        uint8_t     sectors;           ///< Logical sectors per track: 19, 23 or 46.
        uint8_t     fat_sectors;       ///< Of each FAT: 9, 11 or 22.
        uint8_t     drive_sectors;     ///< Sectors per track of the drive's own format: 15, 18 or 36.
        uint8_t     slots;             ///< 128-byte sectors a track past cylinder 0 is formatted with.
        uint8_t     gap;               ///< GAP3 of their FORMAT TRACK.
        uint8_t     gap_cylinder0;     ///< GAP3 of cylinder 0's FORMAT TRACK.
        uint8_t     groups;            ///< Track layouts past cylinder 0, which go round from track to track.
        uint8_t     sectors_per_head;  ///< Sectors of a track past cylinder 0 on one head.
        uint8_t     rate;              ///< FLOPPY_RATE_500K, or FLOPPY_RATE_1M_SHORT for the 3.68 MB format.
    } xdf_format;

    /** What a logical sector of an XDF disk, or of an image file of one, is. */
    typedef enum
    {
        XDF_SECTOR,  ///< Part of a sector: read and written there.
        XDF_COPY,    ///< A copy of part of a sector, which another logical sector holds: read there, never written.
        XDF_NONE     ///< No sector: reads as zeros and is never written.
    } xdf_kind;

    /** Where a logical sector is. */
    typedef struct
    {
        xdf_kind kind;
        uint8_t  cylinder;
        uint8_t  head;
        uint8_t  id;         ///< The sector's number: 1 to 8, or from 81h.
        uint8_t  size_code;  ///< 2 for 512 bytes, 3 for 1 KB, 4 for 2 KB, 5 for 4 KB, 6 for 8 KB, 7 for 16 KB.
        uint16_t offset;     ///< Of the logical sector's 512 bytes in the sector.
    } xdf_place;

    /** A sector of a track. */
    typedef struct
    {
        uint8_t id;
        uint8_t size_code;
    } xdf_sector;

    /** The formats in turn, from 0; NULL past the last. */
    const xdf_format *xdf_format_at(size_t index);

    /** The format of an XDF disk's boot sector, logical sector 0, or NULL when it is not one. */
    const xdf_format *xdf_format_of(const uint8_t boot[512]);

    /** Logical sectors of a disk. */
    uint32_t xdf_total(const xdf_format *format);

    /**
     * Where logical sector @p lba is: on the disk when @p image is false, in an image file when it is true. False when
     * @p lba is past the disk.
     */
    bool xdf_locate(const xdf_format *format, uint32_t lba, bool image, xdf_place *place);

    /**
     * The sectors of track @p cylinder, @p head that hold data, to read or write them: cylinder 0's standard ones
     * first. Returns their number.
     */
    size_t xdf_track_sectors(const xdf_format *format, uint8_t cylinder, uint8_t head, xdf_sector *sectors, size_t max);

    /** What a FORMAT TRACK command of a track takes besides its ID fields. */
    typedef struct
    {
        uint8_t size_code;  ///< Of the sectors it writes: 2, or 0 past cylinder 0.
        uint8_t sectors;
        uint8_t gap;
        uint8_t fill;
    } xdf_track_format;

    /**
     * Fills @p ids with the ID fields, 4 bytes each (cylinder, head, sector, size code), that FORMAT TRACK writes on
     * track @p cylinder, @p head, in the order they pass under the head, and @p command with the rest. Past cylinder
     * 0 the track is formatted with small 128-byte sectors, some of whose IDs name the big sectors, which writing
     * them then lays over the small ones after. @p ids holds 4 bytes for each of up to XDF_MAX_SLOTS sectors. Returns
     * the number of sectors.
     */
    size_t xdf_format_track(const xdf_format *format, uint8_t cylinder, uint8_t head, uint8_t *ids,
                            xdf_track_format *command);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_FLOPPY_XDF_H