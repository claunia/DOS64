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
 * @file coord.c
 * @brief Coordinates: VIEW, WINDOW, PMAP, POINT and the graphics cursor (D322).
 *
 * A VIEW's coordinates start at its corner; a VIEW SCREEN's stay the screen's. WINDOW maps onto the VIEW, or onto
 * the whole screen under VIEW SCREEN, by factors kept as doubles and products taken in extended precision, as QBasic
 * computes them, then rounded half to even: what QBasic draws at a half pixel depends on it.
 */

#include <math.h>

#include "graphics/internal.h"

bool rbg_cint(long double value, int *result)
{
    if(!(value > -32768.5L && value < 32767.5L)) return false;
    long double f = floorl(value);
    long double d = value - f;
    long        r = (long)f;
    if(d > 0.5L || (d == 0.5L && (r & 1))) r++;
    *result = (int)r;
    return true;
}

void rbg_frame(const rbg_screen *s, int *origin_x, int *origin_y, int *span_x, int *span_y)
{
    if(s->view_set && !s->view_screen)
    {
        *origin_x = s->view_x1;
        *origin_y = s->view_y1;
        *span_x   = s->view_x2 - s->view_x1;
        *span_y   = s->view_y2 - s->view_y1;
    }
    else
    {
        *origin_x = 0;
        *origin_y = 0;
        *span_x   = s->mode->width - 1;
        *span_y   = s->mode->height - 1;
    }
}

/** WINDOW's units to the frame's pixels, before rounding. */
static void to_pixels(const rbg_screen *s, double lx, double ly, long double *px, long double *py)
{
    int    ox, oy, sx, sy;
    double fx, fy;
    rbg_frame(s, &ox, &oy, &sx, &sy);
    fx  = (double)sx / (s->window_x2 - s->window_x1);
    fy  = (double)sy / (s->window_y2 - s->window_y1);
    *px = ((long double)lx - s->window_x1) * fx;
    *py = s->window_screen ? ((long double)ly - s->window_y1) * fy : ((long double)s->window_y2 - ly) * fy;
}

/** The frame's pixels to WINDOW's units. */
static void to_window(const rbg_screen *s, long double px, long double py, double *lx, double *ly)
{
    int    ox, oy, sx, sy;
    double ix, iy;
    rbg_frame(s, &ox, &oy, &sx, &sy);
    ix  = (s->window_x2 - s->window_x1) / (double)sx;
    iy  = (s->window_y2 - s->window_y1) / (double)sy;
    *lx = (double)(s->window_x1 + px * ix);
    *ly = s->window_screen ? (double)(s->window_y1 + py * iy) : (double)(s->window_y2 - py * iy);
}

int rbg_resolve(const rbg_screen *s, rbg_coord c, double *lx, double *ly, int *px, int *py)
{
    double x = c.x, y = c.y;
    if(c.step)
    {
        x += s->window_set ? s->cursor_lx : s->cursor_x;
        y += s->window_set ? s->cursor_ly : s->cursor_y;
    }
    long double fx = x, fy = y;
    if(s->window_set) to_pixels(s, x, y, &fx, &fy);
    if(!rbg_cint(fx, px) || !rbg_cint(fy, py)) return RB_ERR_OVERFLOW;
    *lx = x;
    *ly = y;
    return RBG_OK;
}

int rbg_resolve_second(const rbg_screen *s, double lx0, double ly0, int px0, int py0, rbg_coord c, double *lx,
                       double *ly, int *px, int *py)
{
    if(c.step)
    {
        c.x += s->window_set ? lx0 : px0;
        c.y += s->window_set ? ly0 : py0;
        c.step = false;
    }
    return rbg_resolve(s, c, lx, ly, px, py);
}

void rbg_cursor_set(rbg_screen *s, double lx, double ly, int px, int py)
{
    s->cursor_x  = px;
    s->cursor_y  = py;
    s->cursor_lx = s->window_set ? lx : px;
    s->cursor_ly = s->window_set ? ly : py;
}

void rbg_cursor_centre(rbg_screen *s)
{
    int px = s->mode->width / 2, py = s->mode->height / 2;
    if(s->view_set && !s->view_screen)
    {
        px = (s->view_x2 - s->view_x1 + 1) / 2;
        py = (s->view_y2 - s->view_y1 + 1) / 2;
    }
    s->cursor_x = px;
    s->cursor_y = py;
    if(s->window_set)
        to_window(s, px, py, &s->cursor_lx, &s->cursor_ly);
    else
    {
        s->cursor_lx = px;
        s->cursor_ly = py;
    }
}

