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
 * @file protocol.c
 * @brief The parts of an FTP client that need no network.
 */

#include "protocol.h"
#include <stdio.h>
#include <string.h>

static bool digit(char c) { return c >= '0' && c <= '9'; }

/** The code @p line starts with, and the character after it in @p mark: 0 when it starts with none. */
static int code_of(const char *line, char *mark)
{
    if(!digit(line[0]) || !digit(line[1]) || !digit(line[2])) return 0;

    *mark = line[3];
    return (line[0] - '0') * 100 + (line[1] - '0') * 10 + (line[2] - '0');
}

void ftp_reply_start(ftp_reply *reply) { memset(reply, 0, sizeof(*reply)); }

bool ftp_reply_line(ftp_reply *reply, const char *line)
{
    char mark = 0;
    int  code = code_of(line, &mark);

    snprintf(reply->last, sizeof(reply->last), "%s", line);

    if(!reply->code && !reply->multiple)
    {
        snprintf(reply->first, sizeof(reply->first), "%s", line);
        reply->code     = code;
        reply->multiple = code && mark == '-';
        reply->complete = !reply->multiple;
        return reply->complete;
    }

    // A multiple line reply ends at its code and a space, or its code alone.
    reply->complete = code == reply->code && (mark == ' ' || mark == '\0');
    return reply->complete;
}

bool ftp_parse_pasv(const char *text, uint32_t *address, uint16_t *port)
{
    // The six numbers come after the code, often in parentheses, though not always.
    for(const char *at = text + 3; *at; at++)
    {
        unsigned n[6];
        int      used = 0;

        if(!digit(*at)) continue;

        if(sscanf(at, "%u,%u,%u,%u,%u,%u%n", &n[0], &n[1], &n[2], &n[3], &n[4], &n[5], &used) == 6 && used)
        {
            for(int i = 0; i < 6; i++)
                if(n[i] > 255) return false;

            *address = n[0] << 24 | n[1] << 16 | n[2] << 8 | n[3];
            *port    = (uint16_t)(n[4] << 8 | n[5]);
            return true;
        }

        // Past this number, to the next.
        while(digit(at[1])) at++;
    }

    return false;
}

bool ftp_parse_epsv(const char *text, uint16_t *port)
{
    const char *open = strchr(text, '(');

    if(!open || !open[1]) return false;

    char delimiter = open[1];

    if(open[2] != delimiter || open[3] != delimiter) return false;

    unsigned long value = 0;
    const char   *at    = open + 4;

    if(!digit(*at)) return false;

    while(digit(*at)) value = value * 10 + (unsigned long)(*at++ - '0');

    if(*at != delimiter || !value || value > 65535) return false;

    *port = (uint16_t)value;
    return true;
}

int ftp_split(char *line, char **words, int max)
{
    int   count = 0;
    char *at    = line;

    while(count < max)
    {
        while(*at == ' ' || *at == '\t') at++;

        if(!*at) break;

        char *out = at;

        words[count++] = at;

        bool quoted = false;

        for(; *at && (quoted || (*at != ' ' && *at != '\t')); at++)
            if(*at == '"')
                quoted = !quoted;
            else
                *out++ = *at;

        if(*at) at++;

        *out = '\0';
    }

    return count;
}