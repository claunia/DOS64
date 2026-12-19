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
 * @brief BACKUP's and RESTORE's files: CONTROL.nnn, which describes what BACKUP.nnn holds, in MS-DOS's format and in
 * DOS64's (D180).
 */

#ifndef DOS64_BACKUP_FORMAT_H
#define DOS64_BACKUP_FORMAT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define BK_HEADER    139  ///< Bytes of a CONTROL file's header, in both formats.
#define BK_PATH_MAX  512  ///< A directory's path, UTF-8, with its terminator.
#define BK_NAME_MAX  256  ///< A file's long name, UTF-8, with its terminator.
#define BK_SHORT_MAX 13   ///< An 8.3 name with its dot and terminator.

#define BK_LAST_PART 0x01  ///< The file's last part, or its only one.
#define BK_COMPLETE  0x02  ///< The part was backed up whole.

    /** Which program wrote the files. */
    typedef enum
    {
        BK_MSDOS,  ///< MS-DOS 3.3 to 5's BACKUP: 8.3 names, sizes below 4 GiB.
        BK_DOS64,  ///< DOS64's: long names in UTF-8, 64-bit sizes.
    } bk_format;

    /** A CONTROL file's header. */
    typedef struct
    {
        bk_format format;
        uint8_t   sequence;  ///< The diskette's number, from 1.
        bool      last;      ///< The last diskette of the backup.
    } bk_header;

    /** One part of a file, as a CONTROL file describes it: a whole file is its only part. */
    typedef struct
    {
        char     directory[BK_PATH_MAX];  ///< Its directory below the root, "DOCS\\OLD", empty for the root.
        char     name[BK_NAME_MAX];       ///< Its long name, or the short one in MS-DOS's format.
        char     short_name[BK_SHORT_MAX];
        uint8_t  flags;      ///< BK_LAST_PART, BK_COMPLETE.
        uint64_t size;       ///< The whole file's.
        uint32_t part;       ///< From 1.
        uint64_t offset;     ///< Of this part in BACKUP.nnn.
        uint64_t part_size;  ///< Of this part.
        uint16_t attributes;
        uint16_t time;  ///< DOS's, of its last change.
        uint16_t date;
    } bk_file;

    /** Writes a header into @p out. */
    void bk_write_header(uint8_t out[BK_HEADER], bk_format format, uint8_t sequence, bool last);

    /** Reads a header: false when the bytes are not a CONTROL file's of either format. */
    bool bk_read_header(const uint8_t *in, size_t length, bk_header *header);

    /** A CONTROL file being written, in memory: the header, then each directory's block and its files'. */
    typedef struct
    {
        bk_format format;
        uint8_t  *data;
        size_t    length, capacity;
        size_t    directory;  ///< Where the current directory's block is, or 0 when there is none yet.
        uint32_t  entries;    ///< Files written in it.
        char      path[BK_PATH_MAX];
    } bk_control;

    /** Starts a CONTROL file for diskette @p sequence; bk_control_free() frees it. False when memory is short. */
    bool bk_control_start(bk_control *control, bk_format format, uint8_t sequence);

    /**
     * Adds a part of a file: a block for its directory first when it differs from the last one's. False when memory
     * is short, or in MS-DOS's format when a name, a path or a size does not fit it.
     */
    bool bk_control_add(bk_control *control, const bk_file *file);

    /** Ends the file: the last directory's link, and whether it is the backup's last diskette. */
    void bk_control_finish(bk_control *control, bool last);

    void bk_control_free(bk_control *control);

    /**
     * Reads a CONTROL file of either format and calls @p visit for each part of a file it describes, in order: false
     * when the file is damaged. @p visit returns false to stop.
     */
    bool bk_control_read(const uint8_t *in, size_t length, bk_header *header,
                         bool (*visit)(void *context, const bk_file *file), void *context);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_BACKUP_FORMAT_H