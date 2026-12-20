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
 * @brief Time zones from IANA's database, as zic compiles them to TZif files (RFC 8536), and the calendar (D255).
 *
 * A zone is its transitions, each the UTC second from which a type of local time is in force (its offset from UTC,
 * whether it is summer time, and its abbreviation), and the POSIX TZ string of its footer for the times after the
 * last transition, as CET-1CEST,M3.5.0,M10.5.0/3. Nothing here touches hardware or allocates, so it is unit tested on
 * the host with files zic makes.
 */

#ifndef DOS64_KERNEL_TZ_H
#define DOS64_KERNEL_TZ_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define TZ_TRANSITIONS 1200  ///< Most transitions a zone may have: zic's slim files have a few hundred at most.
#define TZ_TYPES       32
#define TZ_NAME        64

    /** A kind of local time. */
    typedef struct
    {
        int32_t offset;  ///< Seconds east of UTC: local = UTC + offset.
        bool    dst;
        char    abbreviation[8];
    } tz_type;

    /** When summer time starts or ends in a year, as a POSIX TZ string's rule says. */
    typedef struct
    {
        char    kind;   ///< 'J' (day 1 to 365, no 29 February), 'N' (day 0 to 365) or 'M' (month, week, day).
        int16_t day;    ///< J's and N's day; M's day of the week, 0 Sunday.
        uint8_t month;  ///< M's month, 1 to 12.
        uint8_t week;   ///< M's week, 1 to 5, 5 the last.
        int32_t time;   ///< Seconds after midnight, of the local time then in force; may be negative or past 24 h.
    } tz_rule;

    /** A POSIX TZ string. */
    typedef struct
    {
        tz_type standard, summer;
        bool    has_summer;
        tz_rule start, end;
    } tz_posix;

    typedef struct
    {
        char     name[TZ_NAME];  ///< IANA's, as Europe/Madrid; "UTC" for none.
        uint32_t transitions, types;
        int64_t  at[TZ_TRANSITIONS];
        uint8_t  type_of[TZ_TRANSITIONS];
        tz_type  type[TZ_TYPES];
        bool     has_footer;
        tz_posix footer;
        char     footer_text[64];  ///< The footer as written, for the TZ environment variable.
    } tz_zone;

    /** UTC: no transitions, no summer time. */
    void tz_utc(tz_zone *zone);

    /** Reads a POSIX TZ string, as TZif's footer has; false when it is not one. */
    bool tz_parse_posix(const char *text, size_t length, tz_posix *posix);

    /**
     * Reads a TZif file of version 2 or later, named @p name; false, with @p zone UTC, when it is not one or has more
     * transitions or types than a zone may.
     */
    bool tz_load(tz_zone *zone, const char *name, const uint8_t *data, size_t size);

    /** The kind of local time at @p utc, seconds since 1970. */
    tz_type tz_at(const tz_zone *zone, int64_t utc);

    /** The local time at @p utc, both in seconds since 1970. */
    int64_t tz_local(const tz_zone *zone, int64_t utc);

    /**
     * The UTC of local time @p local. In an hour that repeats, as when summer time ends, the first of the two; in an
     * hour that is skipped, as when it starts, as if the time before went on.
     */
    int64_t tz_utc_of(const tz_zone *zone, int64_t local);

    /** As tz_utc_of(), but in an hour that repeats, the second of the two, standard time's again. */
    int64_t tz_utc_of_second(const tz_zone *zone, int64_t local);

    /** Days since 1970-01-01 of a date of the proleptic Gregorian calendar. */
    int64_t tz_days(int year, int month, int day);

    /** The date of @p days since 1970-01-01. */
    void tz_date(int64_t days, int *year, int *month, int *day);

#ifdef __cplusplus
}
#endif

#endif