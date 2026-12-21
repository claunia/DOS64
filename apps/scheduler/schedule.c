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
 * @file schedule.c
 * @brief SCHEDULER's schedule: events, when they occur, and SCHEDULER.INI, which holds them.
 *
 * SCHEDULER.INI has an [Options] section, Workdays (a letter for each day of the week, Sunday first, or - for a day
 * that is not one) and List (Day, Month or All), then an [Event] section for each event: Date (yyyy-mm-dd), Time
 * (hh:mm, 24 hours), Frequency and Command.
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "schedule.h"

static const char *const frequencies[SCHED_FREQUENCIES] = {
    "One Time Only", "Daily", "Workdays Only", "Weekly", "Monthly-Fixed Day", "Monthly-Fixed Weekday", "Biweekly"};
static const char *const lists[3] = {"Day", "Month", "All"};

const char *sched_frequency_name(int f) { return f >= 0 && f < SCHED_FREQUENCIES ? frequencies[f] : ""; }

void sched_defaults(schedule *s)
{
    memset(s, 0, sizeof(*s));
    s->workdays = 0x3E;
    s->list     = SCHED_LIST_DAY;
}

static bool leap(int year) { return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0; }

static int month_days(int year, int month)
{
    static const int days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    return month == 2 && leap(year) ? 29 : days[month - 1];
}

bool sched_valid_date(sched_date d)
{
    return d.year >= 1980 && d.year <= 2099 && d.month >= 1 && d.month <= 12 && d.day >= 1 &&
           d.day <= month_days(d.year, d.month);
}

long sched_day_number(sched_date d)
{
    long n = 0;

    for(int y = 1980; y < d.year; y++) n += leap(y) ? 366 : 365;
    for(int m = 1; m < d.month; m++) n += month_days(d.year, m);

    return n + d.day - 1;
}

sched_date sched_from_day_number(long number)
{
    sched_date d = {1980, 1, 1};

    while(number >= (leap(d.year) ? 366 : 365))
    {
        number -= leap(d.year) ? 366 : 365;
        d.year++;
    }

    while(number >= month_days(d.year, d.month))
    {
        number -= month_days(d.year, d.month);
        d.month++;
    }

    d.day = (int)number + 1;
    return d;
}

int sched_weekday(sched_date d) { return (int)((sched_day_number(d) + 2) % 7); }  // 1 January 1980 was a Tuesday.

bool sched_occurs(const schedule *s, const sched_event *e, sched_date d)
{
    long day = sched_day_number(d), first = sched_day_number(e->date);

    if(day < first) return false;

    switch(e->frequency)
    {
        case SCHED_ONCE:
            return day == first;
        case SCHED_DAILY:
            return true;
        case SCHED_WORKDAYS:
            return (s->workdays >> sched_weekday(d)) & 1;
        case SCHED_WEEKLY:
            return (day - first) % 7 == 0;
        case SCHED_BIWEEKLY:
            return (day - first) % 14 == 0;
        case SCHED_MONTHLY_DAY:
            return d.day == e->date.day;
        case SCHED_MONTHLY_WEEKDAY:
            // The same weekday, as many weeks into the month: the second Monday.
            return sched_weekday(d) == sched_weekday(e->date) && (d.day - 1) / 7 == (e->date.day - 1) / 7;
        default:
            return false;
    }
}

int sched_due(const schedule *s, long from, long to, int first)
{
    if(to - from > 24 * 60) from = to - 24 * 60;

    for(int i = first < 0 ? 0 : first; i < s->count; i++)
    {
        const sched_event *e = &s->events[i];

        for(long day = from / (24 * 60); day <= to / (24 * 60); day++)
        {
            long at = day * 24 * 60 + e->hour * 60 + e->minute;

            if(at > from && at <= to && sched_occurs(s, e, sched_from_day_number(day))) return i;
        }
    }

    return -1;
}

long sched_next_wake(const schedule *s, long after)
{
    long best = -1;

    for(int i = 0; i < s->count; i++)
    {
        const sched_event *e = &s->events[i];

        if(!e->wake) continue;

        // Each day from the one of @p after on, until one later than the best found.
        for(long day = after / (24 * 60); day <= after / (24 * 60) + 550; day++)
        {
            long at = day * 24 * 60 + e->hour * 60 + e->minute;

            if(best >= 0 && at >= best) break;

            if(at > after && sched_occurs(s, e, sched_from_day_number(day)))
            {
                best = at;
                break;
            }
        }
    }

    return best;
}

