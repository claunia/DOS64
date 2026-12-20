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
 * @file tz.h
 * @brief Time zones as POSIX's TZ describes them, such as CET-1CEST,M3.5.0,M10.5.0/3, and the calendar.
 *
 * DOS keeps local time; NTP gives UTC. A zone is a standard offset, and maybe a daylight saving one with the rules of
 * when it starts and ends. Nothing here calls DOS64, so it is unit tested on the host.
 */

#ifndef NTP_TZ_H
#define NTP_TZ_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** When daylight saving time starts or ends in a year. */
    typedef struct
    {
        char    kind;   ///< 'J' (day 1 to 365, no 29 February), 'N' (day 0 to 365) or 'M' (month, week, day).
        int16_t day;    ///< J's and N's day; M's day of the week, 0 Sunday.
        uint8_t month;  ///< M's month, 1 to 12.
        uint8_t week;   ///< M's week, 1 to 5, 5 the last.
        int32_t time;   ///< Seconds after midnight, of the local time then in force; may be negative or past 24 h.
    } tz_rule;

    typedef struct
    {
        char    std_name[16], dst_name[16];
        int32_t std_offset;  ///< Seconds east of UTC: local = UTC + offset. POSIX writes them west, the sign turned.
        int32_t dst_offset;
        bool    has_dst;
        tz_rule start, end;
    } tz_zone;

    /** UTC, the zone without TZ. */
    void tz_utc(tz_zone *zone);

    /** Reads a POSIX TZ string; false, with @p zone UTC, when it is not one. */
    bool tz_parse(const char *text, tz_zone *zone);

    /** Whether daylight saving time is in force at @p utc, in seconds since 1970. */
    bool tz_is_dst(const tz_zone *zone, int64_t utc);

    /** The local time at @p utc, both in seconds since 1970. */
    int64_t tz_local(const tz_zone *zone, int64_t utc);

    /**
     * The UTC of local time @p local. In the hour that repeats when daylight saving time ends, the first of the two;
     * in the hour that is skipped when it starts, as if standard time went on.
     */
    int64_t tz_utc_of(const tz_zone *zone, int64_t local);

    /** Days since 1970-01-01 of a date of the proleptic Gregorian calendar. */
    int64_t tz_days(int year, int month, int day);

    /** The date of @p days since 1970-01-01. */
    void tz_date(int64_t days, int *year, int *month, int *day);

#ifdef __cplusplus
}
#endif

#endif