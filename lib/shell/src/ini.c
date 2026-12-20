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
 * @brief INI files, 4DOS.INI among them: reading their sections and directives and the values they take, and setting
 * a key in their text.
 */

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <shell/ini.h>

#define LINE_MAX 512

bool shell_ini_same(const char *a, const char *b)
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

        if(!directive(context, shell_ini_same(section, "4DOS") ? "4DOS" : section, start, value, number)) return;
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
    if(shell_ini_same(value, "YES") || shell_ini_same(value, "ON") || shell_ini_same(value, "1"))
        *result = true;
    else if(shell_ini_same(value, "NO") || shell_ini_same(value, "OFF") || shell_ini_same(value, "0"))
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

/// Writing.

/** Copies @p length bytes at @p text into @p out, its blanks at both ends left out. */
static void trimmed(const char *text, size_t length, char *out, size_t size)
{
    while(length && (*text == ' ' || *text == '\t')) text++, length--;

    while(length && (text[length - 1] == ' ' || text[length - 1] == '\t')) length--;

    if(length >= size) length = size - 1;

    memcpy(out, text, length);
    out[length] = '\0';
}

static bool append(char *out, size_t size, size_t *used, const char *text, size_t length)
{
    if(*used + length > size) return false;

    memcpy(out + *used, text, length);
    *used += length;
    return true;
}

size_t shell_ini_set(const char *text, size_t length, const char *section, const char *key, const char *value,
                     bool spaced, char *out, size_t size)
{
    // The key's line, and the last line of the section that is not blank: its header when it has no keys.
    size_t found = SIZE_MAX, found_next = 0, last = SIZE_MAX;
    char   current[64] = "", line[1024], name[128];
    bool   in          = false;

    for(size_t at = 0; at < length;)
    {
        size_t end = at, next;

        while(end < length && text[end] != '\n' && text[end] != '\r') end++;

        next = end;

        if(next < length && text[next] == '\r') next++;

        if(next < length && text[next] == '\n') next++;

        trimmed(text + at, end - at, line, sizeof(line));

        if(line[0] == '[')
        {
            char *close = strchr(line, ']');

            current[0] = '\0';

            if(close) trimmed(line + 1, (size_t)(close - line - 1), current, sizeof(current));

            in = shell_ini_same(current, section);
        }
        else if(in && found == SIZE_MAX && line[0] != ';' && line[0] != '#' && strchr(line, '='))
        {
            trimmed(line, (size_t)(strchr(line, '=') - line), name, sizeof(name));

            if(shell_ini_same(name, key))
            {
                found      = at;
                found_next = next;
            }
        }

        if(in && line[0]) last = next;

        at = next;
    }

    char   entry[1024];
    size_t n    = value ? (size_t)snprintf(entry, sizeof(entry), spaced ? "%s = %s\r\n" : "%s=%s\r\n", key, value) : 0;
    size_t used = 0;

    if(n >= sizeof(entry)) return 0;

    // Replaced or removed in its place.
    if(found != SIZE_MAX)
        return append(out, size, &used, text, found) && append(out, size, &used, entry, n) &&
                       append(out, size, &used, text + found_next, length - found_next)
                   ? used
                   : 0;

    if(!value) return append(out, size, &used, text, length) ? used : 0;

    // Added after the section's last line, or in a section of its own at the end.
    bool        in_section = last != SIZE_MAX;
    size_t      split      = in_section ? last : length;
    bool        unended    = split && text[split - 1] != '\n';
    char        header[96] = "";
    const char *blank      = length && !in_section ? "\r\n" : "";

    if(!in_section) snprintf(header, sizeof(header), "%s[%s]\r\n", blank, section);

    return append(out, size, &used, text, split) && append(out, size, &used, "\r\n", unended ? 2 : 0) &&
                   append(out, size, &used, header, strlen(header)) && append(out, size, &used, entry, n) &&
                   append(out, size, &used, text + split, length - split)
               ? used
               : 0;
}