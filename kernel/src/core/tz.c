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
 * @brief Time zones from IANA's database as TZif files (RFC 8536), POSIX TZ strings, and the calendar (D255).
 */

#include <base/string.h>

#include "core/tz.h"

// ----- The calendar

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

static int64_t floor_div(int64_t a, int64_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

// ----- POSIX TZ strings

typedef struct
{
    const char *at, *end;
} reader;

static bool is_digit(char c) { return c >= '0' && c <= '9'; }

static bool is_alpha(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }

static char peek(const reader *r) { return r->at < r->end ? *r->at : '\0'; }

/** A name: three or more letters, or anything but '>' between '<' and '>'. */
static bool parse_name(reader *r, char *out, size_t size)
{
    size_t n = 0;

    if(peek(r) == '<')
    {
        for(r->at++; peek(r) && peek(r) != '>'; r->at++, n++)
            if(n + 1 < size) out[n] = *r->at;

        if(peek(r) != '>') return false;

        r->at++;
    }
    else
        for(; is_alpha(peek(r)); r->at++, n++)
            if(n + 1 < size) out[n] = *r->at;

    if(n < 3) return false;

    out[n < size ? n : size - 1] = '\0';
    return true;
}

/** [+-]hh[:mm[:ss]] as seconds, hours up to @p max_hours. */
static bool parse_time(reader *r, int32_t *seconds, int max_hours)
{
    int sign = 1;

    if(peek(r) == '+' || peek(r) == '-') sign = *r->at++ == '-' ? -1 : 1;

    int32_t parts[3] = {0, 0, 0};

    for(int i = 0; i < 3; i++)
    {
        if(i && peek(r) != ':') break;
        if(i) r->at++;
        if(!is_digit(peek(r))) return false;

        for(int digits = 0; is_digit(peek(r)); r->at++, digits++)
        {
            if(digits == 3) return false;

            parts[i] = parts[i] * 10 + (*r->at - '0');
        }
    }

    if(parts[0] > max_hours || parts[1] > 59 || parts[2] > 59) return false;

    *seconds = sign * (parts[0] * 3600 + parts[1] * 60 + parts[2]);
    return true;
}

static bool parse_number(reader *r, int *value, int low, int high)
{
    int v = 0;

    if(!is_digit(peek(r))) return false;

    for(; is_digit(peek(r)); r->at++)
        if((v = v * 10 + (*r->at - '0')) > high) return false;

    if(v < low) return false;

    *value = v;
    return true;
}

/** ,Jn or ,n or ,Mm.w.d, with /time after it, 02:00 when there is none. */
static bool parse_rule(reader *r, tz_rule *rule)
{
    int a, b, c;

    if(peek(r) != ',') return false;

    r->at++;
    base_memset(rule, 0, sizeof(*rule));

    if(peek(r) == 'J')
    {
        r->at++;

        if(!parse_number(r, &a, 1, 365)) return false;

        rule->kind = 'J';
        rule->day  = (int16_t)a;
    }
    else if(peek(r) == 'M')
    {
        r->at++;

        if(!parse_number(r, &a, 1, 12) || peek(r) != '.') return false;

        r->at++;

        if(!parse_number(r, &b, 1, 5) || peek(r) != '.') return false;

        r->at++;

        if(!parse_number(r, &c, 0, 6)) return false;

        rule->kind  = 'M';
        rule->month = (uint8_t)a;
        rule->week  = (uint8_t)b;
        rule->day   = (int16_t)c;
    }
    else
    {
        if(!parse_number(r, &a, 0, 365)) return false;

        rule->kind = 'N';
        rule->day  = (int16_t)a;
    }

    rule->time = 7200;

    // POSIX.1-2017 lets the time go from -167 to 167 hours, which zic writes for some zones.
    if(peek(r) == '/')
    {
        r->at++;

        if(!parse_time(r, &rule->time, 167)) return false;
    }

    return true;
}

bool tz_parse_posix(const char *text, size_t length, tz_posix *posix)
{
    reader   r = {text, text + length};
    int32_t  offset;
    tz_posix p;

    base_memset(&p, 0, sizeof(p));

    if(!parse_name(&r, p.standard.abbreviation, sizeof(p.standard.abbreviation)) || !parse_time(&r, &offset, 24))
        return false;

    p.standard.offset = -offset;

    if(peek(&r))
    {
        if(!parse_name(&r, p.summer.abbreviation, sizeof(p.summer.abbreviation))) return false;

        p.has_summer    = true;
        p.summer.dst    = true;
        p.summer.offset = p.standard.offset + 3600;

        if(peek(&r) && peek(&r) != ',')
        {
            if(!parse_time(&r, &offset, 24)) return false;

            p.summer.offset = -offset;
        }

        // TZif's footers always give the rules; without them, the United States' since 2007, as glibc takes them.
        if(peek(&r))
        {
            if(!parse_rule(&r, &p.start) || !parse_rule(&r, &p.end) || peek(&r)) return false;
        }
        else
        {
            p.start = (tz_rule){'M', 0, 3, 2, 7200};
            p.end   = (tz_rule){'M', 0, 11, 1, 7200};
        }
    }

    *posix = p;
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

static tz_type posix_at(const tz_posix *p, int64_t utc)
{
    if(!p->has_summer) return p->standard;

    int year, month, day;

    tz_date(floor_div(utc + p->standard.offset, 86400), &year, &month, &day);

    // Each change happens at the local time in force before it.
    int64_t start = rule_day(&p->start, year) * 86400 + p->start.time - p->standard.offset;
    int64_t end   = rule_day(&p->end, year) * 86400 + p->end.time - p->summer.offset;

    // In the south, summer spans the turn of the year.
    bool summer = start < end ? utc >= start && utc < end : !(utc >= end && utc < start);

    return summer ? p->summer : p->standard;
}

// ----- TZif files

void tz_utc(tz_zone *zone)
{
    base_memset(zone, 0, sizeof(*zone));
    base_strlcpy(zone->name, "UTC", sizeof(zone->name));
    zone->types = 1;
    base_strlcpy(zone->type[0].abbreviation, "UTC", sizeof(zone->type[0].abbreviation));
}

static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | p[2] << 8 | p[3]; }

static int64_t get64(const uint8_t *p) { return (int64_t)((uint64_t)get32(p) << 32 | get32(p + 4)); }

typedef struct
{
    uint32_t isutcnt, isstdcnt, leapcnt, timecnt, typecnt, charcnt;
} header;

/** A header at @p p: "TZif", its version, and the counts; false when it is not one. */
static bool read_header(const uint8_t *p, size_t left, header *h, char *version)
{
    if(left < 44 || base_memcmp(p, "TZif", 4)) return false;

    *version    = (char)p[4];
    h->isutcnt  = get32(p + 20);
    h->isstdcnt = get32(p + 24);
    h->leapcnt  = get32(p + 28);
    h->timecnt  = get32(p + 32);
    h->typecnt  = get32(p + 36);
    h->charcnt  = get32(p + 40);
    return true;
}

static uint64_t data_size(const header *h, unsigned time_size)
{
    return (uint64_t)h->timecnt * time_size + h->timecnt + (uint64_t)h->typecnt * 6 + h->charcnt +
           (uint64_t)h->leapcnt * (time_size + 4) + h->isstdcnt + h->isutcnt;
}

bool tz_load(tz_zone *zone, const char *name, const uint8_t *data, size_t size)
{
    header h;
    char   version;

    tz_utc(zone);

    // Version 1's data, with 32-bit times, comes first; version 2's after it is what is read.
    if(!read_header(data, size, &h, &version) || version < '2') return false;

    uint64_t skip = 44 + data_size(&h, 4);

    if(skip > size || !read_header(data + skip, size - skip, &h, &version) || version < '2') return false;

    const uint8_t *p    = data + skip + 44;
    uint64_t       body = data_size(&h, 8);

    if(body > size - skip - 44 || h.timecnt > TZ_TRANSITIONS || !h.typecnt || h.typecnt > TZ_TYPES || !h.charcnt)
        return false;

    tz_zone z;

    base_memset(&z, 0, sizeof(z));
    z.transitions = h.timecnt;
    z.types       = h.typecnt;

    for(uint32_t i = 0; i < h.timecnt; i++) z.at[i] = get64(p + (size_t)i * 8);

    p += (size_t)h.timecnt * 8;

    for(uint32_t i = 0; i < h.timecnt; i++)
    {
        if(p[i] >= h.typecnt) return false;

        z.type_of[i] = p[i];
    }

    p += h.timecnt;

    const uint8_t *chars = p + (size_t)h.typecnt * 6;

    for(uint32_t i = 0; i < h.typecnt; i++, p += 6)
    {
        uint8_t at = p[5];

        if(at >= h.charcnt) return false;

        z.type[i].offset = (int32_t)get32(p);
        z.type[i].dst    = p[4] != 0;

        size_t n = 0;

        while(at + n < h.charcnt && chars[at + n] && n + 1 < sizeof(z.type[i].abbreviation))
        {
            z.type[i].abbreviation[n] = (char)chars[at + n];
            n++;
        }
    }

    // The footer: "\n", the POSIX string for the times after the last transition, "\n". An empty one says nothing.
    const uint8_t *footer = data + skip + 44 + body;
    size_t         left   = size - (size_t)(footer - data);

    if(left >= 2 && footer[0] == '\n')
    {
        size_t n = 1;

        while(n < left && footer[n] != '\n') n++;

        if(n == left) return false;

        if(n > 1)
        {
            if(!tz_parse_posix((const char *)footer + 1, n - 1, &z.footer)) return false;

            z.has_footer = true;

            if(n - 1 < sizeof(z.footer_text)) base_memcpy(z.footer_text, footer + 1, n - 1);
        }
    }

    for(uint32_t i = 1; i < z.transitions; i++)
        if(z.at[i] <= z.at[i - 1]) return false;

    base_strlcpy(z.name, name, sizeof(z.name));
    *zone = z;
    return true;
}

tz_type tz_at(const tz_zone *zone, int64_t utc)
{
    // Past the last transition, the footer's rules; with none, the last type.
    if(!zone->transitions || utc >= zone->at[zone->transitions - 1])
    {
        if(zone->has_footer) return posix_at(&zone->footer, utc);

        return zone->transitions ? zone->type[zone->type_of[zone->transitions - 1]] : zone->type[0];
    }

    // Before the first, the first type, which RFC 8536 makes the zone's local time then.
    if(utc < zone->at[0]) return zone->type[0];

    uint32_t low = 0, high = zone->transitions - 1;

    // The last transition at or before utc.
    while(low < high)
    {
        uint32_t middle = (low + high + 1) / 2;

        if(zone->at[middle] <= utc)
            low = middle;
        else
            high = middle - 1;
    }

    return zone->type[zone->type_of[low]];
}

int64_t tz_local(const tz_zone *zone, int64_t utc) { return utc + tz_at(zone, utc).offset; }

/** The UTC of local time @p local: in an hour that repeats, the first of the two, or the second when @p second. */
static int64_t utc_of(const tz_zone *zone, int64_t local, bool second)
{
    // The offsets in force a day and more before and after: a local time is one of them, or both, or neither.
    int32_t before = tz_at(zone, local - 30 * 3600).offset, after = tz_at(zone, local + 30 * 3600).offset;
    int64_t a = local - before, b = local - after;
    bool    a_right = tz_at(zone, a).offset == before, b_right = tz_at(zone, b).offset == after;

    if(a_right && b_right) return (a < b) != second ? a : b;
    if(b_right) return b;

    return a;
}

int64_t tz_utc_of(const tz_zone *zone, int64_t local) { return utc_of(zone, local, false); }

int64_t tz_utc_of_second(const tz_zone *zone, int64_t local) { return utc_of(zone, local, true); }