static bool same(const char *a, const char *b)
{
    for(; *a && *b; a++, b++)
        if(toupper((unsigned char)*a) != toupper((unsigned char)*b)) return false;

    return *a == *b;
}

void sched_read(const char *text, size_t length, schedule *s)
{
    char         line[256], section[32] = "";
    sched_event *e  = NULL;
    size_t       at = 0;

    while(at < length)
    {
        size_t end = at;

        while(end < length && text[end] != '\n') end++;

        size_t n = end - at < sizeof(line) - 1 ? end - at : sizeof(line) - 1;

        memcpy(line, text + at, n);
        line[n] = '\0';
        at      = end + 1;

        char *p = line;

        while(*p == ' ' || *p == '\t') p++;

        size_t len = strlen(p);

        while(len && (p[len - 1] == '\r' || p[len - 1] == ' ' || p[len - 1] == '\t')) p[--len] = '\0';

        if(!*p || *p == ';') continue;

        if(*p == '[')
        {
            snprintf(section, sizeof(section), "%.*s", (int)strcspn(p + 1, "]"), p + 1);
            e = NULL;

            if(same(section, "Event") && s->count < SCHED_MAX)
            {
                e = &s->events[s->count++];
                memset(e, 0, sizeof(*e));
                e->date = (sched_date){1980, 1, 1};
            }

            continue;
        }

        char *eq = strchr(p, '=');

        if(!eq) continue;

        *eq = '\0';

        char *value = eq + 1;

        for(size_t k = strlen(p); k && (p[k - 1] == ' ' || p[k - 1] == '\t'); k--) p[k - 1] = '\0';

        while(*value == ' ' || *value == '\t') value++;

        if(same(section, "Options"))
        {
            if(same(p, "Workdays"))
            {
                s->workdays = 0;

                for(int d = 0; d < 7 && value[d]; d++)
                    if(value[d] != '-') s->workdays |= 1u << d;
            }
            else if(same(p, "List"))
                for(int k = 0; k < 3; k++)
                    if(same(value, lists[k])) s->list = k;
        }
        else if(e)
        {
            if(same(p, "Date"))
                sscanf(value, "%d-%d-%d", &e->date.year, &e->date.month, &e->date.day);
            else if(same(p, "Time"))
                sscanf(value, "%d:%d", &e->hour, &e->minute);
            else if(same(p, "Command"))
                snprintf(e->command, sizeof(e->command), "%s", value);
            else if(same(p, "Wake"))
                e->wake = same(value, "Yes");
            else if(same(p, "Frequency"))
                for(int k = 0; k < SCHED_FREQUENCIES; k++)
                    if(same(value, frequencies[k])) e->frequency = k;
        }
    }

    // Events with no command, or a date or time that cannot be, are left out.
    int kept = 0;

    for(int i = 0; i < s->count; i++)
    {
        sched_event *ev = &s->events[i];

        if(ev->command[0] && sched_valid_date(ev->date) && ev->hour >= 0 && ev->hour < 24 && ev->minute >= 0 &&
           ev->minute < 60)
            s->events[kept++] = *ev;
    }

    s->count = kept;
}

typedef struct
{
    char  *out;
    size_t size, length;
    bool   full;
} writer;

static void put(writer *w, const char *format, ...)
{
    va_list args;

    va_start(args, format);

    int n = vsnprintf(w->out + w->length, w->length < w->size ? w->size - w->length : 0, format, args);

    va_end(args);

    if(n < 0 || w->length + (size_t)n >= w->size)
        w->full = true;
    else
        w->length += (size_t)n;
}

size_t sched_write(const schedule *s, char *out, size_t size)
{
    writer w = {out, size, 0, false};
    char   days[8];

    for(int d = 0; d < 7; d++) days[d] = (s->workdays >> d) & 1 ? "SMTWTFS"[d] : '-';

    days[7] = '\0';
    put(&w, "; SCHEDULER's events.\r\n\r\n[Options]\r\nWorkdays=%s\r\nList=%s\r\n", days, lists[s->list % 3]);

    for(int i = 0; i < s->count; i++)
    {
        const sched_event *e = &s->events[i];

        put(&w, "\r\n[Event]\r\nDate=%04d-%02d-%02d\r\nTime=%02d:%02d\r\nFrequency=%s\r\nCommand=%s\r\n", e->date.year,
            e->date.month, e->date.day, e->hour, e->minute, sched_frequency_name(e->frequency), e->command);

        if(e->wake) put(&w, "Wake=Yes\r\n");
    }

    return w.full ? 0 : w.length;
}

