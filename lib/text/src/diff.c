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
 * @file diff.c
 * @brief FC's comparisons: text files line by line with resynchronisation, and binary files byte by byte.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <text/diff.h>

size_t text_expand_tabs(const text_line *line, unsigned tab_size, char *out)
{
    size_t n = 0, column = 0, used;

    for(size_t at = 0; at < line->length; at += used)
    {
        if(line->text[at] == '\t' && tab_size)
        {
            used = 1;

            do out[n++] = ' ';
            while(++column % tab_size);

            continue;
        }

        text_decode(line->text + at, line->length - at, NULL, &used);
        memcpy(out + n, line->text + at, used);
        n += used;
        column++;
    }

    out[n] = '\0';

    return n;
}

/** Makes the key of @p line into @p out (room for length * 8 + 1 bytes); returns its length. */
static size_t make_key(const text_line *line, const fc_options *options, char *expanded, char *out)
{
    text_line source = *line;

    if(!options->keep_tabs && !options->white)
    {
        source.length = text_expand_tabs(line, FC_TAB_SIZE, expanded);
        source.text   = expanded;
    }

    size_t n     = 0, used;
    bool   blank = false;

    for(size_t at = 0; at < source.length; at += used)
    {
        char c = source.text[at];

        if(options->white && (c == ' ' || c == '\t'))
        {
            used  = 1;
            blank = true;
            continue;
        }

        // Runs of blanks become one, and those at the start and the end none.
        if(blank && n) out[n++] = ' ';

        blank = false;

        uint32_t character = text_decode(source.text + at, source.length - at, options->codepage, &used);

        if(options->ignore_case)
        {
            size_t length = nls_utf8_encode(text_fold(character), out + n);

            if(length)
            {
                n += length;
                continue;
            }
        }

        memcpy(out + n, source.text + at, used);
        n += used;
    }

    return n;
}

static uint32_t hash(const char *text, size_t length)
{
    uint32_t h = 2166136261u;

    for(size_t i = 0; i < length; i++) h = (h ^ (uint8_t)text[i]) * 16777619u;

    return h;
}

bool fc_prepare(fc_text *text, const text_line *lines, size_t count, const fc_options *options)
{
    memset(text, 0, sizeof(*text));
    text->lines = lines;
    text->count = count;

    size_t total = 0, longest = 0;

    for(size_t i = 0; i < count; i++)
    {
        total += lines[i].length * 8 + 1;

        if(lines[i].length > longest) longest = lines[i].length;
    }

    char *expanded = malloc(longest * FC_TAB_SIZE + 1);

    text->keys   = malloc((count ? count : 1) * sizeof(text_line));
    text->hashes = malloc((count ? count : 1) * sizeof(uint32_t));
    text->data   = malloc(total ? total : 1);

    if(!expanded || !text->keys || !text->hashes || !text->data)
    {
        free(expanded);
        fc_text_free(text);
        return false;
    }

    size_t used = 0;

    for(size_t i = 0; i < count; i++)
    {
        size_t length = make_key(&lines[i], options, expanded, text->data + used);

        text->keys[i].text   = text->data + used;
        text->keys[i].length = length;
        text->hashes[i]      = hash(text->data + used, length);
        used += length;
    }

    free(expanded);

    return true;
}

void fc_text_free(fc_text *text)
{
    free(text->keys);
    free(text->hashes);
    free(text->data);
    text->keys   = NULL;
    text->hashes = NULL;
    text->data   = NULL;
}

static bool same(const fc_text *a, size_t i, const fc_text *b, size_t j)
{
    return a->hashes[i] == b->hashes[j] && a->keys[i].length == b->keys[j].length &&
           !memcmp(a->keys[i].text, b->keys[j].text, a->keys[i].length);
}

/** Whether the files match again from lines @p i and @p j: @p lines lines in both, or both to their ends. */
static bool synced(const fc_text *a, size_t i, const fc_text *b, size_t j, unsigned lines)
{
    for(unsigned k = 0; k < lines; k++)
    {
        if(i + k == a->count && j + k == b->count) return true;

        if(i + k >= a->count || j + k >= b->count || !same(a, i + k, b, j + k)) return false;
    }

    return true;
}

