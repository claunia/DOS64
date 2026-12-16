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
 * @file ranges.c
 * @brief 4DOS file ranges: /[s...] sizes, /[d...] dates, /[t...] times and /[!...] names left out.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <shell/functions.h>
#include <shell/ranges.h>
#include <shell/select.h>

long long shell_stamp_seconds(const shell_stamp *s)
{ return ((shell_days(s->year, s->month, s->day) * 24 + s->hour) * 60 + s->minute) * 60 + s->second; }

static const char *skip_blanks(const char *p)
{
    while(*p == ' ' || *p == '\t') p++;

    return p;
}

/** A size with k, K, m or M after it; false when there is none. */
static bool size_value(const char **p, unsigned long long *size)
{
    char *end;

    *size = strtoull(*p, &end, 10);

    if(end == *p) return false;

    switch(*end)
    {
        case 'k':
            *size *= 1000;
            end++;
            break;
        case 'K':
            *size *= 1024;
            end++;
            break;
        case 'm':
            *size *= 1000000;
            end++;
            break;
        case 'M':
            *size *= 1024 * 1024;
            end++;
            break;
        default:
            break;
    }

    *p = end;
    return true;
}

/** A time of the day, hh:mm[:ss] with a or p, in seconds; false when there is none. */
static bool time_value(const char **p, int *seconds)
{
    char *end;
    long  hour = strtol(*p, &end, 10), minute = 0, second = 0;

    if(end == *p || *end != ':') return false;

    minute = strtol(end + 1, &end, 10);

    if(*end == ':') second = strtol(end + 1, &end, 10);

    if(tolower((unsigned char)*end) == 'p')
    {
        if(hour < 12) hour += 12;

        end++;
    }
    else if(tolower((unsigned char)*end) == 'a')
    {
        if(hour == 12) hour = 0;

        end++;
    }

    if(hour > 23 || minute > 59 || second > 59) return false;

    *seconds = (int)(hour * 3600 + minute * 60 + second);
    *p       = end;
    return true;
}

/** The text up to the next comma or ], in @p out. */
static void part(const char **p, char *out, size_t size)
{
    size_t n = strcspn(*p, ",]");

    if(n >= size) n = size - 1;

    memcpy(out, *p, n);
    out[n] = '\0';
    *p += n;
}

/** A date range's end: a date or an offset in days, then @time. @p base is where offsets count from. */
static bool date_end(const char *text, long long base_day, int default_seconds, long long *out)
{
    long long   day;
    int         year, month, d, seconds = default_seconds;
    char        date[64];
    const char *at = strchr(text, '@');

    snprintf(date, sizeof(date), "%.*s", (int)(at ? at - text : (long)strlen(text)), text);

    if(date[0] == '+' || date[0] == '-')
        day = base_day + strtoll(date, NULL, 10);
    else if(date[0] && shell_parse_date(date, &year, &month, &d))
        day = shell_days(year, month, d);
    else if(!date[0])
        day = base_day;
    else
        return false;

    if(at)
    {
        const char *t = at + 1;

        if(!time_value(&t, &seconds) || *t) return false;
    }

    *out = day * 86400 + seconds;
    return true;
}

