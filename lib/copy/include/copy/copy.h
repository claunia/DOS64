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
 * @brief Pieces of XCOPY and REPLACE that do not touch files: dates, paths and exclusion lists.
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

#ifdef __cplusplus
}
#endif

#endif  // DOS64_COPY_COPY_H