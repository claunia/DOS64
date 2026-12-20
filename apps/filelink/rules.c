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
 * @file rules.c
 * @brief FILELINK's rules for names, dates and ports.
 */

#include "rules.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint16_t fl_pack_date(unsigned year, unsigned month, unsigned day)
{
    if(year < 1980) return 0x21;  // 1-1-80, the first day DOS knows.

    return (uint16_t)((year - 1980) << 9 | month << 5 | day);
}

uint16_t fl_pack_time(unsigned hour, unsigned minute, unsigned second)
{ return (uint16_t)(hour << 11 | minute << 5 | second / 2); }

static bool leap(unsigned year) { return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0); }

bool fl_parse_date(const char *text, int order, uint16_t *packed)
{
    unsigned long n[3];
    const char   *p = text;
    int           digits[3];

    for(int i = 0; i < 3; i++)
    {
        if(i && (*p == '/' || *p == '.' || *p == '-'))
            p++;
        else if(i)
            return false;

        if(!isdigit((unsigned char)*p)) return false;

        char *end;

        n[i]      = strtoul(p, &end, 10);
        digits[i] = (int)(end - p);
        p         = end;
    }

    if(*p) return false;

    int           y    = order == FL_DATE_YMD ? 0 : 2;
    int           m    = order == FL_DATE_DMY ? 1 : order == FL_DATE_YMD ? 1 : 0;
    int           d    = order == FL_DATE_DMY ? 0 : order == FL_DATE_YMD ? 2 : 1;
    unsigned long year = n[y], month = n[m], day = n[d];

    if(digits[y] <= 2) year += year >= 80 ? 1900 : 2000;

    static const unsigned char days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    if(year < 1980 || year > 2099 || month < 1 || month > 12 || day < 1) return false;

    if(day > days[month - 1] + (month == 2 && leap((unsigned)year))) return false;

    *packed = fl_pack_date((unsigned)year, (unsigned)month, (unsigned)day);
    return true;
}

bool fl_wild(const char *name) { return strpbrk(name, "*?") != NULL; }

/** One part of a name, its base or its extension, renamed by the pattern's part. */
static size_t rename_part(const char *pattern, size_t pattern_length, const char *part, size_t part_length, char *out,
                          size_t room)
{
    size_t n = 0;

    for(size_t i = 0, at = 0; i < pattern_length && n < room; i++)
    {
        char c = pattern[i];

        if(c == '*')
        {
            while(at < part_length && n < room) out[n++] = part[at++];

            break;
        }

        if(c == '?')
        {
            if(at < part_length) out[n++] = part[at];
        }
        else
            out[n++] = c;

        at++;
    }

    return n;
}

void fl_rename(const char *pattern, const char *name, char *out, size_t size)
{
    if(!size) return;

    if(!*pattern || !strcmp(pattern, "*.*") || !strcmp(pattern, "*"))
    {
        snprintf(out, size, "%s", name);
        return;
    }

    const char *pattern_dot = strchr(pattern, '.'), *name_dot = strchr(name, '.');
    size_t      pattern_base = pattern_dot ? (size_t)(pattern_dot - pattern) : strlen(pattern);
    size_t      name_base    = name_dot ? (size_t)(name_dot - name) : strlen(name);
    size_t      n            = rename_part(pattern, pattern_base, name, name_base, out, size - 1);

    if(pattern_dot)
    {
        const char *extension = name_dot ? name_dot + 1 : "";
        char        renamed[16];
        size_t length = rename_part(pattern_dot + 1, strlen(pattern_dot + 1), extension, strlen(extension), renamed,
                                    sizeof(renamed));

        // A name without an extension is not left with a dot.
        if(length && n + 1 < size)
        {
            out[n++] = '.';

            for(size_t i = 0; i < length && n + 1 < size; i++) out[n++] = renamed[i];
        }
    }

    out[n] = '\0';
}

const char *fl_below(const char *root, const char *directory)
{
    size_t length = strlen(root);

    if(strlen(directory) <= length) return "";

    directory += length;
    return *directory == '\\' ? directory + 1 : directory;
}

bool fl_newer(uint16_t date, uint16_t time, uint16_t old_date, uint16_t old_time)
{ return date > old_date || (date == old_date && time > old_time); }

bool fl_baud(unsigned long *baud)
{
    static const unsigned long short_names[][2] = {
        {115, 115200},
        { 57,  57600},
        { 38,  38400},
        { 19,  19200},
        { 96,   9600},
        { 48,   4800},
        { 24,   2400},
        { 12,   1200},
        { 60,    600},
        { 30,    300},
        { 15,    150},
        { 11,    110}
    };
    static const unsigned long speeds[] = {110, 150, 300, 600, 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200};

    for(size_t i = 0; i < sizeof(short_names) / sizeof(short_names[0]); i++)
        if(*baud == short_names[i][0]) *baud = short_names[i][1];

    for(size_t i = 0; i < sizeof(speeds) / sizeof(speeds[0]); i++)
        if(*baud == speeds[i]) return true;

    return false;
}

int fl_parse_port(const char *text, unsigned *port, unsigned long *baud)
{
    if(toupper((unsigned char)text[0]) != 'C' || toupper((unsigned char)text[1]) != 'O' ||
       toupper((unsigned char)text[2]) != 'M' || text[3] < '1' || text[3] > '4')
        return 0;

    if(!text[4])
    {
        *port = (unsigned)(text[3] - '0');
        return 1;
    }

    if(text[4] != ':') return 0;

    *port = (unsigned)(text[3] - '0');

    if(!text[5]) return 1;

    char         *end;
    unsigned long value = strtoul(text + 5, &end, 10);

    if(*end || !isdigit((unsigned char)text[5]) || !fl_baud(&value)) return -1;

    *baud = value;
    return 1;
}

void fl_thousands(uint64_t value, char separator, char *out, size_t size)
{
    char   digits[32];
    int    count = snprintf(digits, sizeof(digits), "%llu", (unsigned long long)value);
    size_t n     = 0;

    for(int i = 0; i < count && n + 1 < size; i++)
    {
        if(i && (count - i) % 3 == 0 && separator && n + 2 < size) out[n++] = separator;

        out[n++] = digits[i];
    }

    out[n] = '\0';
}