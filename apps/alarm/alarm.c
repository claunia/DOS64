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
 * @file alarm.c
 * @brief ALARM: sets the time the computer switches itself on, once DOS64 has switched it off (D270).
 *
 *     ALARM [[date] time] [/C]
 *
 * The time is kept by the kernel under the name ALARM (DOS64_SYS_WAKE), apart from SCHEDULER's, and is set into the
 * RTC's alarm when DOS64 switches the computer off. Dates and times are read and shown the country's way.
 */

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <dos64/dos64.h>
#include <nls/country.h>

#define NAME "ALARM"

static nls_country_info country = {.date_format = NLS_DATE_MDY, .date_separator = "-", .time_separator = ":"};

static void usage(void)
{
    printf("Sets the time the computer switches itself on, after DOS64 has switched\n"
           "it off with REBOOT /P.\n"
           "\n"
           "ALARM [[date] time]\n"
           "ALARM /C\n"
           "\n"
           "  date  The day: without one, today, or tomorrow when the time has gone\n"
           "        by today.\n"
           "  time  The time, as hh:mm or hh:mm:ss, with a or p on a 12-hour clock.\n"
           "  /C    Cancels the time set.\n"
           "\n"
           "Type ALARM without parameters to show the time set.\n");
}

/** The country's way of writing dates and times, as INT 21h AH=38h gives it. */
static void read_country(void)
{
    static dos64_country_info info;

    if(dos64_syscall(DOS64_SYS_NLS_COUNTRY_INFO, 0, 0, (uint64_t)&info, 0, 0, 0) >= 0 &&
       sizeof(info.info) == sizeof(country))
        memcpy(&country, &info.info, sizeof(country));
}

/** Reads hh:mm or hh:mm:ss, with the country's separator, ':' or '.', and a or p after it on a 12-hour clock. */
static bool parse_time(const char *text, int *hour, int *minute, int *second)
{
    int         values[3] = {0, 0, 0}, count = 0;
    const char *p = text;

    while(count < 3)
    {
        int digits = 0, value = 0;

        for(; *p >= '0' && *p <= '9' && digits < 2; p++, digits++) value = value * 10 + (*p - '0');

        if(!digits) return false;

        values[count++] = value;

        if(*p != ':' && *p != '.' && *p != country.time_separator[0]) break;

        p++;
    }

    if(count < 2) return false;

    char suffix = (char)(*p | 0x20);

    if(suffix == 'a' || suffix == 'p')
    {
        if(values[0] < 1 || values[0] > 12) return false;

        values[0] = values[0] % 12 + (suffix == 'p' ? 12 : 0);
        p++;

        if((*p | 0x20) == 'm') p++;
    }

    if(*p || values[0] > 23 || values[1] > 59 || values[2] > 59) return false;

    *hour   = values[0];
    *minute = values[1];
    *second = values[2];
    return true;
}

/** Whether a date exists. */
static bool valid_date(int year, int month, int day)
{
    static const int days[12] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    if(year < 1980 || year > 2099 || month < 1 || month > 12 || day < 1 || day > days[month - 1]) return false;

    return month != 2 || day < 29 || (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0));
}

/** The day after a date. */
static void next_day(dos64_time *t)
{
    if(valid_date(t->year, t->month, t->day + 1))
        t->day++;
    else if(t->month < 12)
    {
        t->month++;
        t->day = 1;
    }
    else
    {
        t->year++;
        t->month = t->day = 1;
    }
}

static void show(const char *lead, const dos64_time *t)
{
    char date[32], time[32];

    nls_format_date(&country, t->year, t->month, t->day, true, date, sizeof(date));
    nls_format_time(&country, t->hour, t->minute, t->second, -1, time, sizeof(time));

    // The time without the blank that lines up hours of one digit.
    printf("%s %s on %s\n", lead, time + strspn(time, " "), date);
}

int main(int argc, char **argv)
{
    dos64_time when = {0};

    read_country();

    if(argc == 2 && !strcmp(argv[1], "/?"))
    {
        usage();
        return 0;
    }

    if(argc == 1)
    {
        if(dos64_wake(DOS64_WAKE_GET, NAME, &when) != 1)
        {
            printf("No time is set for the computer to switch itself on.\n");
            return 0;
        }

        show("The computer switches itself on at", &when);
        return 0;
    }

    if(argc == 2 && !dos64_stricmp(argv[1], "/C"))
    {
        dos64_wake(DOS64_WAKE_CANCEL, NAME, NULL);
        printf("The computer no longer switches itself on.\n");
        return 0;
    }

    if(argc > 3 || argv[1][0] == '/' || argv[argc - 1][0] == '/')
    {
        usage();
        return 1;
    }

    int hour, minute, second;

    if(!parse_time(argv[argc - 1], &hour, &minute, &second))
    {
        printf("Invalid time.\n");
        return 1;
    }

    dos64_time now = {0};

    dos64_get_time(&now);

    if(argc == 3)
    {
        int year, month, day;

        if(!nls_parse_date(&country, argv[1], &year, &month, &day) || !valid_date(year, month, day))
        {
            printf("Invalid date.\n");
            return 1;
        }

        when = (dos64_time){
            (uint16_t)year, (uint8_t)month, (uint8_t)day, (uint8_t)hour, (uint8_t)minute, (uint8_t)second, 0};
    }
    else
    {
        // Today, or tomorrow when the time has gone by.
        when = (dos64_time){now.year, now.month, now.day, (uint8_t)hour, (uint8_t)minute, (uint8_t)second, 0};

        if(hour * 3600 + minute * 60 + second <= now.hour * 3600 + now.minute * 60 + now.second) next_day(&when);
    }

    int64_t result = dos64_wake(DOS64_WAKE_SET, NAME, &when);

    if(result == -DOS64_E_NOT_SUPPORTED)
    {
        printf("This computer cannot switch itself on at a time.\n");
        return 1;
    }

    if(result == -DOS64_E_INVALID_DATA)
    {
        printf("That time has gone by.\n");
        return 1;
    }

    if(result < 0)
    {
        printf("The time cannot be set.\n");
        return 1;
    }

    show("The computer switches itself on at", &when);
    printf("Switch it off with REBOOT /P. The time is forgotten when DOS64 restarts.\n");
    return 0;
}