bool shell_range_parse(const char *text, const shell_stamp *now, shell_ranges *r, size_t *used)
{
    if(text[0] != '/' || text[1] != '[') return false;

    const char *close = strchr(text, ']');

    if(!close) return false;

    const char *p           = text + 2;
    char        kind        = (char)tolower((unsigned char)*p++);
    long long   today       = shell_days(now->year, now->month, now->day);
    int         now_seconds = now->hour * 3600 + now->minute * 60 + now->second;

    *used = (size_t)(close - text + 1);

    if(kind == '!')
    {
        // Names, separated by blanks or semicolons, up to the ].
        while(p < close && r->excluded_count < SHELL_RANGE_EXCLUDED)
        {
            while(p < close && (*p == ' ' || *p == ';' || *p == '\t')) p++;

            size_t n = 0;

            while(p + n < close && p[n] != ' ' && p[n] != ';' && p[n] != '\t') n++;

            if(!n) break;

            if(n >= sizeof(r->excluded[0])) n = sizeof(r->excluded[0]) - 1;

            memcpy(r->excluded[r->excluded_count], p, n);
            r->excluded[r->excluded_count++][n] = '\0';
            p += n;
        }

        return true;
    }

    char stamp = 'w';

    if((kind == 'd' || kind == 't') && strchr("acwACW", *p) && *p && p < close)
    {
        stamp = (char)tolower((unsigned char)*p);
        p++;
    }

    char first[64], second[64] = "";

    part(&p, first, sizeof(first));

    bool has_second = *p == ',';

    if(has_second)
    {
        p++;
        part(&p, second, sizeof(second));
    }

    if(p != close) return false;

    switch(kind)
    {
        case 's':
        {
            const char        *q = skip_blanks(first);
            unsigned long long low, high = ~0ULL;

            if(!size_value(&q, &low) || *skip_blanks(q)) return false;

            if(has_second)
            {
                q         = skip_blanks(second);
                bool plus = *q == '+';

                if(plus) q++;

                if(!size_value(&q, &high) || *skip_blanks(q)) return false;

                if(plus) high += low;
            }

            if(low > high)
            {
                unsigned long long swap = low;

                low  = high;
                high = swap;
            }

            r->has_size  = true;
            r->size_low  = low;
            r->size_high = high;
            return true;
        }
        case 'd':
        {
            long long low, high;

            // /[d] is today; a first offset counts from today, a second from the first.
            if(!date_end(skip_blanks(first), today, 0, &low)) return false;

            if(has_second)
            {
                if(!date_end(skip_blanks(second), low / 86400, 86399, &high)) return false;
            }
            else
                high = today * 86400 + now_seconds;

            if(low > high)
            {
                long long swap = low;

                low  = high - high % 86400;
                high = swap - swap % 86400 + 86399;
            }

            r->has_date   = true;
            r->date_low   = low;
            r->date_high  = high;
            r->date_stamp = stamp;
            return true;
        }
        case 't':
        {
            int         low, high;
            const char *q = skip_blanks(first);

            // Times of the day, or offsets in minutes from now and then from the first.
            if(*q == '+' || *q == '-')
                low = now_seconds + (int)strtol(q, NULL, 10) * 60;
            else if(!time_value(&q, &low) || *skip_blanks(q))
                return false;

            q = skip_blanks(second);

            if(!has_second)
                high = now_seconds;
            else if(*q == '+' || *q == '-')
                high = low + (int)strtol(q, NULL, 10) * 60;
            else if(!time_value(&q, &high) || *skip_blanks(q))
                return false;

            if(low > high)
            {
                int swap = low;

                low  = high;
                high = swap;
            }

            r->has_time   = true;
            r->time_low   = low / 60;
            r->time_high  = high / 60;
            r->time_stamp = stamp;
            return true;
        }
        default:
            return false;
    }
}

static const shell_stamp *stamp_of(const shell_range_file *file, char which)
{ return which == 'a' ? &file->accessed : which == 'c' ? &file->created : &file->written; }

bool shell_range_match(const shell_ranges *r, const shell_range_file *file)
{
    if(r->has_size && (file->size < r->size_low || file->size > r->size_high)) return false;

    if(r->has_date)
    {
        long long when = shell_stamp_seconds(stamp_of(file, r->date_stamp));

        if(when < r->date_low || when > r->date_high) return false;
    }

    if(r->has_time)
    {
        const shell_stamp *s       = stamp_of(file, r->time_stamp);
        int                minutes = s->hour * 60 + s->minute;

        if(minutes < r->time_low || minutes > r->time_high) return false;
    }

    for(int i = 0; i < r->excluded_count; i++)
        if(shell_wildcard(r->excluded[i], file->name) ||
           (file->short_name && file->short_name[0] && shell_wildcard(r->excluded[i], file->short_name)))
            return false;

    return true;
}