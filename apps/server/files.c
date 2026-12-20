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
 * @file files.c
 * @brief DOS64's files as SMB2 sees them: times, attributes and paths.
 */

#include <dos64/dos64.h>
#include <stdio.h>
#include <string.h>

#include "server.h"

#define TICKS_PER_SECOND 10000000ULL
#define EPOCH_DIFFERENCE 11644473600ULL  ///< Seconds from 1601 to 1970.

/** Days from 1970-01-01 to @p year, @p month, @p day (Howard Hinnant's days_from_civil). */
static int64_t days_from_civil(int64_t year, unsigned month, unsigned day)
{
    year -= month <= 2;

    int64_t  era = (year >= 0 ? year : year - 399) / 400;
    unsigned yoe = (unsigned)(year - era * 400);
    unsigned doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;

    return era * 146097 + (int64_t)doe - 719468;
}

uint64_t files_filetime(const void *time)
{
    const dos64_time *t = time;

    if(!t->year || !t->month || !t->day) return 0;

    // DOS's local time, in the zone at the offset in force then, as FILETIME's UTC (D257).
    dos64_zone_time zone = {0};

    zone.local = days_from_civil(t->year, t->month, t->day) * 86400 + t->hour * 3600 + t->minute * 60 + t->second;

    int64_t seconds = dos64_convert_time(&zone, DOS64_CONVERT_FROM_LOCAL) < 0 ? zone.local : zone.utc;

    return ((uint64_t)seconds + EPOCH_DIFFERENCE) * TICKS_PER_SECOND + t->hundredths * (TICKS_PER_SECOND / 100);
}

void files_from_filetime(uint64_t filetime, void *time)
{
    dos64_time     *t    = time;
    dos64_zone_time zone = {0};

    zone.utc = (int64_t)(filetime / TICKS_PER_SECOND) - (int64_t)EPOCH_DIFFERENCE;

    int64_t seconds = dos64_convert_time(&zone, DOS64_CONVERT_FROM_UTC) < 0 ? zone.utc : zone.local;
    int64_t days = seconds >= 0 ? seconds / 86400 : (seconds - 86399) / 86400, rest = seconds - days * 86400;

    // Howard Hinnant's civil_from_days.
    days += 719468;

    int64_t  era = (days >= 0 ? days : days - 146096) / 146097;
    unsigned doe = (unsigned)(days - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153, day = doy - (153 * mp + 2) / 5 + 1, month = mp < 10 ? mp + 3 : mp - 9;

    memset(t, 0, sizeof(*t));
    t->year       = (uint16_t)((int64_t)yoe + era * 400 + (month <= 2));
    t->month      = (uint8_t)month;
    t->day        = (uint8_t)day;
    t->hour       = (uint8_t)(rest / 3600);
    t->minute     = (uint8_t)(rest / 60 % 60);
    t->second     = (uint8_t)(rest % 60);
    t->hundredths = (uint8_t)(filetime % TICKS_PER_SECOND / (TICKS_PER_SECOND / 100));
}

uint64_t files_now(void)
{
    int64_t us = dos64_get_utc();

    return us >= 0 ? ((uint64_t)us / 1000000 + EPOCH_DIFFERENCE) * TICKS_PER_SECOND + (uint64_t)us % 1000000 * 10 : 0;
}

uint32_t files_attributes(uint8_t dos)
{
    uint32_t a = dos & (SMB_ATTR_READONLY | SMB_ATTR_HIDDEN | SMB_ATTR_SYSTEM | SMB_ATTR_DIRECTORY | SMB_ATTR_ARCHIVE);

    return a ? a : SMB_ATTR_NORMAL;
}

void files_info_of(const void *file_info, files_info *info)
{
    const dos64_file_info *f = file_info;

    info->created  = files_filetime(&f->created);
    info->written  = files_filetime(&f->modified);
    info->accessed = files_filetime(&f->accessed);

    // Unknown times take the last write's, which every file system keeps.
    if(!info->created) info->created = info->written;

    if(!info->accessed) info->accessed = info->written;

    info->changed    = info->written;
    info->size       = f->attributes & DOS64_ATTR_DIRECTORY ? 0 : f->size;
    info->allocation = (info->size + 4095) & ~4095ULL;
    info->attributes = files_attributes(f->attributes);
}

bool files_path(const char *root, const char *name, char *out, size_t size)
{
    size_t n = (size_t)snprintf(out, size, "%s", root);

    if(n >= size) return false;

    // A drive's root already ends with its separator.
    bool separated = n && out[n - 1] == '\\';

    while(*name)
    {
        while(*name == '\\' || *name == '/') name++;

        if(!*name) break;

        size_t length = strcspn(name, "\\/");

        if((length == 1 && name[0] == '.') || (length == 2 && name[0] == '.' && name[1] == '.')) return false;

        for(size_t i = 0; i < length; i++)
            if(name[i] == ':' || name[i] == '*' || name[i] == '?' || (unsigned char)name[i] < 0x20) return false;

        if(n + length + 2 > size) return false;

        if(!separated) out[n++] = '\\';

        memcpy(out + n, name, length);
        n += length;
        out[n] = '\0';
        name += length;
        separated = false;
    }

    return true;
}