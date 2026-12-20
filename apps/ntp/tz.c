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
 * @file tz.c
 * @brief Time zones as POSIX's TZ describes them, and the calendar.
 */

#include "tz.h"

#include <ctype.h>
#include <string.h>

int64_t tz_days(int year, int month, int day)
{
    // Years from March, so that the leap day is the last of the year: eras of 400 years, 146097 days each.
    int64_t y   = (int64_t)year - (month <= 2);
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    int64_t yoe = y - era * 400;
    int64_t doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;

    return era * 146097 + doe - 719468;
}

void tz_date(int64_t days, int *year, int *month, int *day)
{
    days += 719468;

    int64_t era = (days >= 0 ? days : days - 146096) / 146097;
    int64_t doe = days - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int64_t mp  = (5 * doy + 2) / 153;

    *day   = (int)(doy - (153 * mp + 2) / 5 + 1);
    *month = (int)(mp < 10 ? mp + 3 : mp - 9);
    *year  = (int)(yoe + era * 400 + (*month <= 2));
}

static bool leap(int year) { return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0; }

static int month_days(int year, int month)
{
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    return month == 2 && leap(year) ? 29 : days[month - 1];
}

void tz_utc(tz_zone *zone)
{
    memset(zone, 0, sizeof(*zone));
    strcpy(zone->std_name, "UTC");
}

/** A zone's name: three or more letters, or anything but '>' between '<' and '>'. */
static bool parse_name(const char **p, char *out, size_t size)
{
    const char *s = *p;
    size_t      n = 0;

    if(*s == '<')
    {
        for(s++; *s && *s != '>'; s++, n++)
            if(n + 1 < size) out[n] = *s;

        if(*s != '>') return false;

        s++;
    }
    else
        for(; isalpha((unsigned char)*s); s++, n++)
            if(n + 1 < size) out[n] = *s;

    if(n < 3) return false;

    out[n < size ? n : size - 1] = '\0';
    *p                           = s;
    return true;
}

/** [+-]hh[:mm[:ss]] as seconds, hours up to @p max_hours. */
static bool parse_time(const char **p, int32_t *seconds, int max_hours)
{
    const char *s    = *p;
    int         sign = 1;

    if(*s == '+' || *s == '-') sign = *s++ == '-' ? -1 : 1;

    if(!isdigit((unsigned char)*s)) return false;

    int32_t parts[3] = {0, 0, 0};

    for(int i = 0; i < 3; i++)
    {
        if(i && *s != ':') break;
        if(i) s++;
        if(!isdigit((unsigned char)*s)) return false;

        for(int digits = 0; isdigit((unsigned char)*s); s++, digits++)
        {
            if(digits == 3) return false;

            parts[i] = parts[i] * 10 + (*s - '0');
        }
    }

    if(parts[0] > max_hours || parts[1] > 59 || parts[2] > 59) return false;

    *seconds = sign * (parts[0] * 3600 + parts[1] * 60 + parts[2]);
    *p       = s;
    return true;
}

static bool parse_number(const char **p, int *value, int low, int high)
{
    const char *s = *p;
    int         v = 0;

    if(!isdigit((unsigned char)*s)) return false;

    for(; isdigit((unsigned char)*s); s++)
        if((v = v * 10 + (*s - '0')) > high) return false;

    if(v < low) return false;

    *value = v;
    *p     = s;
    return true;
}

