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
 * @file options.c
 * @brief RBASIC.INI read and written: [Display] with QBasic's options, [Colors] with the syntax classes', [Help].
 */

#include "edit/options.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const rbe_class_keys[RBE_CLASSES] = {"Names",      "Keywords", "Types",   "Functions",
                                                 "Operators",  "Numbers",  "Strings", "Comments",
                                                 "Directives", "Labels",   "Errors"};

void rbe_options_default(rbe_options *o, const uint8_t *syntax, bool mono)
{
    memset(o, 0, sizeof(*o));
    o->normal          = mono ? 0x07 : 0x17;
    o->current         = mono ? 0x0F : 0x1F;
    o->breakpoint      = mono ? 0x70 : 0x47;
    o->highlight       = !mono;
    o->scroll_bars     = true;
    o->syntax_checking = true;
    o->tab_stops       = 8;

    for(int i = 0; i < RBE_CLASSES; i++) o->syntax[i] = mono ? 0x07 : syntax[i];
}

/** Whether @p len bytes at @p a spell @p b, whatever their case. */
static bool same(const char *a, size_t len, const char *b)
{
    if(strlen(b) != len) return false;

    for(size_t i = 0; i < len; i++)
        if(toupper((unsigned char)a[i]) != toupper((unsigned char)b[i])) return false;

    return true;
}

static bool yes(const char *value) { return same(value, strlen(value), "Yes") || same(value, strlen(value), "On"); }

static uint8_t colour(const char *value, uint8_t old)
{
    char         *end;
    unsigned long v = strtoul(value, &end, 16);

    return end != value && v <= 0xFF ? (uint8_t)v : old;
}

void rbe_options_parse(rbe_options *o, const char *text, size_t len)
{
    enum
    {
        NONE,
        DISPLAY,
        COLORS,
        HELP
    } section = NONE;

    for(size_t at = 0; at < len;)
    {
        size_t end = at;

        while(end < len && text[end] != '\n') end++;

        size_t      n    = end - at;
        const char *line = text + at;

        at = end + 1;

        while(n && (line[n - 1] == '\r' || line[n - 1] == ' ')) n--;
        while(n && *line == ' ')
        {
            line++;
            n--;
        }

        if(!n || *line == ';') continue;

        if(*line == '[')
        {
            section = same(line, n, "[Display]")  ? DISPLAY
                      : same(line, n, "[Colors]") ? COLORS
                      : same(line, n, "[Help]")   ? HELP
                                                  : NONE;
            continue;
        }

        const char *eq = memchr(line, '=', n);

        if(!eq) continue;

        size_t klen = (size_t)(eq - line);
        char   value[160];
        size_t vlen = n - klen - 1;

        if(vlen >= sizeof(value)) vlen = sizeof(value) - 1;

        memcpy(value, eq + 1, vlen);
        value[vlen] = '\0';

        if(section == DISPLAY)
        {
            if(same(line, klen, "Normal"))
                o->normal = colour(value, o->normal);
            else if(same(line, klen, "CurrentStatement"))
                o->current = colour(value, o->current);
            else if(same(line, klen, "Breakpoint"))
                o->breakpoint = colour(value, o->breakpoint);
            else if(same(line, klen, "ScrollBars"))
                o->scroll_bars = yes(value);
            else if(same(line, klen, "SyntaxChecking"))
                o->syntax_checking = yes(value);
            else if(same(line, klen, "Highlight"))
                o->highlight = yes(value);
            else if(same(line, klen, "TabStops") && atoi(value) >= 1 && atoi(value) <= 99)
                o->tab_stops = (unsigned)atoi(value);
        }
        else if(section == COLORS)
        {
            for(int i = 0; i < RBE_CLASSES; i++)
                if(same(line, klen, rbe_class_keys[i])) o->syntax[i] = colour(value, o->syntax[i]);
        }
        else if(section == HELP && same(line, klen, "Path"))
            snprintf(o->help_path, sizeof(o->help_path), "%s", value);
    }
}

size_t rbe_options_format(const rbe_options *o, char *buf, size_t size)
{
    size_t n = 0;

#define PUT(...) n += (size_t)snprintf(buf + (n < size ? n : size), n < size ? size - n : 0, __VA_ARGS__)

    PUT("[Display]\r\nNormal=%02X\r\nCurrentStatement=%02X\r\nBreakpoint=%02X\r\n", o->normal, o->current,
        o->breakpoint);
    PUT("ScrollBars=%s\r\nTabStops=%u\r\nSyntaxChecking=%s\r\nHighlight=%s\r\n", o->scroll_bars ? "Yes" : "No",
        o->tab_stops, o->syntax_checking ? "Yes" : "No", o->highlight ? "Yes" : "No");
    PUT("[Colors]\r\n");

    for(int i = 0; i < RBE_CLASSES; i++) PUT("%s=%02X\r\n", rbe_class_keys[i], o->syntax[i]);

    PUT("[Help]\r\nPath=%s\r\n", o->help_path);

#undef PUT

    return n;
}