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
 * @file search.c
 * @brief Text searches, as FFIND and LIST make them: with 4DOS wildcards, or literal.
 */

#include <shell/search.h>

static unsigned char fold(unsigned char c, unsigned flags)
{ return !(flags & SHELL_SEARCH_CASE) && c >= 'a' && c <= 'z' ? (unsigned char)(c - 'a' + 'A') : c; }

/** Matches the set after a [ against @p c; @p end receives where the pattern goes on after the ]. */
static bool in_set(const unsigned char *pattern, const unsigned char *pattern_end, unsigned char c, unsigned flags,
                   const unsigned char **end)
{
    bool negate = pattern < pattern_end && *pattern == '!';
    bool found  = false;

    if(negate) pattern++;

    for(; pattern < pattern_end && *pattern != ']'; pattern++)
    {
        if(pattern + 2 < pattern_end && pattern[1] == '-' && pattern[2] != ']')
        {
            unsigned char low = fold(pattern[0], flags), high = fold(pattern[2], flags), x = fold(c, flags);

            if(x >= low && x <= high) found = true;

            pattern += 2;
        }
        else if(*pattern == '?' || fold(*pattern, flags) == fold(c, flags))
            found = true;
    }

    *end = pattern < pattern_end ? pattern + 1 : pattern;
    return found != negate;
}

/** Whether the pattern matches at the start of the text; @p matched receives where the match ends. */
static bool match_at(const unsigned char *pattern, const unsigned char *pattern_end, const unsigned char *text,
                     const unsigned char *text_end, unsigned flags, const unsigned char **matched, int depth)
{
    if(depth > 64) return false;

    while(pattern < pattern_end)
    {
        if(!(flags & SHELL_SEARCH_LITERAL))
        {
            if(*pattern == '*')
            {
                while(pattern < pattern_end && *pattern == '*') pattern++;

                // The shortest run that lets the rest match.
                for(const unsigned char *at = text;; at++)
                {
                    if(match_at(pattern, pattern_end, at, text_end, flags, matched, depth + 1)) return true;
                    if(at == text_end) return false;
                }
            }

            if(*pattern == '?')
            {
                if(text == text_end) return false;

                pattern++;
                text++;
                continue;
            }

            if(*pattern == '[' && pattern + 1 < pattern_end)
            {
                const unsigned char *end;

                if(text == text_end || !in_set(pattern + 1, pattern_end, *text, flags, &end)) return false;

                pattern = end;
                text++;
                continue;
            }
        }

        if(text == text_end || fold(*pattern, flags) != fold(*text, flags)) return false;

        pattern++;
        text++;
    }

    *matched = text;
    return true;
}

long shell_search(const char *pattern, size_t pattern_length, const char *text, size_t length, unsigned flags,
                  size_t *found)
{
    const unsigned char *p = (const unsigned char *)pattern, *t = (const unsigned char *)text;
    const unsigned char *matched;

    if(!pattern_length) return -1;

    for(size_t i = 0; i <= length; i++)
    {
        size_t at = flags & SHELL_SEARCH_LAST ? length - i : i;

        if(match_at(p, p + pattern_length, t + at, t + length, flags, &matched, 0) && matched > t + at)
        {
            if(found) *found = (size_t)(matched - (t + at));

            return (long)at;
        }
    }

    return -1;
}

static int hex_digit(char c)
{
    if(c >= '0' && c <= '9') return c - '0';
    if(c >= 'a' && c <= 'f') return c - 'a' + 10;
    if(c >= 'A' && c <= 'F') return c - 'A' + 10;

    return -1;
}

long shell_search_hex(const char *text, unsigned char *out, size_t size)
{
    size_t count = 0;

    while(*text)
    {
        if(*text == ' ' || *text == '\t')
        {
            text++;
            continue;
        }

        int high = hex_digit(text[0]), low = high >= 0 ? hex_digit(text[1]) : -1;

        if(low < 0 || count >= size) return -1;

        out[count++] = (unsigned char)(high << 4 | low);
        text += 2;
    }

    return (long)count;
}