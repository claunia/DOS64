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
 * @file config.c
 * @brief CONFIG.SYS's DEVICE lines: finding them, taking one out and adding one (D176).
 *
 * DEVICE= and DEVICEHIGH= lines, with MS-DOS 6's ? that asks before the line runs, name a driver by its path, its
 * arguments after it. A line that gives an /IO: port names an ISA card, which nothing detects, so it is the user's to
 * keep. A new line goes at the end of the file; with a boot menu's blocks, in a [COMMON] block there, which every
 * choice runs.
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "installhw.h"

/** Whether the text at @p p starts with @p word, without regard to case. */
static bool starts(const char *p, const char *end, const char *word)
{
    for(; *word; p++, word++)
        if(p >= end || toupper((unsigned char)*p) != *word) return false;

    return true;
}

/** The end of the line starting at @p at, before its CR and LF. */
static size_t line_end(const char *text, size_t length, size_t at)
{
    while(at < length && text[at] != '\n' && text[at] != '\r') at++;

    return at;
}

/** Where the line after the one ending at @p end starts. */
static size_t next_line(const char *text, size_t length, size_t end)
{
    if(end < length && text[end] == '\r') end++;

    if(end < length && text[end] == '\n') end++;

    return end;
}

/** Whether the line @p p .. @p end is a DEVICE line, and its driver's name and whether it is the user's. */
static bool device_line(const char *p, const char *end, config_device *out)
{
    while(p < end && (*p == ' ' || *p == '\t')) p++;

    if(starts(p, end, "DEVICEHIGH"))
        p += 10;
    else if(starts(p, end, "HIDEVICE"))
        p += 8;
    else if(starts(p, end, "DEVICE"))
        p += 6;
    else
        return false;

    while(p < end && (*p == ' ' || *p == '\t' || *p == '?')) p++;

    if(p >= end || *p != '=') return false;

    p++;

    // DEVICEHIGH's and HIDEVICE's own SIZE= and /L: options come before the path.
    for(;;)
    {
        while(p < end && (*p == ' ' || *p == '\t')) p++;

        if(p < end && (starts(p, end, "SIZE=") || starts(p, end, "/L:") || starts(p, end, "/S")))
            while(p < end && *p != ' ' && *p != '\t') p++;
        else
            break;
    }

    const char *path = p;

    while(p < end && *p != ' ' && *p != '\t' && *p != '/') p++;

    const char *name = path;

    for(const char *q = path; q < p; q++)
        if(*q == '\\' || *q == ':') name = q + 1;

    size_t n = (size_t)(p - name);

    if(!n || n >= sizeof(out->driver)) return false;

    for(size_t i = 0; i < n; i++) out->driver[i] = (char)toupper((unsigned char)name[i]);

    out->driver[n] = '\0';
    out->manual    = false;

    for(const char *q = p; q + 3 < end; q++)
        if(q[0] == '/' && toupper((unsigned char)q[1]) == 'I' && toupper((unsigned char)q[2]) == 'O' && q[3] == ':')
            out->manual = true;

    return true;
}

unsigned config_devices(const char *text, size_t length, config_device *out, unsigned max)
{
    unsigned count = 0, line = 0;

    for(size_t at = 0; at < length && count < max; line++)
    {
        size_t end = line_end(text, length, at);

        if(device_line(text + at, text + end, &out[count]))
        {
            out[count].line = line;
            count++;
        }

        at = next_line(text, length, end);
    }

    return count;
}

static bool append(char *out, size_t size, size_t *used, const char *text, size_t length)
{
    if(*used + length > size) return false;

    memcpy(out + *used, text, length);
    *used += length;
    return true;
}

bool config_remove_line(const char *text, size_t length, unsigned line, char *out, size_t size, size_t *written)
{
    size_t used = 0, at = 0;

    for(unsigned n = 0; at < length; n++)
    {
        size_t next = next_line(text, length, line_end(text, length, at));

        if(n != line && !append(out, size, &used, text + at, next - at)) return false;

        at = next;
    }

    *written = used;
    return true;
}

bool config_add_line(const char *text, size_t length, const char *line, char *out, size_t size, size_t *written)
{
    // The last block's header, if the file has a boot menu's blocks.
    bool blocks = false, common = false;

    for(size_t at = 0; at < length;)
    {
        size_t      end = line_end(text, length, at);
        const char *p   = text + at;

        while(p < text + end && (*p == ' ' || *p == '\t')) p++;

        if(p < text + end && *p == '[')
        {
            blocks = true;
            common = starts(p, text + end, "[COMMON]");
        }

        at = next_line(text, length, end);
    }

    size_t used    = 0;
    bool   unended = length && text[length - 1] != '\n';
    char   added[300];
    int    n = snprintf(added, sizeof(added), "%s%s\r\n", blocks && !common ? "[COMMON]\r\n" : "", line);

    if(n < 0 || (size_t)n >= sizeof(added)) return false;

    if(!append(out, size, &used, text, length) || !append(out, size, &used, "\r\n", unended ? 2 : 0) ||
       !append(out, size, &used, added, (size_t)n))
        return false;

    *written = used;
    return true;
}