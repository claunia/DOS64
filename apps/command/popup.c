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
 * @file popup.c
 * @brief COMMAND.COM's popup windows: framed areas of the screen, put back as they were when closed.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#include "command.h"

void screen_size(unsigned *columns, unsigned *rows)
{
    dos64_video_mode mode;

    *columns = 80;
    *rows    = 25;

    if(dos64_video_get_mode(&mode) >= 0 && mode.columns && mode.rows)
    {
        *columns = mode.columns;
        *rows    = mode.rows;
    }
}

void popup_put(unsigned row, unsigned column, char c, uint8_t attribute)
{
    uint16_t cell = (uint16_t)((uint8_t)c | attribute << 8);

    dos64_video_write_cells(row, column, &cell, 1);
}

bool popup_open(popup *w, const char *title, unsigned top, unsigned left, unsigned height, unsigned width,
                uint8_t attribute)
{
    w->top       = top;
    w->left      = left;
    w->width     = width;
    w->height    = height;
    w->attribute = attribute;

    size_t cells = (size_t)(w->width + 2) * (w->height + 2);

    w->saved = malloc(cells * sizeof(uint16_t));

    if(!w->saved) return false;

    for(unsigned r = 0; r < w->height + 2; r++)
        dos64_video_read_cells(w->top - 1 + r, w->left - 1, w->saved + (size_t)r * (w->width + 2), w->width + 2);

    // The frame, in the line drawing characters of code page 437.
    for(unsigned r = 0; r < w->height + 2; r++)
    {
        unsigned row  = w->top - 1 + r;
        bool     edge = r == 0 || r == w->height + 1;

        popup_put(row, w->left - 1, (char)(r == 0 ? 0xDA : r == w->height + 1 ? 0xC0 : 0xB3), attribute);
        popup_put(row, w->left + w->width, (char)(r == 0 ? 0xBF : r == w->height + 1 ? 0xD9 : 0xB3), attribute);

        for(unsigned c = 0; c < w->width; c++) popup_put(row, w->left + c, (char)(edge ? 0xC4 : ' '), attribute);
    }

    size_t length = strlen(title);

    for(size_t i = 0; i < length && i + 2 < w->width; i++)
        popup_put(w->top - 1, w->left + (unsigned)((w->width - length) / 2 + i), title[i], attribute);

    return true;
}

void popup_close(popup *w)
{
    for(unsigned r = 0; r < w->height + 2; r++)
        dos64_video_write_cells(w->top - 1 + r, w->left - 1, w->saved + (size_t)r * (w->width + 2), w->width + 2);

    free(w->saved);
    w->saved = NULL;
}

/** The highlight for @p attribute: its colours swapped, without blinking. */
static uint8_t highlight(uint8_t attribute) { return (uint8_t)(((attribute & 0x0F) << 4 | attribute >> 4) & 0x7F); }

static bool begins_with(const char *line, const char *prefix, size_t length)
{
    for(size_t i = 0; i < length; i++)
        if(toupper((unsigned char)line[i]) != toupper((unsigned char)prefix[i])) return false;

    return true;
}

long popup_choose(popup *w, const char *const *lines, size_t count, long selected)
{
    unsigned row, column, shape = 0;
    long     first = 0, chosen = -1;
    size_t   shift = 0, typed = 0;
    char     search[33];
    bool     done = !count;

    dos64_video_get_cursor(0, &row, &column, &shape);
    dos64_video_cursor_shape(0, 0, 1);

    if(selected < 0 || selected >= (long)count) selected = 0;

    while(!done)
    {
        if(selected < first) first = selected;
        if(selected >= first + (long)w->height) first = selected - (long)w->height + 1;

        for(unsigned r = 0; r < w->height; r++)
        {
            long i = first + (long)r;
            char text[LINE_MAX_BYTES];

            // In the code page's bytes, as the cells take them.
            screen_text(i < (long)count ? lines[i] : "", text, sizeof(text));

            size_t length = strlen(text), skip = length > shift ? shift : length;

            for(unsigned c = 0; c < w->width; c++)
            {
                char ch = c < length - skip ? text[skip + c] : ' ';

                popup_put(w->top + r, w->left + c, ch, i == selected ? highlight(w->attribute) : w->attribute);
            }
        }

        int key = (int)(dos64_console_read(0) & 0xFF), scan = 0;

        if(!key) scan = (int)(dos64_console_read(0) & 0xFF);

        int code = key ? key : -scan;

        // Typing finds the next line that starts with what was typed.
        if(code >= ' ' && code < 0x7F)
        {
            if(typed + 1 < sizeof(search)) search[typed++] = (char)code;

            size_t i;

            for(i = 0; i < count; i++)
            {
                size_t at = ((size_t)selected + (typed == 1 ? 1 : 0) + i) % count;

                if(begins_with(lines[at], search, typed))
                {
                    selected = (long)at;
                    break;
                }
            }

            if(i == count)
            {
                typed--;
                out_write("\a", 1);
            }

            continue;
        }

        typed = 0;

        switch(code)
        {
            case 27:
            case 3:
                done = true;
                break;
            case '\r':
                chosen = selected;
                done   = true;
                break;
            case -0x48:
                selected = selected ? selected - 1 : 0;
                break;
            case -0x50:
                selected = selected + 1 < (long)count ? selected + 1 : selected;
                break;
            case -0x49:
                selected = selected > (long)w->height ? selected - (long)w->height : 0;
                break;
            case -0x51:
                selected = selected + (long)w->height < (long)count ? selected + (long)w->height : (long)count - 1;
                break;
            case -0x47:
            case -0x84:
                selected = 0;
                break;
            case -0x4F:
            case -0x76:
                selected = (long)count - 1;
                break;
            case -0x4B:
                shift = shift >= 4 ? shift - 4 : 0;
                break;
            case -0x4D:
                shift += 4;
                break;
            default:
                break;
        }
    }

    dos64_video_set_cursor(row, column, 0);
    dos64_video_cursor_shape(shape >> 8 & 0xFF, shape & 0xFF, 0);

    return chosen;
}