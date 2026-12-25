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
 * @file country.c
 * @brief COMMAND.COM's view of the country: how dates, times and numbers are written.
 *
 * As in 4DOS, DIR, DATE, TIME, %_DATE, %_TIME and the date functions follow the country set with COUNTRY= (or
 * COUNTRY and CHCP afterwards): the order of the date and its separators, the time separator, and the thousands and
 * decimal separators unless DecimalChar and ThousandsChar choose them. Times are 24-hour ones, as with 4DOS's AmPm=No.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <nls/codepage.h>
#include <nls/dbcsfile.h>
#include <shell/encoding.h>
#include <shell/functions.h>

#include "command.h"

const dos64_country_info *country(void)
{
    static dos64_country_info info;

    if(dos64_syscall(DOS64_SYS_NLS_COUNTRY_INFO, 0, 0, (uint64_t)&info, 0, 0, 0) < 0)
    {
        // A kernel without national language support: the United States.
        memset(&info, 0, sizeof(info));
        info.country  = 1;
        info.codepage = 437;
        strcpy(info.info.currency, "$");
        strcpy(info.info.thousands, ",");
        strcpy(info.info.decimal, ".");
        strcpy(info.info.date_separator, "-");
        strcpy(info.info.time_separator, ":");
        strcpy(info.info.list_separator, ",");
    }

    shell_date_order     = info.info.date_format;
    shell_date_separator = info.info.date_separator[0];

    return &info;
}

/** The active code page's table; NULL for code page 437 or one lib/nls lacks, which read as 437. */
static const nls_codepage *active_codepage(void)
{
    int64_t active = dos64_syscall(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0);

    return active > 0 ? nls_codepage_find((uint16_t)active) : NULL;
}

void line_to_utf8(char *line, size_t size)
{
    size_t length = strlen(line);

    if(!size || shell_is_utf8(line, length)) return;

    char *converted = malloc(size);

    if(!converted) return;

    shell_line_to_utf8(line, length, active_codepage(), converted, size);
    memcpy(line, converted, strlen(converted) + 1);
    free(converted);
}

char *text_to_utf8(char *text, size_t *length)
{
    if(!text || shell_is_utf8(text, *length)) return text;

    size_t converted_length;
    char  *converted = shell_text_to_utf8(text, *length, active_codepage(), &converted_length);

    if(!converted) return text;

    free(text);
    *length = converted_length;
    return converted;
}

/** The active code page, for what listings show; its pairs loaded when it is a double-byte one. */
static const nls_codepage *listing_codepage(void)
{
    int64_t             active   = dos64_syscall(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0);
    const nls_codepage *codepage = nls_codepage_find(active > 0 ? (uint16_t)active : 437);

    // A double-byte code page's pairs are in DBCS.SYS, in \DOS64 on the drive COMMAND.COM was started from.
    if(nls_codepage_is_dbcs(codepage) && !nls_dbcs_registered(codepage->number))
    {
        const char *comspec = getenv("COMSPEC");
        char        path[16];

        if(comspec && comspec[0] && comspec[1] == ':')
        {
            snprintf(path, sizeof(path), "%c:\\DOS64\\DBCS.SYS", comspec[0]);
            nls_dbcs_load(path, codepage->number);
        }
    }

    return codepage;
}

const char *listed_name(const dos64_find_data *data)
{ return shell_listed_name(data->name, data->short_name, listing_codepage()); }

const char *listed_path(const char *path, char *out, size_t size)
{
    char long_path[PATH_BYTES], short_path[PATH_BYTES];

    if(dos64_truename(path, long_path, sizeof(long_path)) < 0)
    {
        snprintf(out, size, "%s", path);
        return out;
    }

    bool has_short = dos64_short_name(path, short_path, sizeof(short_path)) >= 0;

    shell_listed_path(long_path, has_short ? short_path : NULL, listing_codepage(), out, size);
    return out;
}

char decimal_separator(void)
{
    if(shell.decimal_char) return shell.decimal_char;

    char c = country()->info.decimal[0];

    return c ? c : '.';
}

char thousands_separator(void)
{
    if(shell.thousands_char) return shell.thousands_char;

    char c = country()->info.thousands[0];

    return c ? c : ',';
}

void format_date(unsigned year, unsigned month, unsigned day, bool four_digit_year, bool blank, char *out, size_t size)
{
    const dos64_country_info *c         = country();
    char                      separator = c->info.date_separator[0] ? c->info.date_separator[0] : '-';
    unsigned                  y         = four_digit_year ? year : year % 100;
    int                       width     = four_digit_year ? 4 : 2;
    const char               *first     = blank ? "%2u" : "%02u";
    char                      pattern[32];

    switch(c->info.date_format)
    {
        case DOS64_DATE_DMY:
            snprintf(pattern, sizeof(pattern), "%s%%c%%02u%%c%%0*u", first);
            snprintf(out, size, pattern, day, separator, month, separator, width, y);
            break;
        case DOS64_DATE_YMD:
            snprintf(out, size, "%0*u%c%02u%c%02u", width, y, separator, month, separator, day);
            break;
        default:
            snprintf(pattern, sizeof(pattern), "%s%%c%%02u%%c%%0*u", first);
            snprintf(out, size, pattern, month, separator, day, separator, width, y);
            break;
    }
}

void format_time(unsigned hour, unsigned minute, int seconds, bool blank, char *out, size_t size)
{
    char separator = country()->info.time_separator[0];

    if(!separator) separator = ':';

    if(seconds < 0)
        snprintf(out, size, blank ? "%2u%c%02u" : "%02u%c%02u", hour, separator, minute);
    else
        snprintf(out, size, blank ? "%2u%c%02u%c%02d" : "%02u%c%02u%c%02d", hour, separator, minute, separator,
                 seconds);
}

void date_pattern(char *out, size_t size)
{
    const dos64_country_info *c         = country();
    char                      separator = c->info.date_separator[0] ? c->info.date_separator[0] : '-';

    switch(c->info.date_format)
    {
        case DOS64_DATE_DMY:
            snprintf(out, size, "dd%cmm%cyy", separator, separator);
            break;
        case DOS64_DATE_YMD:
            snprintf(out, size, "yy%cmm%cdd", separator, separator);
            break;
        default:
            snprintf(out, size, "mm%cdd%cyy", separator, separator);
            break;
    }
}