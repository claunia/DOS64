// SPDX-License-Identifier: Zlib
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
 *
 * This software is provided 'as-is', without any express or implied warranty. In no event will the authors be held
 * liable for any damages arising from the use of this software.
 *
 * Permission is granted to anyone to use this software for any purpose, including commercial applications, and to
 * alter it and redistribute it freely, subject to the following restrictions:
 *
 * 1. The origin of this software must not be misrepresented; you must not claim that you wrote the original software.
 *    If you use this software in a product, an acknowledgment in the product documentation would be appreciated but is
 *    not required.
 * 2. Altered source versions must be plainly marked as such, and must not be misrepresented as being the original
 *    software.
 * 3. This notice may not be removed or altered from any source distribution.
 */
/**
 * @file SDL_systime.c
 * @brief SDL's calendar on DOS64: UTC from DOS64, and the local time of its time zone.
 */

#include "SDL_internal.h"

#ifdef SDL_TIME_DOS64

#include <time.h>

#include <dos64.h>

#include "time/SDL_time_c.h"

void SDL_GetSystemTimeLocalePreferences(SDL_DateFormat *df, SDL_TimeFormat *tf)
{
    dos64_country_info country;

    SDL_zero(country);

    // The country DOS64 was set to, by COUNTRY=.
    if (dos64_get_country(0, 0, &country) < 0) {
        return;
    }

    if (df) {
        *df = country.info.date_format == DOS64_DATE_DMY   ? SDL_DATE_FORMAT_DDMMYYYY
              : country.info.date_format == DOS64_DATE_YMD ? SDL_DATE_FORMAT_YYYYMMDD
                                                           : SDL_DATE_FORMAT_MMDDYYYY;
    }

    if (tf) {
        *tf = (country.info.time_format & DOS64_TIME_24) ? SDL_TIME_FORMAT_24HR : SDL_TIME_FORMAT_12HR;
    }
}

bool SDL_GetCurrentTime(SDL_Time *ticks)
{
    CHECK_PARAM(!ticks) {
        return SDL_InvalidParamError("ticks");
    }

    *ticks = SDL_US_TO_NS(dos64_get_utc());
    return true;
}

bool SDL_TimeToDateTime(SDL_Time ticks, SDL_DateTime *dt, bool localTime)
{
    CHECK_PARAM(!dt) {
        return SDL_InvalidParamError("dt");
    }

    Sint64 seconds = ticks / SDL_NS_PER_SECOND;
    int    rest    = (int)(ticks % SDL_NS_PER_SECOND);
    int    offset  = 0;

    if (rest < 0) {
        seconds--;
        rest += SDL_NS_PER_SECOND;
    }

    if (localTime) {
        dos64_zone_time zone;

        SDL_zero(zone);
        zone.utc = seconds;

        if (dos64_convert_time(&zone, DOS64_CONVERT_FROM_UTC) < 0) {
            return SDL_SetError("SDL_DateTime conversion failed");
        }

        offset = zone.offset;
    }

    const time_t     value = (time_t)(seconds + offset);
    const struct tm *tm    = gmtime(&value);

    if (!tm) {
        return SDL_SetError("SDL_DateTime conversion failed");
    }

    dt->year        = tm->tm_year + 1900;
    dt->month       = tm->tm_mon + 1;
    dt->day         = tm->tm_mday;
    dt->hour        = tm->tm_hour;
    dt->minute      = tm->tm_min;
    dt->second      = tm->tm_sec;
    dt->nanosecond  = rest;
    dt->day_of_week = tm->tm_wday;
    dt->utc_offset  = offset;
    return true;
}

#endif