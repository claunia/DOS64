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
 * @file clock.c
 * @brief DATE$, TIME$ and TIMER over the console's clock (D324).
 *
 * TIMER counts as QBasic's does, from the PC's clock ticks, 1,573,040 a day (about 18.2 a second): the ticks since
 * midnight, as seconds cut to hundredths, so that it steps by 0.05 or 0.06. The clock gives a time in hundredths,
 * which DOS cuts from the ticks: the tick is the first one at that time or after it. DATE$ and TIME$ take what QBasic
 * takes: one or two digits for each part but a year's, which has two (1980 to 1999) or four (1980 to 2099); separators
 * '-' or '/' in a date, ':' or '.' in a time, whose seconds may be left out after the second separator; whatever
 * follows a whole date or time is ignored.
 */

#include <stdio.h>

#include "screen/internal.h"

#define TICKS_PER_DAY      1573040LL
#define HUNDREDTHS_PER_DAY 8640000LL

static void now(rbs_console *c, rbs_datetime *t)
{
    if(c->env.clock.now != NULL)
        c->env.clock.now(c->env.clock.ctx, t);
    else
        *t = (rbs_datetime){.year = 1980, .month = 1, .day = 1};
}

void rbs_date(rbs_console *c, char text[11])
{
    rbs_datetime t;
    now(c, &t);
    snprintf(text, 11, "%02d-%02d-%04d", t.month % 100, t.day % 100, t.year % 10000);
}

void rbs_time(rbs_console *c, char text[9])
{
    rbs_datetime t;
    now(c, &t);
    snprintf(text, 9, "%02d:%02d:%02d", t.hour % 100, t.minute % 100, t.second % 100);
}

rb_double rbs_timer(rbs_console *c)
{
    rbs_datetime t;
    now(c, &t);
    long long hundredths = ((t.hour * 60LL + t.minute) * 60 + t.second) * 100 + t.hundredth;
    /* The tick the time was cut from, as DOS cuts its time from the ticks. */
    long long ticks      = (hundredths * TICKS_PER_DAY + HUNDREDTHS_PER_DAY - 1) / HUNDREDTHS_PER_DAY;
    if(ticks >= TICKS_PER_DAY) ticks = TICKS_PER_DAY - 1;
    return (rb_double)(ticks * HUNDREDTHS_PER_DAY / TICKS_PER_DAY) / 100.0;
}

/** Reads up to max digits: how many there were. */
static int digits(const uint8_t *s, size_t length, size_t *i, int max, int *value)
{
    int n  = 0;
    *value = 0;
    while(n < max && *i < length && s[*i] >= '0' && s[*i] <= '9')
    {
        *value = *value * 10 + (s[*i] - '0');
        (*i)++;
        n++;
    }
    return n;
}

static bool separator(const uint8_t *s, size_t length, size_t *i, char a, char b)
{
    if(*i >= length || (s[*i] != a && s[*i] != b)) return false;
    (*i)++;
    return true;
}

static bool leap(int year) { return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0; }

int rbs_set_date(rbs_console *c, const uint8_t *text, size_t length)
{
    static const int month_days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    size_t           i              = 0;
    rbs_datetime     d              = {0};
    if(digits(text, length, &i, 2, &d.month) == 0 || !separator(text, length, &i, '-', '/') ||
       digits(text, length, &i, 2, &d.day) == 0 || !separator(text, length, &i, '-', '/'))
        return RB_ERR_ILLEGAL_FUNCTION_CALL;
    int year_digits = digits(text, length, &i, 4, &d.year);
    if(year_digits == 2)
        d.year += 1900;
    else if(year_digits != 4)
        return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(d.year < 1980 || d.year > 2099 || d.month < 1 || d.month > 12 || d.day < 1) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(d.day > month_days[d.month - 1] + (d.month == 2 && leap(d.year) ? 1 : 0)) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(c->env.clock.set_date == NULL) return RB_OK;
    return c->env.clock.set_date(c->env.clock.ctx, &d);
}

int rbs_set_time(rbs_console *c, const uint8_t *text, size_t length)
{
    size_t       i = 0;
    rbs_datetime t = {0};
    if(digits(text, length, &i, 2, &t.hour) == 0 || !separator(text, length, &i, ':', '.') ||
       digits(text, length, &i, 2, &t.minute) == 0 || !separator(text, length, &i, ':', '.'))
        return RB_ERR_ILLEGAL_FUNCTION_CALL;
    digits(text, length, &i, 2, &t.second);
    if(t.hour > 23 || t.minute > 59 || t.second > 59) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(c->env.clock.set_time == NULL) return RB_OK;
    return c->env.clock.set_time(c->env.clock.ctx, &t);
}