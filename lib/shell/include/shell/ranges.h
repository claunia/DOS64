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
 * @file ranges.h
 * @brief 4DOS file ranges: /[s...] sizes, /[d...] dates, /[t...] times and /[!...] names left out.
 *
 * Sizes take k (thousands), K (kibibytes), m and M, and a second size may be +n from the first. Dates are dates or
 * offsets in days from today, with @time after them; a second date or offset counts from the first, and the second
 * defaults to now. Times are of the day, with a or p, or offsets in minutes. Reversed ranges are put right. d and t may
 * be followed by a, c or w: the access, creation or write stamp, write being the default.
 */

#ifndef DOS64_SHELL_RANGES_H
#define DOS64_SHELL_RANGES_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SHELL_RANGE_EXCLUDED 16

    /** A date and time stamp. */
    typedef struct
    {
        int year, month, day, hour, minute, second;
    } shell_stamp;

    typedef struct
    {
        bool               has_size, has_date, has_time;
        unsigned long long size_low, size_high;
        long long          date_low, date_high;     ///< Seconds since 1970.
        int                time_low, time_high;     ///< Minutes of the day.
        char               date_stamp, time_stamp;  ///< 'w', 'a' or 'c'.
        char               excluded[SHELL_RANGE_EXCLUDED][64];
        int                excluded_count;
    } shell_ranges;

    /** The times of a file, as the ranges look at them. */
    typedef struct
    {
        const char        *name, *short_name;
        unsigned long long size;
        shell_stamp        written, accessed, created;
    } shell_range_file;

    /**
     * Reads the range at the start of @p text, /[ and on to its ], into @p ranges, which may hold others already.
     * @p now is the date and time offsets count from. False when it is not a valid range; @p used gets its length.
     */
    bool shell_range_parse(const char *text, const shell_stamp *now, shell_ranges *ranges, size_t *used);

    /** Whether a file is in every range in @p ranges. */
    bool shell_range_match(const shell_ranges *ranges, const shell_range_file *file);

    /** Seconds since 1970 of a stamp. */
    long long shell_stamp_seconds(const shell_stamp *stamp);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SHELL_RANGES_H