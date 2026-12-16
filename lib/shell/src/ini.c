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
 * @file ini.c
 * @brief 4DOS.INI: reading its sections and directives, and the values they take.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include <shell/ini.h>

#define LINE_MAX 512

static bool same(const char *a, const char *b)
{
    for(; *a && *b; a++, b++)
        if(toupper((unsigned char)*a) != toupper((unsigned char)*b)) return false;

    return !*a && !*b;
}

void shell_ini_parse(const char *text, size_t length, shell_ini_directive directive, void *context)
{
    char     section[64] = "4DOS";
    char     line[LINE_MAX];
    unsigned number = 0;

    for(size_t at = 0; at < length;)
    {
        size_t end = at;

        while(end < length && text[end] != '\n') end++;

        size_t n = end - at < sizeof(line) ? end - at : sizeof(line) - 1;

        memcpy(line, text + at, n);
        line[n] = '\0';
        at      = end + 1;
        number++;

        // Blanks, the carriage return and a Ctrl-Z at the end go.
        while(n && (line[n - 1] == '\r' || line[n - 1] == ' ' || line[n - 1] == '\t' || line[n - 1] == 0x1A))
            line[--n] = '\0';

        char *start = line;

        while(*start == ' ' || *start == '\t') start++;

        if(!*start || *start == ';') continue;

        if(*start == '[')
        {
            char *close = strchr(start, ']');

            if(close)
            {
                size_t name =
                    (size_t)(close - start - 1) < sizeof(section) ? (size_t)(close - start - 1) : sizeof(section) - 1;

                memcpy(section, start + 1, name);
                section[name] = '\0';
            }

            continue;
        }

        char *equals   = strchr(start, '=');
        char *value    = equals ? equals + 1 : start + strlen(start);
        char *name_end = equals ? equals : value;

        while(name_end > start && (name_end[-1] == ' ' || name_end[-1] == '\t')) name_end--;

        *name_end = '\0';

        while(*value == ' ' || *value == '\t') value++;

        if(!directive(context, same(section, "4DOS") ? "4DOS" : section, start, value, number)) return;
    }
}

void shell_ini_uncomment(char *value)
{
    for(char *p = value; *p; p++)
        if(*p == ';' && p > value && (p[-1] == ' ' || p[-1] == '\t'))
        {
            p--;

            while(p > value && (p[-1] == ' ' || p[-1] == '\t')) p--;

            *p = '\0';
            return;
        }
}

bool shell_ini_bool(const char *value, bool *result)
{
    if(same(value, "YES") || same(value, "ON") || same(value, "1"))
        *result = true;
    else if(same(value, "NO") || same(value, "OFF") || same(value, "0"))
        *result = false;
    else
        return false;

    return true;
}

bool shell_ini_char(const char *value, char *result)
{
    if(!value[0]) return false;

    if(!value[1])
    {
        *result = value[0];
        return true;
    }

    // A number gives the character with that code.
    char *end;
    long  code = strtol(value, &end, 10);

    if(*end || code < 1 || code > 255) return false;

    *result = (char)code;
    return true;
}