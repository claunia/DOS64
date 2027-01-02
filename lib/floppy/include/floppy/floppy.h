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
 * @file floppy.h
 * @brief Floppy disk formats: which drive takes which, how they are recorded, and FORMAT's choice of one.
 *
 * The table holds every format DOS used on PC floppies, from 160 KiB to 2.88 MiB, and Microsoft's 1.68 MiB DMF. The
 * floppy controller driver uses it to program the controller for a format and to find what a disk holds; FORMAT uses
 * it to turn its switches into a format the drive can write. Nothing here touches hardware.
 */

#ifndef DOS64_FLOPPY_FLOPPY_H
#define DOS64_FLOPPY_FLOPPY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Drive types, numbered as CMOS register 10h has them: drive 0 in its high nibble, drive 1 in its low one. */
    typedef enum
    {
        FLOPPY_DRIVE_NONE  = 0,
        FLOPPY_DRIVE_360K  = 1,  ///< 5.25", 40 tracks, double density.
        FLOPPY_DRIVE_1200K = 2,  ///< 5.25", 80 tracks, high density.
        FLOPPY_DRIVE_720K  = 3,  ///< 3.5", double density.
        FLOPPY_DRIVE_1440K = 4,  ///< 3.5", high density.
        FLOPPY_DRIVE_2880K = 5   ///< 3.5", extra-high density.
    } floppy_drive;

/// Data rates, as the controller's configuration control register takes them.
#define FLOPPY_RATE_500K     0
#define FLOPPY_RATE_300K     1
#define FLOPPY_RATE_250K     2
#define FLOPPY_RATE_1M       3
/// 1 Mbit/s recorded with high density's 22-byte GAP2, not extra-high density's 41: what XDF's 3.68M disks are (D596).
#define FLOPPY_RATE_1M_SHORT 4

    /** A format of a whole disk. */
    typedef struct
    {
        uint16_t kib;  ///< Its size, the name FORMAT /F gives it: 160 to 2880.
        uint8_t  cylinders;
        uint8_t  heads;
        uint8_t  sectors;     ///< Per track, of 512 bytes.
        uint8_t  media;       ///< The FAT media descriptor byte.
        uint8_t  interleave;  ///< 1, or 2 for DMF.
        bool     dmf;         ///< Microsoft's Distribution Media Format, which only programs and DOS read.
    } floppy_format;

    /** How a drive reads and writes a format. */
    typedef struct
    {
        const floppy_format *format;
        uint8_t              rate;         ///< FLOPPY_RATE_*.
        bool                 double_step;  ///< 40-track media in an 80-track drive: two steps a cylinder.
        uint8_t              gap_rw;       ///< GAP3 for reading and writing.
        uint8_t              gap_format;   ///< GAP3 for formatting.
    } floppy_mode;

    /** The formats, smallest first. */
    const floppy_format *floppy_formats(size_t *count);

    /** The format of @p kib KiB, or NULL. */
    const floppy_format *floppy_format_find(uint16_t kib);

    /** The format with these tracks, heads and sectors, or NULL. */
    const floppy_format *floppy_format_shaped(uint8_t cylinders, uint8_t heads, uint8_t sectors);

    /** Total sectors of a format. */
    uint32_t floppy_format_sectors(const floppy_format *format);

    /** The drive's own capacity in KiB (360 to 2880), or 0 for none or an unknown type. */
    uint16_t floppy_drive_kib(floppy_drive drive);

    /** A name for the drive type, such as "3.5\" 1.44M". */
    const char *floppy_drive_name(floppy_drive drive);

    /** How @p drive reads @p format; false when it cannot. */
    bool floppy_mode_for(floppy_drive drive, const floppy_format *format, floppy_mode *mode);

    /**
     * The formats @p drive reads, largest first, and the number of them. The drive's own format comes first, so it is
     * the one probed first and FORMAT's default.
     */
    size_t floppy_drive_formats(floppy_drive drive, const floppy_format **out, size_t max);

    /** The format @p drive reads at @p rate with these sectors per track and heads, or NULL. */
    const floppy_format *floppy_match(floppy_drive drive, uint8_t rate, uint8_t sectors, uint8_t heads);

    /** The cylinder, head and sector (from 1) of sector @p lba of a disk in @p format. */
    void floppy_chs(const floppy_format *format, uint32_t lba, uint8_t *cylinder, uint8_t *head, uint8_t *sector);

    /**
     * Fills @p ids with the ID fields a FORMAT TRACK command writes for track @p cylinder, @p head: cylinder, head,
     * sector and size code (2 for 512 bytes) for each sector, in the order they pass under the head, interleaved as
     * the format asks. @p ids holds 4 bytes a sector. Returns the number of sectors.
     */
    size_t floppy_track_ids(const floppy_format *format, uint8_t cylinder, uint8_t head, uint8_t *ids);

    /** Parses a size as FORMAT /F takes it: 160, 360K, 720KB, 1.2, 1.44M, 1440, 2.88MB and so on. 0 if unknown. */
    uint16_t floppy_parse_size(const char *text);

    /** What FORMAT's switches ask for. Zeros ask for nothing. */
    typedef struct
    {
        uint16_t kib;       ///< /F:size
        uint16_t tracks;    ///< /T:tracks
        uint16_t sectors;   ///< /N:sectors
        bool     one_side;  ///< /1
        bool     four;      ///< /4: a 360K disk in a 1.2M drive.
        bool     eight;     ///< /8: eight sectors a track.
    } floppy_request;

    typedef enum
    {
        FLOPPY_CHOICE_OK = 0,
        FLOPPY_CHOICE_INCOMPATIBLE,  ///< The switches contradict each other.
        FLOPPY_CHOICE_UNKNOWN,       ///< No format has that size or shape.
        FLOPPY_CHOICE_UNSUPPORTED    ///< The drive cannot write that format.
    } floppy_choice;

    /**
     * The format FORMAT writes on @p drive for its switches: /F's size; /T and /N, which go together; /1, /4 and /8,
     * which ask for a 40-track disk of one or two sides and 8 or 9 sectors; and the drive's own format otherwise.
     */
    floppy_choice floppy_choose(floppy_drive drive, const floppy_request *request, const floppy_format **format);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_FLOPPY_FLOPPY_H