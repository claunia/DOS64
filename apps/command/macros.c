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
 * @file macros.c
 * @brief DOSKEY's macros as COMMAND.COM's aliases: the $ codes of a macro turned into the shell's own forms, and back.
 */

#include <ctype.h>
#include <string.h>

#include "macros.h"

/** Appends @p text to @p out, which holds @p *n bytes of @p size; false when it does not fit. */
static bool put(char *out, size_t size, size_t *n, const char *text)
{
    size_t length = strlen(text);

    if(*n + length >= size) return false;

    memcpy(out + *n, text, length);
    *n += length;
    out[*n] = '\0';
    return true;
}

bool macro_to_alias(const char *text, char separator, char *out, size_t size)
{
    size_t n = 0;

    if(!size) return false;

    out[0] = '\0';

    for(const char *p = text; *p; p++)
    {
        char piece[3] = {*p, '\0', '\0'};

        if(*p == '$' && p[1])
        {
            char code = (char)toupper((unsigned char)p[1]);

            p++;

            if(code >= '1' && code <= '9')
            {
                piece[0] = '%';
                piece[1] = code;
            }
            else if(code == '*')
            {
                piece[0] = '%';
                piece[1] = '$';
            }
            else if(code == 'T')
                piece[0] = separator;
            else if(code == 'G')
                piece[0] = '>';
            else if(code == 'L')
                piece[0] = '<';
            else if(code == 'B')
                piece[0] = '|';
            else if(code == '$')
                piece[0] = '$';
            else
            {
                // Not one of DOSKEY's: the $ and its character as they are.
                piece[0] = '$';
                piece[1] = *p;
            }
        }

        if(!put(out, size, &n, piece)) return false;
    }

    return true;
}

bool macro_from_alias(const char *text, char separator, char *out, size_t size)
{
    size_t n = 0;

    if(!size) return false;

    out[0] = '\0';

    for(const char *p = text; *p; p++)
    {
        char piece[3] = {*p, '\0', '\0'};

        if(*p == '%' && p[1] >= '1' && p[1] <= '9')
        {
            piece[0] = '$';
            piece[1] = *++p;
        }
        else if(*p == '%' && p[1] == '$')
        {
            piece[0] = '$';
            piece[1] = '*';
            p++;
        }
        else if(*p == separator)
        {
            piece[0] = '$';
            piece[1] = 'T';
        }
        else if(*p == '>' || *p == '<' || *p == '|' || *p == '$')
        {
            piece[0] = '$';
            piece[1] = *p == '>' ? 'G' : *p == '<' ? 'L' : *p == '|' ? 'B' : '$';
        }

        if(!put(out, size, &n, piece)) return false;
    }

    return true;
}