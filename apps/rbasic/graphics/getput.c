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
 * @file getput.c
 * @brief GET and PUT with QBasic's arrays: their header and the video memory's layout (D322).
 *
 * An image is two 16-bit words, its width and its height, then its rows. The width is in bits where pixels are packed
 * (SCREEN 1, 2, 11 and 13: two, one, one and eight a pixel) and in pixels where they are in planes (7 to 10 and 12).
 * Each row is a whole number of bytes, a pixel's bits from the top one; in the planar modes it is one such run for
 * each plane, plane 0 first. GET reads the page as the video memory is laid out, so a rectangle past the right edge
 * goes on at the next row's start; PUT refuses an image beyond the screen's left or the viewport's other edges, and
 * draws it whole, outside the viewport too, as QBasic does. GET leaves the graphics cursor at its second corner, PUT at
 * its point.
 */

#include "graphics/internal.h"

/** The bytes a row of an image takes in each plane. */
static size_t row_bytes(const rbg_mode *m, int width) { return ((size_t)width * (size_t)m->bits + 7) / 8; }

size_t rbg_image_size(const rbg_screen *s, int width, int height)
{
    if(s->mode == NULL || width <= 0 || height <= 0) return 0;
    return 4 + (size_t)height * (size_t)s->mode->planes * row_bytes(s->mode, width);
}

/** A page's pixel as the video memory holds them: past a row's end comes the next row. */
static int page_pixel(const rbg_screen *s, long x, long y)
{
    const rbg_mode *m      = s->mode;
    long            offset = y * m->width + x;
    if(offset < 0 || offset >= (long)m->width * m->height) return 0;
    return s->page[s->active_page][offset];
}

int rbg_get(rbg_screen *s, rbg_coord from, rbg_coord to, uint8_t *buffer, size_t capacity)
{
    const rbg_mode *m = s->mode;
    if(m == NULL) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    double lx1, ly1, lx2, ly2;
    int    x1, y1, x2, y2, ox, oy, sx, sy, err;
    if((err = rbg_resolve(s, from, &lx1, &ly1, &x1, &y1)) ||
       (err = rbg_resolve_second(s, lx1, ly1, x1, y1, to, &lx2, &ly2, &x2, &y2)))
        return err;
    /* QBasic leaves the graphics cursor at the second corner, even when the array is too small for the image. */
    rbg_cursor_set(s, lx2, ly2, x2, y2);
    rbg_frame(s, &ox, &oy, &sx, &sy);
    x1 += ox;
    x2 += ox;
    y1 += oy;
    y2 += oy;
    if(x1 > x2)
    {
        int t = x1;
        x1    = x2;
        x2    = t;
    }
    if(y1 > y2)
    {
        int t = y1;
        y1    = y2;
        y2    = t;
    }
    if(x1 < 0 || y1 < 0) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    int    w = x2 - x1 + 1, h = y2 - y1 + 1;
    size_t size = rbg_image_size(s, w, h), rb = row_bytes(m, w);
    if(size == 0 || size > capacity) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    unsigned header = m->planes > 1 ? (unsigned)w : (unsigned)w * (unsigned)m->bits;
    buffer[0]       = (uint8_t)header;
    buffer[1]       = (uint8_t)(header >> 8);
    buffer[2]       = (uint8_t)h;
    buffer[3]       = (uint8_t)(h >> 8);
    uint8_t *out    = buffer + 4;
    for(int y = 0; y < h; y++)
        for(int p = 0; p < m->planes; p++)
        {
            for(size_t i = 0; i < rb; i++) out[i] = 0;
            for(int x = 0; x < w; x++)
            {
                int    c   = page_pixel(s, (long)x1 + x, (long)y1 + y);
                int    v   = m->planes > 1 ? (c >> p) & 1 : c;
                size_t bit = (size_t)x * (size_t)m->bits;
                out[bit / 8] |= (uint8_t)(v << (8 - m->bits - (int)(bit % 8)));
            }
            out += rb;
        }
    return RBG_OK;
}

int rbg_put(rbg_screen *s, rbg_coord at, const uint8_t *buffer, size_t length, rbg_put_action action)
{
    const rbg_mode *m = s->mode;
    if(m == NULL || length < 4) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    double lx, ly;
    int    x0, y0, ox, oy, sx, sy, err;
    if((err = rbg_resolve(s, at, &lx, &ly, &x0, &y0))) return err;
    rbg_cursor_set(s, lx, ly, x0, y0);
    rbg_frame(s, &ox, &oy, &sx, &sy);
    x0 += ox;
    y0 += oy;
    int header = buffer[0] | buffer[1] << 8;
    int w      = m->planes > 1 ? header : header / m->bits;
    int h      = buffer[2] | buffer[3] << 8;
    if(w <= 0 || h <= 0 || rbg_image_size(s, w, h) > length) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(x0 < 0 || y0 < s->view_y1 || x0 + w - 1 > s->view_x2 || y0 + h - 1 > s->view_y2)
        return RB_ERR_ILLEGAL_FUNCTION_CALL;
    size_t         rb   = row_bytes(m, w);
    int            mask = m->attributes - 1;
    const uint8_t *in   = buffer + 4;
    uint8_t       *page = s->page[s->active_page];
    for(int y = 0; y < h; y++, in += rb * (size_t)m->planes)
        for(int x = 0; x < w; x++)
        {
            int    c   = 0;
            size_t bit = (size_t)x * (size_t)m->bits;
            for(int p = 0; p < m->planes; p++)
            {
                int v = (in[(size_t)p * rb + bit / 8] >> (8 - m->bits - (int)(bit % 8))) & ((1 << m->bits) - 1);
                c |= m->planes > 1 ? v << p : v;
            }
            uint8_t *d = &page[(size_t)(y0 + y) * (size_t)m->width + (size_t)(x0 + x)];
            switch(action)
            {
                case RBG_PUT_PSET:
                    *d = (uint8_t)c;
                    break;
                case RBG_PUT_PRESET:
                    *d = (uint8_t)(~c & mask);
                    break;
                case RBG_PUT_AND:
                    *d &= (uint8_t)c;
                    break;
                case RBG_PUT_OR:
                    *d |= (uint8_t)c;
                    break;
                default:
                    *d ^= (uint8_t)c;
                    break;
            }
        }
    return RBG_OK;
}