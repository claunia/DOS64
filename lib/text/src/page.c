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
 * @file page.c
 * @brief MORE's pages: lines cut into screen rows, and MORE's command line.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include <text/page.h>

size_t more_rows(const text_line *line, unsigned width, unsigned tab_size, more_row_fn row, void *context)
{
    // A row holds at most width characters of 4 bytes.
    char  *buffer = malloc((size_t)width * 4 + 1);
    size_t rows = 0, n = 0, column = 0, used;

    if(!buffer || !width)
    {
        free(buffer);
        return 0;
    }

    for(size_t at = 0; at < line->length; at += used)
    {
        if(line->text[at] == '\t' && tab_size)
        {
            used = 1;

            // To the next stop, or the end of the row.
            do buffer[n++] = ' ';
            while(++column % tab_size && column < width);
        }
        else
        {
            text_decode(line->text + at, line->length - at, NULL, &used);
            memcpy(buffer + n, line->text + at, used);
            n += used;
            column++;
        }

        if(column >= width)
        {
            row(context, buffer, n, true);
            rows++;
            n = column = 0;
        }
    }

    // What is left, or the whole of an empty line; a line that ended on a full row has nothing left.
    if(n || !rows)
    {
        row(context, buffer, n, false);
        rows++;
    }

    free(buffer);

    return rows;
}

bool more_parse(int argc, char **argv, more_options *options)
{
    memset(options, 0, sizeof(*options));
    options->tab_size = MORE_TAB_SIZE;

    for(int i = 1; i < argc; i++)
    {
        char *a = argv[i];

        if(a[0] == '+' && isdigit((unsigned char)a[1]))
        {
            char *end;

            options->skip = strtoul(a + 1, &end, 10);

            if(*end)
            {
                options->bad = a;
                return false;
            }

            continue;
        }

        if(a[0] != '/')
        {
            char **files = realloc(options->files, (options->file_count + 1) * sizeof(char *));

            if(!files)
            {
                options->bad = a;
                return false;
            }

            options->files                        = files;
            options->files[options->file_count++] = a;
            continue;
        }

        char letter = (char)toupper((unsigned char)a[1]);

        if(letter == 'T' && a[2])
        {
            char         *end;
            unsigned long tab = strtoul(a + 2, &end, 10);

            if(*end || !tab || tab > 32)
            {
                options->bad = a;
                return false;
            }

            options->tab_size = (unsigned)tab;
            continue;
        }

        if(a[2])
        {
            options->bad = a;
            return false;
        }

        switch(letter)
        {
            case 'E':
                options->extended = true;
                break;
            case 'C':
                options->clear = true;
                break;
            case 'P':
                options->form_feeds = true;
                break;
            case 'S':
                options->squeeze = true;
                break;
            case '?':
            case 'H':
                options->help = true;
                break;
            default:
                options->bad = a;
                return false;
        }
    }

    return true;
}