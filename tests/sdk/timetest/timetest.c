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
 * @file timetest.c
 * @brief TIMETEST.EXE: checks the C library's time against DOS64's clock and zone (D257).
 *
 * time() is UTC, as DOS64_SYS_GET_UTC gives it; localtime() of it is DOS64's local time, gmtime() is that less the
 * zone's offset, and mktime() gives localtime()'s fields back. With TZ=Europe/Madrid, fixed times around both changes
 * of 2026 are checked too: summer and winter, the hour that repeats and the hour that is skipped. Each check that
 * fails is said; it ends with "TIMETEST: passed" or "TIMETEST: FAILED", and exit code 0 or 1.
 */

#include <dos64/dos64.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static int failures;

static void check(int ok, const char *what)
{
    if(ok) return;

    printf("TIMETEST: %s\n", what);
    failures++;
}

/** A tm of local time, as mktime() takes it. */
static struct tm local(int year, int month, int day, int hour, int minute, int dst)
{
    struct tm t = {0};

    t.tm_year  = year - 1900;
    t.tm_mon   = month - 1;
    t.tm_mday  = day;
    t.tm_hour  = hour;
    t.tm_min   = minute;
    t.tm_isdst = dst;
    return t;
}

/** Seconds since 1970 of a UTC date and time. */
static time_t utc(int year, int month, int day, int hour, int minute)
{
    int64_t y = year - (month <= 2), era = y / 400, yoe = y - era * 400;
    int64_t doy  = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    int64_t days = era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;

    return (time_t)(days * 86400 + hour * 3600 + minute * 60);
}

/** The fixed times of Europe/Madrid in 2026: summer time from 29 March 01:00 UTC to 25 October 01:00 UTC. */
static void madrid(void)
{
    time_t     t = utc(2026, 7, 1, 12, 0);
    struct tm *l = localtime(&t);

    check(l && l->tm_hour == 14 && l->tm_isdst == 1, "1 July 12:00 UTC is not 14:00 summer time");

    t = utc(2026, 1, 1, 12, 0);
    l = localtime(&t);
    check(l && l->tm_hour == 13 && l->tm_isdst == 0, "1 January 12:00 UTC is not 13:00 winter time");

    struct tm m = local(2026, 10, 25, 2, 30, -1);

    check(mktime(&m) == utc(2026, 10, 25, 0, 30) && m.tm_isdst == 1, "25 October 02:30 is not first 00:30 UTC");

    m = local(2026, 10, 25, 2, 30, 0);
    check(mktime(&m) == utc(2026, 10, 25, 1, 30) && m.tm_isdst == 0, "25 October 02:30 winter is not 01:30 UTC");

    m = local(2026, 3, 29, 2, 30, -1);
    check(mktime(&m) == utc(2026, 3, 29, 1, 30) && m.tm_hour == 3 && m.tm_isdst == 1,
          "29 March 02:30, skipped, is not 01:30 UTC, 03:30 summer time");

    m = local(2026, 7, 1, 14, 0, 0);
    check(mktime(&m) == utc(2026, 7, 1, 12, 0) && m.tm_isdst == 1, "1 July 14:00 with tm_isdst 0 is not 12:00 UTC");
}

int main(void)
{
    dos64_time_zone zone = {.size = sizeof(zone)};
    dos64_time      clock;

    dos64_time_zone_info(&zone);

    time_t now = time(NULL);

    dos64_get_time(&clock);

    int64_t utc_now = dos64_get_utc() / 1000000;

    printf("TIMETEST: zone %s, %s, offset %d\n", zone.name, zone.abbreviation, (int)zone.offset);
    check(now <= utc_now && utc_now - now <= 2, "time() is not DOS64's UTC");

    struct tm *l    = localtime(&now);
    int        at_l = l->tm_hour * 3600 + l->tm_min * 60 + l->tm_sec,
               at_c = clock.hour * 3600 + clock.minute * 60 + clock.second;

    check(l->tm_year + 1900 == clock.year && l->tm_mon + 1 == clock.month && l->tm_mday == clock.day &&
              at_c - at_l >= 0 && at_c - at_l <= 2,
          "localtime() is not DOS64's local time");
    check(l->tm_isdst == zone.summer, "localtime()'s tm_isdst is not the zone's");

    struct tm copy = *l;

    check(mktime(&copy) == now, "mktime() does not give localtime() back");

    struct tm *g  = gmtime(&now);
    int        dg = (g->tm_hour * 3600 + g->tm_min * 60 + zone.offset + 86400) % 86400;

    check(dg == (copy.tm_hour * 3600 + copy.tm_min * 60) % 86400, "gmtime() is not local time less the offset");

    if(!strcmp(zone.name, "Europe/Madrid")) madrid();

    puts(failures ? "TIMETEST: FAILED" : "TIMETEST: passed");
    return failures ? 1 : 0;
}