int fc_compare_text(const fc_text *a, const fc_text *b, const fc_options *options, fc_hunk_fn hunk, void *context)
{
    unsigned lines  = options->resync ? options->resync : FC_RESYNC_LINES;
    unsigned buffer = options->buffer ? options->buffer : FC_BUFFER_LINES;
    size_t   i = 0, j = 0;
    int      result = FC_SAME;

    while(i < a->count || j < b->count)
    {
        if(i < a->count && j < b->count && same(a, i, b, j))
        {
            i++;
            j++;
            continue;
        }

        result = FC_DIFFERENT;

        // One file has ended: the rest of the other differs.
        if(i == a->count || j == b->count)
        {
            fc_hunk h = {i, a->count, j, b->count};

            hunk(context, &h);
            break;
        }

        // The nearest place where the files match again, by the farthest the two files go to reach it.
        bool   found = false;
        size_t di = 0, dj = 0;

        for(size_t d = 1; d <= buffer && !found; d++)
        {
            for(size_t s = 0; s <= d && !found; s++)
            {
                size_t tries[2][2] = {
                    {d, s},
                    {s, d}
                };

                for(int t = 0; t < (s == d ? 1 : 2) && !found; t++)
                {
                    size_t x = tries[t][0], y = tries[t][1];

                    if(i + x > a->count || j + y > b->count) continue;

                    if(synced(a, i + x, b, j + y, lines))
                    {
                        found = true;
                        di    = x;
                        dj    = y;
                    }
                }
            }
        }

        if(!found)
        {
            fc_hunk h = {i, i + buffer < a->count ? i + buffer : a->count, j,
                         j + buffer < b->count ? j + buffer : b->count};

            hunk(context, &h);
            return FC_RESYNC_FAILED;
        }

        fc_hunk h = {i, i + di, j, j + dj};

        hunk(context, &h);
        i += di;
        j += dj;
    }

    return result;
}

/** Writes line @p index of @p text as FC shows it. */
static void write_line(const fc_text *text, size_t index, const fc_options *options, char *buffer, fc_write_fn write,
                       void *context)
{
    const text_line *line = &text->lines[index];
    char             number[24];

    if(options->numbers)
    {
        int length = snprintf(number, sizeof(number), "%5zu:  ", index + 1);

        write(context, number, (size_t)length);
    }

    if(options->keep_tabs)
        write(context, line->text, line->length);
    else
        write(context, buffer, text_expand_tabs(line, FC_TAB_SIZE, buffer));

    write(context, "\n", 1);
}

/** One file's part of a set: the line before, the lines that differ and the line after, or /A's short form. */
static void write_side(const fc_text *text, size_t start, size_t end, const char *name, const fc_options *options,
                       fc_write_fn write, void *context)
{
    size_t first   = start ? start - 1 : start;
    size_t last    = end < text->count ? end + 1 : end;  // Not included.
    size_t longest = 0;

    write(context, "***** ", 6);
    write(context, name, strlen(name));
    write(context, "\n", 1);

    for(size_t k = first; k < last; k++)
        if(text->lines[k].length > longest) longest = text->lines[k].length;

    char *buffer = malloc(longest * FC_TAB_SIZE + 1);

    if(!buffer) return;

    if(options->abbreviate && last - first > 2)
    {
        write_line(text, first, options, buffer, write, context);
        write(context, "...\n", 4);
        write_line(text, last - 1, options, buffer, write, context);
    }
    else
        for(size_t k = first; k < last; k++) write_line(text, k, options, buffer, write, context);

    free(buffer);
}

void fc_write_hunk(const fc_hunk *hunk, const fc_text *a, const fc_text *b, const char *name_a, const char *name_b,
                   const fc_options *options, fc_write_fn write, void *context)
{
    write_side(a, hunk->a_start, hunk->a_end, name_a, options, write, context);
    write_side(b, hunk->b_start, hunk->b_end, name_b, options, write, context);
    write(context, "*****\n\n", 7);
}

size_t fc_binary_line(uint64_t offset, uint8_t a, uint8_t b, char *out, size_t size)
{
    int length = snprintf(out, size, "%08llX: %02X %02X\n", (unsigned long long)offset, a, b);

    return length < 0 ? 0 : (size_t)length;
}