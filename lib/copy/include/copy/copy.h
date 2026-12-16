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
 * @file copy.h
 * @brief Pieces of XCOPY and REPLACE that do not touch files: dates, paths, exclusion lists and restart records.
 */

#ifndef DOS64_COPY_COPY_H
#define DOS64_COPY_COPY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** A local date and time, laid out as DOS64's dos64_time. */
    typedef struct
    {
        uint16_t year;
        uint8_t  month;
        uint8_t  day;
        uint8_t  hour;
        uint8_t  minute;
        uint8_t  second;
        uint8_t  hundredths;
    } copy_time;

    /** Negative, zero or positive as @p a is before, at or after @p b. */
    int copy_compare_times(const copy_time *a, const copy_time *b);

    /**
     * Reads a date such as XCOPY's /D: takes, month, day and year apart by -, / or .; a year of two digits is 19xx
     * from 80 and 20xx below. The time is midnight. False when it is not a date there is.
     */
    bool copy_parse_date(const char *text, copy_time *date);

    /** Whether @p path is @p directory or below it, without regard to the case of ASCII letters. */
    bool copy_path_inside(const char *directory, const char *path);

    /**
     * Joins @p directory and @p name with a backslash, unless the directory is empty or already ends with one or
     * with a drive's colon. False when it does not fit @p size bytes.
     */
    bool copy_join(const char *directory, const char *name, char *out, size_t size);

    /**
     * Makes @p path absolute ("C:\\DIR\\NAME") without asking the file system: a path without a drive is on
     * @p cwd's drive, one without a leading backslash is below @p cwd, the current directory of its drive ("C:\\" or
     * "C:\\DIR"), and . and .. are taken out. False when it does not fit @p size bytes or .. goes above the root.
     */
    bool copy_absolute(const char *path, const char *cwd, char *out, size_t size);

    /** The name part of @p path: what follows its last backslash, or its drive's colon. */
    const char *copy_name_part(const char *path);

    /**
     * XCOPY's /EXCLUDE: whether any of the @p count strings in @p strings appears in @p path, without regard to the
     * case of ASCII letters. Empty strings exclude nothing.
     */
    bool copy_excluded(const char *const *strings, size_t count, const char *path);

    /** The longest source path a restart record holds, in bytes. */
#define COPY_RESTART_PATH 1024

    /** The most bytes a restart record takes on disk. */
#define COPY_RESTART_BYTES (44 + COPY_RESTART_PATH)

    /**
     * XCOPY /Z's restart record (decision D049): which source a partial copy comes from, and how many of its bytes
     * the copy is known to hold.
     */
    typedef struct
    {
        uint64_t  size;                       ///< The source's size.
        copy_time modified;                   ///< The source's last change.
        uint64_t  done;                       ///< The bytes of the copy that are on the disk.
        char      source[COPY_RESTART_PATH];  ///< The source's absolute path.
    } copy_restart;

    /** Lays @p record out for the disk; returns its bytes, or 0 when it does not fit @p size. */
    size_t copy_restart_encode(const copy_restart *record, uint8_t *out, size_t size);

    /** Reads a record laid out by copy_restart_encode(); false when it is not one, or is torn. */
    bool copy_restart_decode(const uint8_t *in, size_t size, copy_restart *record);

    /**
     * Where a copy of the source @p now describes resumes, given the record @p saved found beside its partial copy
     * of @p target_size bytes: the bytes saved holds, or 0 to start again when the source is another, has changed,
     * or the copy is shorter than the record says.
     */
    uint64_t copy_restart_resume(const copy_restart *saved, const copy_restart *now, uint64_t target_size);

    /** The name of the restart record of the copy @p target: the copy's name followed by ".$XZ". */
    bool copy_restart_name(const char *target, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_COPY_COPY_H