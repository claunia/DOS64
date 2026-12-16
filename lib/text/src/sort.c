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
 * @file sort.c
 * @brief SORT's ordering of lines: a stable merge sort by collating weights.
 */

#include <stdlib.h>
#include <string.h>

#include <text/sort.h>

/** The weight of a character: its byte's in the country's table, or after all of those in lib/text's order. */
static uint32_t weight(uint32_t character, const sort_options *options)
{
    if(!options->collate) return text_collate(character);

    uint8_t byte;

    if(character < 0x80)
        byte = (uint8_t)character;
    else if(!nls_unicode_to_byte(options->codepage ? options->codepage : nls_codepage_find(437), character, &byte))
        return 0x100 + text_collate(character);

    return options->collate[byte];
}

int sort_compare(const text_line *a, const text_line *b, const sort_options *options)
{
    size_t skip = options->column > 1 ? options->column - 1 : 0;
    size_t i    = text_skip_chars(a->text, a->length, skip);
    size_t j    = text_skip_chars(b->text, b->length, skip);

    if(options->binary)
    {
        size_t la = a->length - i, lb = b->length - j;
        int    c = memcmp(a->text + i, b->text + j, la < lb ? la : lb);

        if(c) return c;

        return la < lb ? -1 : la > lb;
    }

    while(i < a->length && j < b->length)
    {
        size_t   ua, ub;
        uint32_t wa = weight(text_decode(a->text + i, a->length - i, options->codepage, &ua), options);
        uint32_t wb = weight(text_decode(b->text + j, b->length - j, options->codepage, &ub), options);

        if(wa != wb) return wa < wb ? -1 : 1;

        i += ua;
        j += ub;
    }

    // The shorter line, which has run out, goes first.
    return (i < a->length) - (j < b->length);
}

static int ordered(const text_line *a, const text_line *b, const sort_options *options)
{
    int c = sort_compare(a, b, options);

    return options->reverse ? -c : c;
}

bool sort_lines(text_line *lines, size_t count, const sort_options *options)
{
    if(count < 2) return true;

    text_line *work = malloc(count * sizeof(text_line));

    if(!work) return false;

    // Bottom-up merge sort: runs of width lines are merged pairwise from from into to, then the two swap.
    text_line *from = lines, *to = work;

    for(size_t width = 1; width < count; width *= 2)
    {
        for(size_t left = 0; left < count; left += 2 * width)
        {
            size_t middle = left + width < count ? left + width : count;
            size_t right  = left + 2 * width < count ? left + 2 * width : count;
            size_t i = left, j = middle, k = left;

            // Equal lines take the left run's first, which keeps the sort stable.
            while(i < middle && j < right) to[k++] = ordered(&from[j], &from[i], options) < 0 ? from[j++] : from[i++];

            while(i < middle) to[k++] = from[i++];

            while(j < right) to[k++] = from[j++];
        }

        text_line *swap = from;

        from = to;
        to   = swap;
    }

    if(from != lines) memcpy(lines, from, count * sizeof(text_line));

    free(work);

    return true;
}