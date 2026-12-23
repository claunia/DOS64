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
 * @brief BTCOM.SYS's command line (D385).
 */

#include "config.h"

static char upper(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c; }

static bool blank(char c) { return c == ' ' || c == '\t'; }

static int hex(char c)
{
    if(c >= '0' && c <= '9') return c - '0';

    c = upper(c);

    return c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/** Whether the word at @p p, @p length characters, is @p word, without regard to case. */
static bool is(const char *p, int length, const char *word)
{
    int i = 0;

    for(; i < length && word[i]; i++)
        if(upper(p[i]) != word[i]) return false;

    return i == length && !word[i];
}

static bool fail(btcom_config *out, int error, const char *where)
{
    out->error = error;
    out->where = where;

    return false;
}

/** A decimal number of @p length characters, or -1. */
static long number(const char *p, int length)
{
    long value = 0;

    if(length <= 0 || length > 5) return -1;

    for(int i = 0; i < length; i++)
    {
        if(p[i] < '0' || p[i] > '9') return -1;

        value = value * 10 + (p[i] - '0');
    }

    return value;
}

/** A port, COMn=..., of @p length characters. */
static bool port(btcom_config *out, const char *p, int length)
{
    int equals = 0;

    while(equals < length && p[equals] != '=') equals++;

    if(equals == length) return fail(out, BTCOM_CONFIG_SYNTAX, p);

    if(equals != 4 || upper(p[0]) != 'C' || upper(p[1]) != 'O' || upper(p[2]) != 'M' || p[3] < '2' || p[3] > '9')
        return fail(out, BTCOM_CONFIG_NAME, p);

    for(int i = 0; i < out->count; i++)
        if(out->ports[i].name[3] == p[3]) return fail(out, BTCOM_CONFIG_DUPLICATE, p);

    if(out->count == BTCOM_PORTS) return fail(out, BTCOM_CONFIG_TOO_MANY, p);

    btcom_port_config *c     = &out->ports[out->count];
    const char        *value = p + 5;
    int                left  = length - 5;

    *c = (btcom_port_config){
        .name = {'C', 'O', 'M', p[3], 0}
    };

    if(is(value, left, "SERVER"))
    {
        for(int i = 0; i < out->count; i++)
            if(out->ports[i].server) return fail(out, BTCOM_CONFIG_DUPLICATE, p);

        c->server = true;
        out->count++;

        return true;
    }

    // Six bytes in hexadecimal, separated by colons or hyphens.
    for(int i = 0; i < 6; i++)
    {
        int at = i * 3;

        if(left < at + 2 || hex(value[at]) < 0 || hex(value[at + 1]) < 0 ||
           (i < 5 && (left < at + 3 || (value[at + 2] != ':' && value[at + 2] != '-'))))
            return fail(out, BTCOM_CONFIG_ADDRESS, value);

        c->address[i] = (uint8_t)(hex(value[at]) << 4 | hex(value[at + 1]));
    }

    if(left > 17)
    {
        long channel = value[17] == ',' ? number(value + 18, left - 18) : -2;

        if(channel == -2) return fail(out, BTCOM_CONFIG_ADDRESS, value);

        if(channel < 1 || channel > 30) return fail(out, BTCOM_CONFIG_CHANNEL, value + 18);

        c->channel = (uint8_t)channel;
    }

    out->count++;

    return true;
}

bool btcom_config_parse(const char *arguments, btcom_config *out)
{
    *out = (btcom_config){.idle = BTCOM_IDLE_DEFAULT};

    const char *p = arguments ? arguments : "";

    for(;;)
    {
        while(blank(*p)) p++;

        if(!*p) break;

        int length = 0;

        while(p[length] && !blank(p[length]) && (length == 0 || p[length] != '/')) length++;

        if(*p == '/')
        {
            if(is(p, length, "/Q"))
                out->quiet = true;
            else if(length > 6 && is(p, 6, "/IDLE:"))
            {
                long seconds = number(p + 6, length - 6);

                if(seconds < 1 || seconds > BTCOM_IDLE_MAX) return fail(out, BTCOM_CONFIG_IDLE, p);

                out->idle = (unsigned)seconds;
            }
            else
                return fail(out, BTCOM_CONFIG_SYNTAX, p);
        }
        else if(!port(out, p, length))
            return false;

        p += length;
    }

    if(!out->count) out->ports[out->count++] = (btcom_port_config){.name = "COM5", .server = true};

    return true;
}