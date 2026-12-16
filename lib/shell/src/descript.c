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
 * @file descript.c
 * @brief DESCRIPT.ION: the descriptions of a directory's files, kept in a file of the directory.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include <shell/descript.h>

/** The name at the start of a line: where it is, how long, and where the description starts. */
static bool entry(const char *line, size_t length, const char **name, size_t *name_length, const char **description)
{
    size_t i = 0;

    while(i < length && (line[i] == ' ' || line[i] == '\t')) i++;

    if(i == length) return false;

    if(line[i] == '"')
    {
        size_t close = i + 1;

        while(close < length && line[close] != '"') close++;

        *name        = line + i + 1;
        *name_length = close - i - 1;
        i            = close < length ? close + 1 : close;
    }
    else
    {
        size_t start = i;

        while(i < length && line[i] != ' ' && line[i] != '\t' && line[i] != ',') i++;

        *name        = line + start;
        *name_length = i - start;
    }

    while(i < length && (line[i] == ' ' || line[i] == '\t' || line[i] == ',')) i++;

    *description = line + i;

    return *name_length > 0;
}

static bool same_name(const char *a, size_t length, const char *b)
{
    if(strlen(b) != length) return false;

    for(size_t i = 0; i < length; i++)
        if(toupper((unsigned char)a[i]) != toupper((unsigned char)b[i])) return false;

    return true;
}

/** The end of the line starting at @p at, without its CR LF, and where the next starts. */
static size_t line_end(const char *text, size_t length, size_t at, size_t *next)
{
    size_t end = at;

    while(end < length && text[end] != '\n' && text[end] != 0x1A) end++;

    *next = end < length && text[end] == '\n' ? end + 1 : length;

    if(end > at && text[end - 1] == '\r') end--;

    return end;
}

bool shell_description_find(const char *text, size_t length, const char *name, char *out, size_t size)
{
    for(size_t at = 0, next; at < length; at = next)
    {
        size_t      end = line_end(text, length, at, &next);
        const char *entry_name, *description;
        size_t      name_length;

        if(entry(text + at, end - at, &entry_name, &name_length, &description) &&
           same_name(entry_name, name_length, name))
        {
            size_t n = (size_t)(text + end - description);

            if(n >= size) n = size - 1;

            memcpy(out, description, n);
            out[n] = '\0';
            return true;
        }
    }

    return false;
}

bool shell_description_set(const char *text, size_t length, const char *name, const char *description, char **result,
                           size_t *result_length)
{
    size_t name_length = strlen(name), description_length = description ? strlen(description) : 0;
    char  *out    = malloc(length + name_length + description_length + 8);
    size_t used   = 0;
    bool   quoted = strpbrk(name, " \t,") != NULL;

    if(!out) return false;

    // Every other line stays as it was; the file's line for the name goes.
    for(size_t at = 0, next; at < length; at = next)
    {
        size_t      end = line_end(text, length, at, &next);
        const char *entry_name, *entry_description;
        size_t      entry_length;

        if(entry(text + at, end - at, &entry_name, &entry_length, &entry_description) &&
           same_name(entry_name, entry_length, name))
            continue;

        if(end == at) continue;

        memcpy(out + used, text + at, end - at);
        used += end - at;
        out[used++] = '\r';
        out[used++] = '\n';
    }

    if(description_length)
    {
        if(quoted) out[used++] = '"';

        memcpy(out + used, name, name_length);
        used += name_length;

        if(quoted) out[used++] = '"';

        out[used++] = ' ';
        memcpy(out + used, description, description_length);
        used += description_length;
        out[used++] = '\r';
        out[used++] = '\n';
    }

    *result        = out;
    *result_length = used;

    return true;
}