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
 * @file split.c
 * @brief Where an internal command's name ends on a command line, and what ECHO makes of the text after its name.
 *
 * MS-DOS ends a command's name at the first character that cannot be part of a file's name, and an internal command
 * of that name runs even when a program has the whole word as its name: ECHO.BAT shows BAT. Here a
 * program named with its extension runs instead when there is one. ECHO then drops the one delimiter after its name,
 * whatever it is, and shows the rest.
 */

#include <ctype.h>
#include <stdbool.h>
#include <string.h>

#include "split.h"

static bool is_blank(char c) { return c == ' ' || c == '\t'; }

size_t internal_name_length(const char *command)
{
    size_t length = 0;

    while(command[length] && !is_blank(command[length]) && !strchr(".\"/\\[]:+=;,", command[length])) length++;

    // A letter and a colon are a drive: Y:\PROGRAM is no internal command Y.
    return length == 1 && command[1] == ':' ? 0 : length;
}

bool names_program(const char *command, size_t name_length, size_t length)
{
    static const char *const extensions[] = {".COM", ".EXE", ".BAT", ".BTM"};

    if(length != name_length + 4) return false;

    for(size_t e = 0; e < sizeof(extensions) / sizeof(extensions[0]); e++)
    {
        size_t i = 0;

        while(i < 4 && toupper((unsigned char)command[name_length + i]) == extensions[e][i]) i++;

        if(i == 4) return true;
    }

    return false;
}

/** Whether @p text is @p word, in any case, with only blanks after it. */
static bool is_word(const char *text, const char *word)
{
    for(; *word; text++, word++)
        if(toupper((unsigned char)*text) != *word) return false;

    while(is_blank(*text)) text++;

    return !*text;
}

echo_action echo_read(const char *text, const char **message)
{
    *message = "";

    if(!*text) return ECHO_SHOW_STATE;

    // ECHO. and its like: what follows is the message, all of it.
    if(!is_blank(*text))
    {
        *message = text + 1;
        return ECHO_MESSAGE;
    }

    const char *word = text;

    while(is_blank(*word)) word++;

    if(!*word) return ECHO_SHOW_STATE;

    if(is_word(word, "ON")) return ECHO_TURN_ON;

    if(is_word(word, "OFF")) return ECHO_TURN_OFF;

    *message = text + 1;
    return ECHO_MESSAGE;
}