bool sched_parse_date(const char *text, sched_date *d)
{
    int  month, day, year, used = 0;
    char end;

    if(sscanf(text, " %d/%d/%d%n", &month, &day, &year, &used) != 3) return false;

    // Nothing but blanks after it.
    if(sscanf(text + used, " %c", &end) == 1) return false;

    if(year < 100) year += year < 80 ? 2000 : 1900;

    sched_date r = {year, month, day};

    if(!sched_valid_date(r)) return false;

    *d = r;
    return true;
}

bool sched_parse_time(const char *text, int *hour, int *minute)
{
    int  h, m, used = 0;
    char rest[4] = "";

    if(sscanf(text, " %d:%d%n", &h, &m, &used) != 2 || m < 0 || m > 59) return false;

    sscanf(text + used, " %3s", rest);

    char half = (char)toupper((unsigned char)rest[0]);

    if(half && !((half == 'A' || half == 'P') && (!rest[1] || (toupper((unsigned char)rest[1]) == 'M' && !rest[2]))))
        return false;

    if(half)
    {
        // 12:00am is midnight, 12:00pm noon.
        if(h < 1 || h > 12) return false;

        h = h % 12 + (half == 'P' ? 12 : 0);
    }
    else if(h < 0 || h > 23)
        return false;

    *hour   = h;
    *minute = m;
    return true;
}

void sched_format_date(sched_date d, char out[9])
{ snprintf(out, 9, "%02d/%02d/%02d", d.month % 100, d.day % 100, d.year % 100); }

void sched_format_time(int hour, int minute, char out[8])
{ snprintf(out, 8, "%02d:%02d%s", hour % 12 ? hour % 12 : 12, minute % 60, hour < 12 ? "am" : "pm"); }

bool sched_add(schedule *s, const sched_event *e)
{
    if(s->count >= SCHED_MAX) return false;

    s->events[s->count++] = *e;
    return true;
}

void sched_remove(schedule *s, int index)
{
    if(index < 0 || index >= s->count) return;

    memmove(&s->events[index], &s->events[index + 1], (size_t)(s->count - index - 1) * sizeof(s->events[0]));
    s->count--;
}

bool sched_day_has_events(const schedule *s, sched_date d)
{
    for(int i = 0; i < s->count; i++)
        if(sched_occurs(s, &s->events[i], d)) return true;

    return false;
}

int sched_listed(const schedule *s, sched_date selected, int *out)
{
    long keys[SCHED_MAX];
    int  n = 0;

    for(int i = 0; i < s->count; i++)
    {
        const sched_event *e    = &s->events[i];
        long               day  = -1;
        int                time = e->hour * 60 + e->minute;

        if(s->list == SCHED_LIST_ALL)
            day = sched_day_number(e->date);
        else if(s->list == SCHED_LIST_DAY)
            day = sched_occurs(s, e, selected) ? 0 : -1;
        else
        {
            // The first day of the month it occurs on.
            for(int d = 1; d <= month_days(selected.year, selected.month) && day < 0; d++)
                if(sched_occurs(s, e, (sched_date){selected.year, selected.month, d})) day = d;
        }

        if(day < 0) continue;

        // In order, events of the same day and time keeping the file's order.
        long key = day * 24 * 60 + time;
        int  at  = n;

        while(at > 0 && keys[at - 1] > key)
        {
            keys[at] = keys[at - 1];
            out[at]  = out[at - 1];
            at--;
        }

        keys[at] = key;
        out[at]  = i;
        n++;
    }

    return n;
}

sched_date sched_add_days(sched_date d, long days)
{
    long day  = sched_day_number(d) + days;
    long last = sched_day_number((sched_date){2099, 12, 31});

    return sched_from_day_number(day < 0 ? 0 : day > last ? last : day);
}

sched_date sched_add_months(sched_date d, int months)
{
    long month = (long)d.year * 12 + d.month - 1 + months;

    if(month < 1980 * 12) month = 1980 * 12;
    if(month > 2099 * 12 + 11) month = 2099 * 12 + 11;

    sched_date r = {(int)(month / 12), (int)(month % 12) + 1, d.day};
    int        n = month_days(r.year, r.month);

    if(r.day > n) r.day = n;

    return r;
}