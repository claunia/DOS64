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
 * @file undelete.h
 * @brief Delete protection's files (D198): the Delete Tracker's \PCTRACKR.DEL and the Delete Sentry's
 * \SENTRY\CONTROL.FIL, which the kernel writes as files are deleted and UNDELETE reads, and the choices both make.
 *
 * Both files are a header of UNDELETE_HEADER bytes, then records of UNDELETE_RECORD bytes, each with a CRC-32. The
 * Tracker's is a ring of a fixed number of records, the oldest written over; the Sentry's grows, a record for each
 * file kept in \SENTRY, cleared when the file is purged or put back. Numbers are little-endian.
 */

#ifndef DOS64_UNDELETE_UNDELETE_H
#define DOS64_UNDELETE_UNDELETE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <fs/fs.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define UNDELETE_HEADER  512   ///< Bytes of a file's header.
#define UNDELETE_RECORD  1024  ///< Bytes of a record.
#define UNDELETE_EXTENTS 28    ///< Runs of a deleted file's sectors a Tracker record keeps.
#define UNDELETE_PATH    508   ///< Bytes of a path, with its terminator.
#define UNDELETE_KEPT    32    ///< Bytes of a file's name in \SENTRY, with its terminator.

    /** Which file. */
    enum
    {
        UNDELETE_TRACKER = 1,
        UNDELETE_SENTRY  = 2,
    };

    typedef struct
    {
        uint32_t kind;      ///< UNDELETE_TRACKER or UNDELETE_SENTRY.
        uint32_t capacity;  ///< Records the file holds: the Tracker's ring; the Sentry's records so far.
        uint32_t next;      ///< The Tracker's record to write next.
        uint32_t serial;    ///< The Sentry's next name number.
    } undelete_header;

    /** A deleted file. */
    typedef struct
    {
        fs_time   deleted;
        uint64_t  size;
        uint8_t   attributes;
        char      path[UNDELETE_PATH];  ///< From the root, such as "\DIR\NAME.TXT", UTF-8.
        uint32_t  extent_count;         ///< Tracker: the runs of its sectors, in the file's order.
        bool      more;                 ///< Tracker: it had more runs than a record keeps.
        fs_extent extents[UNDELETE_EXTENTS];
        char      kept[UNDELETE_KEPT];  ///< Sentry: its name in \SENTRY.
    } undelete_record;

    void undelete_header_write(uint8_t out[UNDELETE_HEADER], const undelete_header *header);

    /** False when the bytes are no header, or not of @p kind. */
    bool undelete_header_read(const uint8_t in[UNDELETE_HEADER], uint32_t kind, undelete_header *header);

    /** Where record @p index starts in its file. */
    uint64_t undelete_record_offset(uint32_t index);

    void undelete_record_write(uint8_t out[UNDELETE_RECORD], const undelete_record *record);

    /** An empty record, as a purged or put back file leaves. */
    void undelete_record_clear(uint8_t out[UNDELETE_RECORD]);

    /** False when the record is empty, or damaged. */
    bool undelete_record_read(const uint8_t in[UNDELETE_RECORD], undelete_record *record);

    /**
     * Whether a file is protected by @p patterns: names separated by spaces, with wildcards, of which the file must
     * match one without a minus and none with one, as "*.* -*.TMP" protects every file but the .TMP ones.
     */
    bool undelete_wanted(const char *patterns, const char *name);

    /** The Tracker's records for a volume of @p bytes, as MS-DOS's sizes: 25 for a 360K diskette to 303 past 32M. */
    uint32_t undelete_tracker_entries(uint64_t bytes);

    /** Days from 1980-01-01 to @p time's date, to tell how old a file is. */
    int64_t undelete_day(const fs_time *time);

    /**
     * Which of @p count Sentry records, @p used saying which hold a file, to purge: those older than @p days at @p now,
     * then the oldest until the rest take at most @p limit bytes. Returns how many it marked in @p purge.
     */
    size_t undelete_choose_purge(const undelete_record *records, const bool *used, size_t count, const fs_time *now,
                                 uint32_t days, uint64_t limit, bool *purge);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_UNDELETE_UNDELETE_H