int rbg_view(rbg_screen *s, bool set, bool screen, double x1, double y1, double x2, double y2, bool has_color,
             long color, bool has_border, long border)
{
    const rbg_mode *m = s->mode;
    if(m == NULL) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(!set)
    {
        s->view_set = s->view_screen = false;
        s->view_x1 = s->view_y1 = 0;
        s->view_x2              = m->width - 1;
        s->view_y2              = m->height - 1;
        rbg_cursor_centre(s);
        return RBG_OK;
    }
    int ix1, iy1, ix2, iy2;
    if(!rbg_cint(x1, &ix1) || !rbg_cint(y1, &iy1) || !rbg_cint(x2, &ix2) || !rbg_cint(y2, &iy2)) return RB_ERR_OVERFLOW;
    if(ix1 > ix2)
    {
        int t = ix1;
        ix1   = ix2;
        ix2   = t;
    }
    if(iy1 > iy2)
    {
        int t = iy1;
        iy1   = iy2;
        iy2   = t;
    }
    if(ix1 < 0 || iy1 < 0 || ix2 >= m->width || iy2 >= m->height) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    s->view_set    = true;
    s->view_screen = screen;
    s->view_x1     = ix1;
    s->view_y1     = iy1;
    s->view_x2     = ix2;
    s->view_y2     = iy2;
    uint8_t *p     = s->page[s->active_page];
    if(has_color)
    {
        int c = rbg_color_value(s, color);
        for(int y = iy1; y <= iy2; y++)
            for(int x = ix1; x <= ix2; x++) p[(size_t)y * (size_t)m->width + (size_t)x] = (uint8_t)c;
    }
    if(has_border)
    {
        /* Around the viewport, where the screen has room for it. */
        int c = rbg_color_value(s, border);
        for(int y = iy1 - 1; y <= iy2 + 1; y++)
            for(int x = ix1 - 1; x <= ix2 + 1; x++)
            {
                bool edge = x == ix1 - 1 || x == ix2 + 1 || y == iy1 - 1 || y == iy2 + 1;
                if(edge && x >= 0 && y >= 0 && x < m->width && y < m->height)
                    p[(size_t)y * (size_t)m->width + (size_t)x] = (uint8_t)c;
            }
    }
    rbg_cursor_centre(s);
    return RBG_OK;
}

int rbg_window(rbg_screen *s, bool set, bool screen, double x1, double y1, double x2, double y2)
{
    if(s->mode == NULL) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(!set)
    {
        s->window_set = s->window_screen = false;
        s->cursor_lx                     = s->cursor_x;
        s->cursor_ly                     = s->cursor_y;
        return RBG_OK;
    }
    if(x1 == x2 || y1 == y2) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    s->window_set    = true;
    s->window_screen = screen;
    s->window_x1     = x1 < x2 ? x1 : x2;
    s->window_x2     = x1 < x2 ? x2 : x1;
    s->window_y1     = y1 < y2 ? y1 : y2;
    s->window_y2     = y1 < y2 ? y2 : y1;
    to_window(s, s->cursor_x, s->cursor_y, &s->cursor_lx, &s->cursor_ly);
    return RBG_OK;
}

int rbg_pmap(const rbg_screen *s, double value, long function, double *result)
{
    if(s->mode == NULL || function < 0 || function > 3) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    long double v = value;
    if(s->window_set)
    {
        long double px, py;
        double      lx, ly;
        switch(function)
        {
            case 0:
            case 1:
                to_pixels(s, value, value, &px, &py);
                v = function == 0 ? px : py;
                break;
            default:
                to_window(s, value, value, &lx, &ly);
                *result = function == 2 ? lx : ly;
                return RBG_OK;
        }
    }
    int r;
    if(!rbg_cint(v, &r)) return RB_ERR_OVERFLOW;
    *result = r;
    return RBG_OK;
}

int rbg_point(const rbg_screen *s, double x, double y, long *result)
{
    if(s->mode == NULL) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    double lx, ly;
    int    px, py, ox, oy, sx, sy;
    int    err = rbg_resolve(s, (rbg_coord){x, y, false}, &lx, &ly, &px, &py);
    if(err) return err;
    rbg_frame(s, &ox, &oy, &sx, &sy);
    px += ox;
    py += oy;
    if(px < s->view_x1 || px > s->view_x2 || py < s->view_y1 || py > s->view_y2)
        *result = -1;
    else
        *result = rbg_pixel(s, px, py);
    return RBG_OK;
}

int rbg_point_cursor(const rbg_screen *s, long n, double *result)
{
    if(s->mode == NULL || n < 0 || n > 3) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    int px, py;
    rbg_cint(s->cursor_x, &px);
    rbg_cint(s->cursor_y, &py);
    switch(n)
    {
        case 0:
            *result = px;
            break;
        case 1:
            *result = py;
            break;
        case 2:
            *result = s->window_set ? s->cursor_lx : px;
            break;
        default:
            *result = s->window_set ? s->cursor_ly : py;
            break;
    }
    return RBG_OK;
}