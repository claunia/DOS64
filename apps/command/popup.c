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

#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>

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