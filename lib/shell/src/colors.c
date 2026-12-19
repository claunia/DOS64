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

#include <ctype.h>
#include <string.h>

#include <shell/colors.h>

static const char *const names[] = {"BLACK", "BLUE", "GREEN", "CYAN", "RED", "MAGENTA", "YELLOW", "WHITE"};

/** The word at @p *at, after blanks: where it starts and how long it is. */
static size_t word(const char *at, const char **start)
{
    while(*at == ' ' || *at == '\t') at++;

    *start = at;

    size_t n = 0;

    while(at[n] && at[n] != ' ' && at[n] != '\t') n++;

    return n;
}

/** Whether the word is @p full or at least its first three letters. */
static bool abbreviates(const char *text, size_t length, const char *full)
{
    if(length < 3 || length > strlen(full)) return false;

    for(size_t i = 0; i < length; i++)
        if(toupper((unsigned char)text[i]) != full[i]) return false;

    return true;
}

/** Reads [BRIght] name or a number at @p *at, moving it past. */
static bool colour(const char **at, int *result)
{
    const char *start;
    size_t      length = word(*at, &start);
    int         bright = 0;

    if(abbreviates(start, length, "BRIGHT"))
    {
        bright = 8;
        length = word(start + length, &start);
    }

    if(length && length <= 2 && isdigit((unsigned char)start[0]) && (length == 1 || isdigit((unsigned char)start[1])))
    {
        int n = length == 1 ? start[0] - '0' : (start[0] - '0') * 10 + start[1] - '0';

        if(n > 15) return false;

        *result = n | bright;
        *at     = start + length;
        return true;
    }

    for(int i = 0; i < 8; i++)
        if(abbreviates(start, length, names[i]))
        {
            *result = i | bright;
            *at     = start + length;
            return true;
        }

    return false;
}

bool shell_parse_color(const char *text, int *color, size_t *used)
{
    const char *at = text;

    if(!colour(&at, color)) return false;

    *used = (size_t)(at - text);
    return true;
}

bool shell_parse_colors(const char *text, shell_colors *colors, size_t *used)
{
    const char *at = text, *start;
    size_t      length;
    int         foreground, background, blink = 0, bright = 0;

    *colors = (shell_colors){0, false, 0};
    length  = word(at, &start);

    // BLInk may come before or after BRIght: before, colour reads BRIght.
    if(abbreviates(start, length, "BLINK"))
    {
        blink = 0x80;
        at    = start + length;
    }
    else if(abbreviates(start, length, "BRIGHT"))
    {
        const char *next_start;
        size_t      next = word(start + length, &next_start);

        if(abbreviates(next_start, next, "BLINK"))
        {
            blink  = 0x80;
            bright = 8;
            at     = next_start + next;
        }
    }

    if(!colour(&at, &foreground)) return false;

    foreground |= bright;

    length = word(at, &start);

    if(length != 2 || toupper((unsigned char)start[0]) != 'O' || toupper((unsigned char)start[1]) != 'N') return false;

    at = start + 2;

    if(!colour(&at, &background)) return false;

    // A bright background blinks on hardware that has not got bright backgrounds.
    colors->attribute = (unsigned char)(blink | (background & 0x0F) << 4 | foreground);

    length = word(at, &start);

    if(abbreviates(start, length, "BORDER"))
    {
        int border;

        at = start + length;

        if(!colour(&at, &border)) return false;

        colors->has_border = true;
        colors->border     = (unsigned char)(border & 7);
    }

    while(*at == ' ' || *at == '\t') at++;

    *used = (size_t)(at - text);
    return true;
}