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
 * @file settings.c
 * @brief PMSET's switches, and CONFIG.SYS's POWERSAVE line it writes (D406).
 */

#include "settings.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** Whether @p length bytes at @p text are @p word, in any case. */
static bool word_is(const char *text, size_t length, const char *word)
{
    if(strlen(word) != length) return false;

    for(size_t i = 0; i < length; i++)
        if(toupper((unsigned char)text[i]) != word[i]) return false;

    return true;
}

bool pmset_parse_time(const char *text, unsigned *minutes)
{
    if(word_is(text, strlen(text), "OFF"))
    {
        *minutes = 0;
        return true;
    }

    unsigned value = 0;

    if(!*text) return false;

    for(; *text; text++)
    {
        if(!isdigit((unsigned char)*text)) return false;

        value = value * 10 + (unsigned)(*text - '0');

        if(value > PMSET_MOST) return false;
    }

    *minutes = value;
    return true;
}

pmset_result pmset_switch(const char *argument, pmset_minutes *minutes)
{
    static const char *const names[4]  = {"DISK", "MONITOR", "SLEEP", "OFF"};
    unsigned                *fields[4] = {&minutes->disk, &minutes->monitor, &minutes->sleep, &minutes->off};

    if(argument[0] != '/') return PMSET_BAD_SWITCH;

    const char *name   = argument + 1;
    const char *colon  = strchr(name, ':');
    size_t      length = colon ? (size_t)(colon - name) : strlen(name);

    for(int i = 0; i < 4; i++)
        if(word_is(name, length, names[i]))
            return colon && pmset_parse_time(colon + 1, fields[i]) ? PMSET_OK : PMSET_BAD_TIME;

    return PMSET_BAD_SWITCH;
}

void pmset_line(const pmset_minutes *minutes, char *out, size_t size)
{
    static const char *const names[4]  = {"DISK", "MONITOR", "SLEEP", "OFF"};
    unsigned                 values[4] = {minutes->disk, minutes->monitor, minutes->sleep, minutes->off};
    size_t                   at        = 0;

    out[0] = '\0';

    for(int i = 0; i < 4; i++)
    {
        if(!values[i]) continue;

        int n = snprintf(out + at, size - at, "%s%s:%u", at ? "," : "POWERSAVE=", names[i], values[i]);

        if(n < 0 || (size_t)n >= size - at) return;

        at += (size_t)n;
    }
}

/** A line of the text, without its end. */
typedef struct
{
    const char *text;
    size_t      length;
} line_span;

static size_t skip_blanks(const char *text, size_t length, size_t at)
{
    while(at < length && (text[at] == ' ' || text[at] == '\t')) at++;

    return at;
}

/** Whether a line starts a block, [name]; @p common tells whether it is [COMMON]. */
static bool block_header(line_span line, bool *common)
{
    size_t at = skip_blanks(line.text, line.length, 0);

    if(at >= line.length || line.text[at] != '[') return false;

    const char *close = memchr(line.text + at, ']', line.length - at);

    if(!close) return false;

    size_t name = skip_blanks(line.text, line.length, at + 1), end = (size_t)(close - line.text);

    while(end > name && (line.text[end - 1] == ' ' || line.text[end - 1] == '\t')) end--;

    *common = word_is(line.text + name, end - name, "COMMON");
    return true;
}

/** Whether a line sets POWERSAVE: POWERSAVE=, POWERSAVE ..., POWERSAVE?= or ?POWERSAVE=. */
static bool powersave_line(line_span line)
{
    size_t at = skip_blanks(line.text, line.length, 0);

    if(at < line.length && line.text[at] == '?') at++;

    static const char word[] = "POWERSAVE";

    if(line.length - at < sizeof(word) - 1 || !word_is(line.text + at, sizeof(word) - 1, word)) return false;

    at += sizeof(word) - 1;
    return at == line.length || line.text[at] == '=' || line.text[at] == ' ' || line.text[at] == '\t' ||
           line.text[at] == '?';
}

char *pmset_edit_config(const char *text, size_t length, const char *line, size_t *out_length, bool *overridden)
{
    // The lines, and the file's ends of lines.
    size_t count = 0;

    for(size_t i = 0; i < length; i++)
        if(text[i] == '\n') count++;

    line_span *lines = malloc((count + 2) * sizeof(*lines));

    if(!lines) return NULL;

    count = 0;

    for(size_t at = 0; at < length;)
    {
        const char *end  = memchr(text + at, '\n', length - at);
        size_t      stop = end ? (size_t)(end - text) : length;
        size_t      cut  = stop > at && text[stop - 1] == '\r' ? stop - 1 : stop;

        lines[count++] = (line_span){text + at, cut - at};
        at             = end ? stop + 1 : length;
    }

    // DOS's ends of lines, unless the file has only Unix's.
    const char *eol       = memchr(text, '\n', length) && !memchr(text, '\r', length) ? "\n" : "\r\n";
    bool        last_ends = !length || text[length - 1] == '\n';

    // Which lines set POWERSAVE where every item runs, and where the first block starts.
    bool   common      = true, header_common;
    long   last        = -1;
    size_t first_block = count;

    *overridden = false;

    for(size_t i = 0; i < count; i++)
        if(block_header(lines[i], &header_common))
        {
            if(first_block == count) first_block = i;

            common = header_common;
        }
        else if(powersave_line(lines[i]))
        {
            if(common)
                last = (long)i;
            else
                *overridden = true;
        }

    size_t line_length = strlen(line), size = length * 2 + line_length + 8;
    char  *out = malloc(size);

    if(!out)
    {
        free(lines);
        return NULL;
    }

    size_t at        = 0;
    bool   insert    = last < 0 && line_length;
    size_t insert_at = first_block;

    common = true;

    for(size_t i = 0; i <= count; i++)
    {
        if(insert && i == insert_at)
        {
            // Added at the end of a file whose last line has no end, that line gets one first.
            if(i == count && count && !last_ends)
            {
                memcpy(out + at, eol, strlen(eol));
                at += strlen(eol);
            }

            memcpy(out + at, line, line_length);
            at += line_length;
            memcpy(out + at, eol, strlen(eol));
            at += strlen(eol);
        }

        if(i == count) break;

        if(block_header(lines[i], &header_common)) common = header_common;

        if(common && powersave_line(lines[i]))
        {
            if((long)i != last || !line_length) continue;

            memcpy(out + at, line, line_length);
            at += line_length;
        }
        else
        {
            memcpy(out + at, lines[i].text, lines[i].length);
            at += lines[i].length;
        }

        if(i + 1 < count || last_ends)
        {
            memcpy(out + at, eol, strlen(eol));
            at += strlen(eol);
        }
    }

    free(lines);
    *out_length = at;
    return out;
}