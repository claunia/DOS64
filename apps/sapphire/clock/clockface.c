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
 * @file clockface.c
 * @brief What Sapphire's Clock accessory shows and how its settings change: the time on a 12-hour dial and the date,
 *        stepped with Up and Down or typed, an impossible date or time refused, as the ViewMAX User Guide's chapter 6
 *        says.
 */

#include <stdio.h>

#include "clockface.h"

static int days_in(int year, int month)
{
    static const int days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    bool             leap     = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;

    return month == 2 && leap ? 29 : days[(month - 1) % 12];
}

bool face_valid(const face_time *t)
{
    return t->year >= 1980 && t->year <= 2079 && t->month >= 1 && t->month <= 12 && t->day >= 1 &&
           t->day <= days_in(t->year, t->month) && t->hour >= 0 && t->hour <= 23 && t->minute >= 0 && t->minute <= 59;
}

/** Sets the hour as the dial shows it, 1 to 12, keeping am or pm. */
static void set_dial_hour(face_time *t, int dial)
{
    bool pm = t->hour >= 12;

    t->hour = dial % 12 + (pm ? 12 : 0);
}

/** Takes @p changed if it is a real date and time. */
static bool take(face_time *t, face_time changed)
{
    if(!face_valid(&changed)) return false;

    *t = changed;
    return true;
}

static int wrap(int value, int low, int high)
{
    int span = high - low + 1;

    return ((value - low) % span + span) % span + low;
}

bool face_step(face_time *t, int field, int delta)
{
    face_time c = *t;

    switch(field)
    {
        case FACE_HOUR:
        {
            int dial = c.hour % 12 ? c.hour % 12 : 12;

            set_dial_hour(&c, wrap(dial + delta, 1, 12));
            break;
        }
        case FACE_MINUTE:
            c.minute = wrap(c.minute + delta, 0, 59);
            break;
        case FACE_AMPM:
            c.hour = (c.hour + 12) % 24;
            break;
        case FACE_DAY:
            c.day = wrap(c.day + delta, 1, days_in(c.year, c.month));
            break;
        case FACE_MONTH:
            c.month = wrap(c.month + delta, 1, 12);
            break;
        case FACE_YEAR:
            c.year = wrap(c.year + delta, 1980, 2079);
            break;
        default:
            return false;
    }

    return take(t, c);
}

bool face_type(face_time *t, int field, int *typed, int digit)
{
    if(field == FACE_AMPM || field == FACE_MONTH || field == FACE_NONE || digit < 0 || digit > 9) return false;

    // With the digit before when the two make a value the field can have.
    static const int highest[FACE_FIELDS] = {12, 59, 0, 31, 0, 99};
    bool             second               = *typed >= 0 && *typed * 10 + digit <= highest[field];
    int              value                = second ? *typed * 10 + digit : digit;
    face_time        c                    = *t;

    switch(field)
    {
        case FACE_HOUR:
            if(value >= 1 && value <= 12)
                set_dial_hour(&c, value);
            else
                c.hour = -1;
            break;
        case FACE_MINUTE:
            c.minute = value;
            break;
        case FACE_DAY:
            c.day = value;
            break;
        default:
            c.year = value < 80 ? 2000 + value : 1900 + value;
            break;
    }

    bool more = !second && value * 10 <= highest[field];

    if(!take(t, c))
    {
        // A first digit that is no value alone, as the 0 of 05 or the 9 of 95, waits for the next.
        if(!more) return false;

        *typed = value;
        return true;
    }

    *typed = more ? value : -1;
    return true;
}

void face_text(const face_time *t, char time[16], char date[16], int at[FACE_FIELDS][2])
{
    static const char *const months[12] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                           "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
    int                      dial       = t->hour % 12 ? t->hour % 12 : 12;

    snprintf(time, 16, "%2d : %02d  %s", dial, t->minute, t->hour >= 12 ? "pm" : "am");
    snprintf(date, 16, "%2d  %s  %02d", t->day, months[(t->month - 1) % 12], t->year % 100);

    static const int places[FACE_FIELDS][2] = {
        {0, 2},
        {5, 2},
        {9, 2},
        {0, 2},
        {4, 3},
        {9, 2}
    };

    for(int i = 0; i < FACE_FIELDS; i++)
    {
        at[i][0] = places[i][0];
        at[i][1] = places[i][1];
    }
}