/** ,Jn or ,n or ,Mm.w.d, with /time after it, 02:00 when there is none. */
static bool parse_rule(const char **p, tz_rule *rule)
{
    const char *s = *p;
    int         a, b, c;

    if(*s++ != ',') return false;

    memset(rule, 0, sizeof(*rule));

    if(*s == 'J')
    {
        s++;

        if(!parse_number(&s, &a, 1, 365)) return false;

        rule->kind = 'J';
        rule->day  = (int16_t)a;
    }
    else if(*s == 'M')
    {
        s++;

        if(!parse_number(&s, &a, 1, 12) || *s++ != '.' || !parse_number(&s, &b, 1, 5) || *s++ != '.' ||
           !parse_number(&s, &c, 0, 6))
            return false;

        rule->kind  = 'M';
        rule->month = (uint8_t)a;
        rule->week  = (uint8_t)b;
        rule->day   = (int16_t)c;
    }
    else
    {
        if(!parse_number(&s, &a, 0, 365)) return false;

        rule->kind = 'N';
        rule->day  = (int16_t)a;
    }

    rule->time = 7200;

    // POSIX.1-2017 lets the time go from -167 to 167 hours, which zones like America/Godthab need.
    if(*s == '/')
    {
        s++;

        if(!parse_time(&s, &rule->time, 167)) return false;
    }

    *p = s;
    return true;
}

bool tz_parse(const char *text, tz_zone *zone)
{
    const char *s = text;
    int32_t     offset;
    tz_zone     z;

    memset(&z, 0, sizeof(z));
    tz_utc(zone);

    if(!text || !parse_name(&s, z.std_name, sizeof(z.std_name)) || !parse_time(&s, &offset, 24)) return false;

    z.std_offset = -offset;

    if(*s)
    {
        if(!parse_name(&s, z.dst_name, sizeof(z.dst_name))) return false;

        z.has_dst    = true;
        z.dst_offset = z.std_offset + 3600;

        if(*s && *s != ',')
        {
            if(!parse_time(&s, &offset, 24)) return false;

            z.dst_offset = -offset;
        }

        if(*s)
        {
            if(!parse_rule(&s, &z.start) || !parse_rule(&s, &z.end) || *s) return false;
        }
        else
        {
            // No rules: the United States' since 2007, as glibc takes them.
            z.start = (tz_rule){'M', 0, 3, 2, 7200};
            z.end   = (tz_rule){'M', 0, 11, 1, 7200};
        }
    }

    *zone = z;
    return true;
}

/** The day, since 1970, on which @p rule falls in @p year. */
static int64_t rule_day(const tz_rule *rule, int year)
{
    int64_t first = tz_days(year, 1, 1);

    switch(rule->kind)
    {
        case 'J':
            // Days 1 to 365 that never count 29 February: day 60 is always 1 March.
            return first + rule->day - 1 + (leap(year) && rule->day >= 60);
        case 'N':
            return first + rule->day;
        default:
            break;
    }

    // The week th given day of the month, 1970-01-01 having been a Thursday.
    int64_t start   = tz_days(year, rule->month, 1);
    int     weekday = (int)(((start + 4) % 7 + 7) % 7);
    int     day     = 1 + (rule->day - weekday + 7) % 7 + (rule->week - 1) * 7;

    while(day > month_days(year, rule->month)) day -= 7;

    return start + day - 1;
}

bool tz_is_dst(const tz_zone *zone, int64_t utc)
{
    if(!zone->has_dst) return false;

    int     year, month, day;
    int64_t local = utc + zone->std_offset;

    tz_date(local >= 0 ? local / 86400 : (local - 86399) / 86400, &year, &month, &day);

    // Each change happens at the local time in force before it.
    int64_t start = rule_day(&zone->start, year) * 86400 + zone->start.time - zone->std_offset;
    int64_t end   = rule_day(&zone->end, year) * 86400 + zone->end.time - zone->dst_offset;

    // In the south, summer spans the turn of the year.
    return start < end ? utc >= start && utc < end : !(utc >= end && utc < start);
}

int64_t tz_local(const tz_zone *zone, int64_t utc)
{ return utc + (tz_is_dst(zone, utc) ? zone->dst_offset : zone->std_offset); }

int64_t tz_utc_of(const tz_zone *zone, int64_t local)
{
    int64_t as_dst = local - zone->dst_offset, as_std = local - zone->std_offset;

    if(zone->has_dst && tz_is_dst(zone, as_dst) && tz_local(zone, as_dst) == local) return as_dst;

    return as_std;
}