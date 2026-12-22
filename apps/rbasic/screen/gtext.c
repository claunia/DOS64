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
 * @file gtext.c
 * @brief Characters in the graphics modes: drawn into the graphics part's surfaces, scrolled, and read back (D324).
 *
 * As QBasic does: a character fills its whole cell, its glyph's pixels in the text colour and the others in colour
 * 0, whatever was under it; scrolling moves the view's rows of pixels across the whole width and blanks the last one
 * with colour 0; SCREEN(row, col) finds the character whose glyph has the cell's lit pixels, a space when none has,
 * and gives as its attribute the colour of the cell's last lit pixel, 0 when no character matched.
 */

#include <string.h>

#include "screen/internal.h"

static const uint8_t *font(const rbs_console *c)
{
    switch(c->char_height)
    {
        case 8:
            return c->env.font8;
        case 14:
            return c->env.font14;
        case 16:
            return c->env.font16;
        default:
            return NULL;
    }
}

static uint8_t *pixels(const rbs_console *c) { return c->gfx->page[c->gfx->active_page]; }

void rbs_glyph(rbs_console *c, int row, int col, uint8_t ch, int color)
{
    const rbg_mode *m  = c->gfx->mode;
    const uint8_t  *f  = font(c);
    int             h  = c->char_height;
    int             x0 = (col - 1) * 8;
    int             y0 = (row - 1) * h;
    for(int y = 0; y < h && y0 + y < m->height; y++)
    {
        uint8_t  bits = f != NULL ? f[(size_t)ch * (size_t)h + (size_t)y] : 0;
        uint8_t *p    = pixels(c) + (size_t)(y0 + y) * (size_t)m->width + (size_t)x0;
        for(int x = 0; x < 8; x++) p[x] = bits & (0x80 >> x) ? (uint8_t)color : 0;
    }
}

void rbs_gfx_clear_rows(rbs_console *c, int top, int bottom)
{
    const rbg_mode *m     = c->gfx->mode;
    size_t          first = (size_t)(top - 1) * (size_t)c->char_height;
    size_t          last  = (size_t)bottom * (size_t)c->char_height;
    if(last > (size_t)m->height) last = (size_t)m->height;
    if(first < last) memset(pixels(c) + first * (size_t)m->width, 0, (last - first) * (size_t)m->width);
}

void rbs_gfx_scroll(rbs_console *c, int top, int bottom)
{
    const rbg_mode *m     = c->gfx->mode;
    size_t          line  = (size_t)m->width;
    size_t          h     = (size_t)c->char_height;
    uint8_t        *first = pixels(c) + (size_t)(top - 1) * h * line;
    memmove(first, first + h * line, (size_t)(bottom - top) * h * line);
    rbs_gfx_clear_rows(c, bottom, bottom);
}

void rbs_gfx_cell(const rbs_console *c, int row, int col, int *ch, int *attribute)
{
    const rbg_mode *m = c->gfx->mode;
    const uint8_t  *f = font(c);
    int             h = c->char_height;
    uint8_t         mask[16];
    int             last  = 0;
    bool            blank = true;
    for(int y = 0; y < h; y++)
    {
        const uint8_t *p = pixels(c) + (size_t)((row - 1) * h + y) * (size_t)m->width + (size_t)(col - 1) * 8;
        mask[y]          = 0;
        for(int x = 0; x < 8; x++)
            if((row - 1) * h + y < m->height && p[x] != 0)
            {
                mask[y] |= (uint8_t)(0x80 >> x);
                last  = p[x];
                blank = false;
            }
    }
    *ch        = ' ';
    *attribute = 0;
    if(blank || f == NULL) return;
    for(int code = 1; code < 256; code++)
        if(memcmp(f + (size_t)code * (size_t)h, mask, (size_t)h) == 0)
        {
            *ch = code;
            /* SCREEN 10 reads its two planes as four: colour 1 is 3, 2 is 12, 3 is 15. */
            if(m->number == 10) last = (last & 1 ? 3 : 0) | (last & 2 ? 12 : 0);
            *attribute = last;
            return;
        }
}