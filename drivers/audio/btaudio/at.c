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
 * @file at.c
 * @brief AT commands over RFCOMM, as the hands-free and headset profiles carry them (D383).
 */

#include "at.h"

void at_reader_init(at_reader *r)
{
    r->length   = 0;
    r->dropping = false;
}

void at_feed(at_reader *r, const uint8_t *data, size_t length, at_line_function function, void *context)
{
    for(size_t i = 0; i < length; i++)
    {
        uint8_t c = data[i];

        if(c == '\r')
        {
            if(!r->dropping && r->length)
            {
                r->line[r->length] = 0;
                function(context, r->line);
            }

            r->length   = 0;
            r->dropping = false;
            continue;
        }

        // A line feed after the carriage return, or before the command, as some devices send it, is no part of it.
        if(c == '\n' || r->dropping || (!r->length && c == ' ')) continue;

        if(r->length >= AT_LINE_MAX)
        {
            r->dropping = true;
            continue;
        }

        r->line[r->length++] = (char)c;
    }
}

static char upper(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c; }

static bool name_char(char c) { return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '%'; }

bool at_parse(const char *line, at_command *out)
{
    if(upper(line[0]) != 'A' || upper(line[1]) != 'T') return false;

    const char *p = line + 2;
    size_t      n = 0;

    *out = (at_command){.kind = AT_ACTION, .arguments = ""};

    if(*p == '+' || *p == '&' || *p == '%')
    {
        out->name[n++] = *p++;

        while(name_char(upper(*p)) && n < AT_NAME_MAX) out->name[n++] = upper(*p++);

        out->name[n] = 0;

        if(n < 2) return false;

        if(p[0] == '=' && p[1] == '?')
            out->kind = AT_TEST;
        else if(p[0] == '=')
        {
            out->kind      = AT_SET;
            out->arguments = p + 1;
        }
        else if(p[0] == '?')
            out->kind = AT_READ;
        else if(p[0])
            return false;

        return true;
    }

    // A basic command: its letter, then what it takes as it is ("D1234;", "A").
    if(!(upper(*p) >= 'A' && upper(*p) <= 'Z')) return false;

    out->name[0]   = upper(*p);
    out->name[1]   = 0;
    out->arguments = p + 1;
    return true;
}

bool at_number(const char *arguments, int index, long *value)
{
    const char *p = arguments;

    for(int i = 0; i < index; p++)
    {
        if(!*p) return false;

        if(*p == ',') i++;
    }

    while(*p == ' ') p++;

    bool negative = *p == '-';

    if(negative || *p == '+') p++;

    if(*p < '0' || *p > '9') return false;

    long v = 0;

    while(*p >= '0' && *p <= '9' && v < 100000000) v = v * 10 + (*p++ - '0');

    while(*p == ' ') p++;

    if(*p && *p != ',') return false;

    *value = negative ? -v : v;
    return true;
}

size_t at_answer(char *out, size_t room, const char *text)
{
    size_t n = 0;

    while(text[n]) n++;

    if(n + 5 > room) return 0;

    out[0] = '\r';
    out[1] = '\n';

    for(size_t i = 0; i < n; i++) out[2 + i] = text[i];

    out[n + 2] = '\r';
    out[n + 3] = '\n';
    out[n + 4] = 0;
    return n + 4;
}

size_t at_answer_number(char *out, size_t room, const char *name, long value)
{
    char   text[AT_NAME_MAX + 24];
    size_t n = 0;

    while(name[n] && n < AT_NAME_MAX) text[n] = name[n], n++;

    text[n++] = '=';

    if(value < 0)
    {
        text[n++] = '-';
        value     = -value;
    }

    char   digits[20];
    size_t d = 0;

    do digits[d++] = (char)('0' + value % 10);
    while((value /= 10) && d < sizeof(digits));

    while(d) text[n++] = digits[--d];

    text[n] = 0;
    return at_answer(out, room, text);
}