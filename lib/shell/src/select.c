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
 * @file select.c
 * @brief 4DOS file selection: wildcards and attribute selection.
 */

#include <ctype.h>
#include <string.h>

#include <shell/select.h>

static int fold(char c) { return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : (unsigned char)c; }

/** Matches the bracket set at @p pattern (after its [) against @p c; @p end receives what follows the ]. */
static bool in_set(const char *pattern, char c, const char **end)
{
    bool negate = *pattern == '!';
    bool found  = false;

    if(negate) pattern++;

    for(; *pattern && *pattern != ']'; pattern++)
    {
        if(*pattern == '?')
            found = true;
        else if(pattern[1] == '-' && pattern[2] && pattern[2] != ']')
        {
            int low = fold(pattern[0]), high = fold(pattern[2]), x = fold(c);

            if(x >= low && x <= high) found = true;

            pattern += 2;
        }
        else if(fold(*pattern) == fold(c))
            found = true;
    }

    *end = *pattern ? pattern + 1 : pattern;

    return found != negate;
}

static bool match(const char *pattern, const char *name, int depth)
{
    if(depth > 64) return false;

    for(;;)
    {
        switch(*pattern)
        {
            case '\0':
                return !*name;
            case '*':
                while(*pattern == '*') pattern++;

                if(!*pattern) return true;

                for(const char *at = name;; at++)
                {
                    if(match(pattern, at, depth + 1)) return true;
                    if(!*at) return false;
                }
            case '?':
                // An extra ? matches nothing at the end of a name part.
                if(*name && *name != '.') name++;

                pattern++;
                break;
            case '[':
            {
                const char *end;

                // [] matches the end of the name.
                if(pattern[1] == ']')
                {
                    if(*name) return false;

                    pattern += 2;
                    break;
                }

                if(!*name || !in_set(pattern + 1, *name, &end)) return false;

                pattern = end;
                name++;
                break;
            }
            default:
                if(fold(*pattern) != fold(*name)) return false;

                pattern++;
                name++;
                break;
        }
    }
}

bool shell_wildcard(const char *pattern, const char *name)
{
    if(match(pattern, name, 0)) return true;

    // A name without an extension matches as if it ended with a dot: *.* and *. find it.
    if(strchr(name, '.') || !strchr(pattern, '.')) return false;

    char   dotted[1024];
    size_t length = strlen(name);

    if(length + 2 > sizeof(dotted)) return false;

    memcpy(dotted, name, length);
    dotted[length]     = '.';
    dotted[length + 1] = '\0';

    return match(pattern, dotted, 0);
}

bool shell_has_wildcards(const char *pattern) { return strpbrk(pattern, "*?[") != NULL; }

static uint8_t attribute(char c)
{
    switch(toupper((unsigned char)c))
    {
        case 'R':
            return SHELL_ATTR_READ_ONLY;
        case 'H':
            return SHELL_ATTR_HIDDEN;
        case 'S':
            return SHELL_ATTR_SYSTEM;
        case 'D':
            return SHELL_ATTR_DIRECTORY;
        case 'A':
            return SHELL_ATTR_ARCHIVE;
        default:
            return 0;
    }
}

bool shell_attribute_select(const char *spec, shell_attributes *select)
{
    *select = (shell_attributes){0, 0, 0};

    for(char mode = 0; *spec; spec++)
    {
        if(*spec == '-' || *spec == '+')
        {
            mode = *spec;
            continue;
        }

        uint8_t bit = attribute(*spec);

        if(!bit) return false;

        if(mode == '-')
            select->clear |= bit;
        else if(mode == '+')
            select->any |= bit;
        else
            select->set |= bit;

        mode = 0;
    }

    return true;
}

bool shell_attributes_match(const shell_attributes *select, uint8_t attributes)
{
    if((attributes & select->set) != select->set) return false;
    if(attributes & select->clear) return false;

    return !select->any || (attributes & select->any);
}