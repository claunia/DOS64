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
 * @file draw.c
 * @brief PSET, PRESET, LINE, CIRCLE and PAINT, pixel for pixel as QBasic draws them (D322).
 *
 * What was measured on QBasic 1.1 decides each rule here:
 *
 * - A line is drawn from its left end, and its minor coordinate is the major one's times the slope plus three
 *   quarters, truncated; a line that leaves the viewport is cut to it first, where it crosses its edges, rounded.
 *   A style's bits go from the top one, from the (cut) line's left end, afresh for each statement;
 *   a box's go on along its sides, in the order: the second corner's row, the first's (both from the left), the
 *   second corner's column, the first's (both from the first corner's row).
 * - A circle is the midpoint circle of the radius rounded to whole pixels, its other axis scaled by the aspect in
 *   256ths, rounded. An arc's ends are the points of their octant whose minor coordinate is the radius times the
 *   angle's sine or cosine, rounded, where the pair of points nearest each diagonal counts as one, the even
 *   octant's (but an arc within one octant has only that octant's points); both ends are drawn, and a negative
 *   angle draws the radius to its end.
 * - PAINT fills the 4-connected region of its point up to the border colour, inside the viewport, run by run; a run
 *   it leaves unchanged stops it. A tile's rows are a byte for each plane (SCREEN 7 to 12) or a byte of packed pixels
 *   (1, 2, 11 and 13), aligned with the screen.
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "graphics/internal.h"

int rbg_color_value(const rbg_screen *s, long color)
{
    const rbg_mode *m = s->mode;
    /* SCREEN 13 keeps the low byte; the other modes take the highest attribute for anything beyond theirs. */
    if(m->attributes == 256) return (int)(color & 255);
    if(color < 0 || color >= m->attributes) return m->attributes - 1;
    return (int)color;
}

int rbg_pixel(const rbg_screen *s, int x, int y)
{
    const rbg_mode *m = s->mode;
    if(x < 0 || y < 0 || x >= m->width || y >= m->height) return -1;
    return s->page[s->active_page][(size_t)y * (size_t)m->width + (size_t)x];
}

void rbg_plot(rbg_screen *s, int x, int y, int color)
{
    int ox, oy, sx, sy;
    rbg_frame(s, &ox, &oy, &sx, &sy);
    x += ox;
    y += oy;
    if(x < s->view_x1 || x > s->view_x2 || y < s->view_y1 || y > s->view_y2) return;
    s->page[s->active_page][(size_t)y * (size_t)s->mode->width + (size_t)x] = (uint8_t)color;
}

/** Plots a pixel of a styled line: only where the style's bit is set, and the style moves on either way. */
static void plot_styled(rbg_screen *s, int x, int y, int color, rbg_style *style)
{
    if(style != NULL)
    {
        bool on = (style->mask >> (15 - (style->index & 15))) & 1;
        style->index++;
        if(!on) return;
    }
    rbg_plot(s, x, y, color);
}

/** Plots at absolute pixel (x, y) when it is inside the viewport. */
static void plot_absolute(rbg_screen *s, long x, long y, int color, rbg_style *style)
{
    if(style != NULL)
    {
        bool on = (style->mask >> (15 - (style->index & 15))) & 1;
        style->index++;
        if(!on) return;
    }
    if(x < s->view_x1 || x > s->view_x2 || y < s->view_y1 || y > s->view_y2) return;
    s->page[s->active_page][(size_t)y * (size_t)s->mode->width + (size_t)x] = (uint8_t)color;
}

/** Where a line crosses x (or y, when vertical), rounded half up: the coordinate along the other axis. */
static long cross_at(long a1, long b1, long a2, long b2, long a)
{
    /* b1 + (b2 - b1) * (a - a1) / (a2 - a1), rounded to the nearest, halves upwards. */
    long num = (b2 - b1) * (a - a1) * 2 + (a2 - a1), den = (a2 - a1) * 2;
    if(den < 0)
    {
        num = -num;
        den = -den;
    }
    long q = num / den;
    if(num % den != 0 && num < 0) q--;
    return b1 + q;
}

/** Cuts the line to the viewport, as QBasic does before drawing it; false when nothing of it is inside. */
static bool clip_line(const rbg_screen *s, long *x1, long *y1, long *x2, long *y2)
{
    for(int round = 0; round < 8; round++)
    {
        int c1 = (*x1 < s->view_x1) | (*x1 > s->view_x2) << 1 | (*y1 < s->view_y1) << 2 | (*y1 > s->view_y2) << 3;
        int c2 = (*x2 < s->view_x1) | (*x2 > s->view_x2) << 1 | (*y2 < s->view_y1) << 2 | (*y2 > s->view_y2) << 3;
        if((c1 | c2) == 0) return true;
        if(c1 & c2) return false;
        int   c  = c1 ? c1 : c2;
        long *px = c1 ? x1 : x2, *py = c1 ? y1 : y2;
        long  x, y;
        if(c & 1)
            x = s->view_x1, y = cross_at(*x1, *y1, *x2, *y2, x);
        else if(c & 2)
            x = s->view_x2, y = cross_at(*x1, *y1, *x2, *y2, x);
        else if(c & 4)
            y = s->view_y1, x = cross_at(*y1, *x1, *y2, *x2, y);
        else
            y = s->view_y2, x = cross_at(*y1, *x1, *y2, *x2, y);
        *px = x;
        *py = y;
    }
    return false;
}

void rbg_draw_line(rbg_screen *s, int fx1, int fy1, int fx2, int fy2, int color, rbg_style *style)
{
    int ox, oy, sx, sy;
    rbg_frame(s, &ox, &oy, &sx, &sy);
    long x1 = (long)fx1 + ox, y1 = (long)fy1 + oy, x2 = (long)fx2 + ox, y2 = (long)fy2 + oy;
    if(x1 > x2)
    {
        long t = x1;
        x1     = x2;
        x2     = t;
        t      = y1;
        y1     = y2;
        y2     = t;
    }
    if(!clip_line(s, &x1, &y1, &x2, &y2)) return;
    long dx = x2 - x1, dy = labs(y2 - y1);
    int  dir = y2 >= y1 ? 1 : -1;
    if(dx >= dy)
        for(long k = 0; k <= dx; k++)
            plot_absolute(s, x1 + k, y1 + dir * (dx ? (4 * k * dy + 3 * dx) / (4 * dx) : 0), color, style);
    else
        for(long k = 0; k <= dy; k++)
            plot_absolute(s, x1 + (4 * k * dx + 3 * dy) / (4 * dy), y1 + dir * k, color, style);
}

/** A row or column of a box, from one end to the other as given. */
static void box_side(rbg_screen *s, int x1, int y1, int x2, int y2, int color, rbg_style *style)
{
    int dx = x2 > x1 ? 1 : x2 < x1 ? -1 : 0, dy = y2 > y1 ? 1 : y2 < y1 ? -1 : 0;
    for(int x = x1, y = y1;; x += dx, y += dy)
    {
        plot_styled(s, x, y, color, style);
        if(x == x2 && y == y2) break;
    }
}

int rbg_pset(rbg_screen *s, rbg_coord at, bool has_color, long color, bool reset)
{
    if(s->mode == NULL) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    double lx, ly;
    int    px, py, err = rbg_resolve(s, at, &lx, &ly, &px, &py);
    if(err) return err;
    int c = has_color ? rbg_color_value(s, color) : reset ? 0 : s->foreground;
    rbg_plot(s, px, py, c);
    s->draw_color = c;
    rbg_cursor_set(s, lx, ly, px, py);
    return RBG_OK;
}

int rbg_line(rbg_screen *s, const rbg_coord *from, rbg_coord to, bool has_color, long color, rbg_line_shape shape,
             bool has_style, long style)
{
    if(s->mode == NULL) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    double lx1, ly1, lx2, ly2;
    int    x1, y1, x2, y2, err;
    if(from != NULL)
        err = rbg_resolve(s, *from, &lx1, &ly1, &x1, &y1);
    else
        err = rbg_resolve(s, (rbg_coord){0, 0, true}, &lx1, &ly1, &x1, &y1);
    if(err) return err;
    if((err = rbg_resolve_second(s, lx1, ly1, x1, y1, to, &lx2, &ly2, &x2, &y2))) return err;
    int       c   = has_color ? rbg_color_value(s, color) : s->foreground;
    rbg_style st  = {(unsigned)style & 0xFFFF, 0};
    s->draw_color = c;
    switch(shape)
    {
        case RBG_LINE:
            rbg_draw_line(s, x1, y1, x2, y2, c, has_style ? &st : NULL);
            break;
        case RBG_BOX:
        {
            int l = x1 < x2 ? x1 : x2, r = x1 < x2 ? x2 : x1;
            box_side(s, l, y2, r, y2, c, has_style ? &st : NULL);
            box_side(s, l, y1, r, y1, c, has_style ? &st : NULL);
            box_side(s, x2, y1, x2, y2, c, has_style ? &st : NULL);
            box_side(s, x1, y1, x1, y2, c, has_style ? &st : NULL);
            break;
        }
        default:
            for(int y = y1 < y2 ? y1 : y2; y <= (y1 < y2 ? y2 : y1); y++)
                for(int x = x1 < x2 ? x1 : x2; x <= (x1 < x2 ? x2 : x1); x++) rbg_plot(s, x, y, c);
            break;
    }
    rbg_cursor_set(s, lx2, ly2, x2, y2);
    return RBG_OK;
}

/** A point of a circle before the aspect scales it. */
typedef struct
{
    int x, y;
} circle_point;

/** The first octant of a midpoint circle, from (0, r) while x <= y: x the minor coordinate, y the major one. */
static size_t circle_octant(int r, circle_point *out)
{
    size_t n = 0;
    int    x = 0, y = r, d = 1 - r;
    while(x <= y)
    {
        out[n++] = (circle_point){x, y};
        if(d < 0)
            d += 2 * x + 3;
        else
        {
            d += 2 * (x - y) + 5;
            y--;
        }
        x++;
    }
    return n;
}

/** The point at index i of octant o (0 to 7, counter-clockwise from the right), in counter-clockwise order. */
static circle_point octant_point(const circle_point *oct, size_t n, int o, size_t i)
{
    circle_point p = (o & 1) ? oct[n - 1 - i] : oct[i];
    switch(o)
    {
        case 0:
            return (circle_point){p.y, p.x};
        case 1:
            return (circle_point){p.x, p.y};
        case 2:
            return (circle_point){-p.x, p.y};
        case 3:
            return (circle_point){-p.y, p.x};
        case 4:
            return (circle_point){-p.y, -p.x};
        case 5:
            return (circle_point){-p.x, -p.y};
        case 6:
            return (circle_point){p.x, -p.y};
        default:
            return (circle_point){p.y, -p.x};
    }
}

/** Where an arc's end at angle a is: its octant and the index of its point there. */
static void arc_end(const circle_point *oct, size_t n, int r, double a, int *octant, size_t *index)
{
    int o = (int)(a / (M_PI / 4));
    if(o > 7) o = 7;
    if(o < 0) o = 0;
    bool y_minor = o == 0 || o == 3 || o == 4 || o == 7;
    int  m;
    if(!rbg_cint((long double)r * (y_minor ? sin(a) : cos(a)), &m)) m = 0;
    size_t best   = 0;
    int    best_d = -1;
    for(size_t i = 0; i < n; i++)
    {
        circle_point p = octant_point(oct, n, o, i);
        int          d = abs((y_minor ? p.y : p.x) - m);
        if(best_d < 0 || d < best_d)
        {
            best   = i;
            best_d = d;
        }
    }
    /* An odd octant starts where the even one before it ends: its first point, the other of the pair nearest the
     * diagonal, is never an end, and is where the even octant's last point is. */
    if((o & 1) && best == 0)
    {
        o--;
        best = n - 1;
    }
    *octant = o;
    *index  = best;
}

/** Where a point of an octant is along the circle, counter-clockwise from the right. */
static long arc_key(size_t n, int o, size_t i)
{
    if((o & 1) && i == 0) return (long)(o - 1) * (long)n + (long)n - 1;
    return (long)o * (long)n + (long)i;
}

/** A circle's point scaled by the aspect, in 256ths, along y (scale_y) or along x. */
static circle_point circle_scale(circle_point p, int aspect, bool scale_y)
{
    int v = scale_y ? p.y : p.x, a = abs(v);
    a = (a * aspect + 128) >> 8;
    v = v < 0 ? -a : a;
    return scale_y ? (circle_point){p.x, v} : (circle_point){v, p.y};
}

int rbg_circle(rbg_screen *s, rbg_coord centre, double radius, bool has_color, long color, bool has_start, double start,
               bool has_end, double end, bool has_aspect, double aspect)
{
    const rbg_mode *m = s->mode;
    if(m == NULL) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    const double two_pi = (float)(2 * M_PI);
    if((has_start && fabs(start) > two_pi) || (has_end && fabs(end) > two_pi)) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    double lx, ly;
    int    cx, cy, err = rbg_resolve(s, centre, &lx, &ly, &cx, &cy);
    if(err) return err;
    long double rp = fabs(radius);
    if(s->window_set)
    {
        int ox, oy, sx, sy;
        rbg_frame(s, &ox, &oy, &sx, &sy);
        rp *= (double)sx / (s->window_x2 - s->window_x1);
    }
    int r;
    if(!rbg_cint(rp, &r)) return RB_ERR_OVERFLOW;
    /* The aspect in 256ths: of y when it is at most 1, of x by its inverse otherwise. */
    int  scale   = m->aspect;
    bool scale_y = true;
    if(has_aspect)
    {
        double a = fabs(aspect);
        if(a <= 1)
        {
            if(!rbg_cint((long double)a * 256, &scale)) return RB_ERR_OVERFLOW;
        }
        else
        {
            if(!rbg_cint(256.0L / a, &scale)) return RB_ERR_OVERFLOW;
            scale_y = false;
        }
    }
    int c             = has_color ? rbg_color_value(s, color) : s->foreground;
    s->draw_color     = c;
    circle_point *oct = malloc(sizeof(circle_point) * ((size_t)r + 2));
    if(oct == NULL) return RB_ERR_OUT_OF_MEMORY;
    size_t n   = circle_octant(r, oct);
    bool   arc = has_start || has_end;
    int    so = 0, eo = 7;
    size_t si = 0, ei = n - 1;
    if(arc)
    {
        arc_end(oct, n, r, has_start ? fabs(start) : 0, &so, &si);
        arc_end(oct, n, r, has_end ? fabs(end) : two_pi, &eo, &ei);
    }
    long skey = (long)so * (long)n + (long)si, ekey = (long)eo * (long)n + (long)ei;
    /* An arc within one octant takes that octant's points alone, not the diagonal's other point. */
    bool one_octant = so == eo && si <= ei;
    for(int o = 0; o < 8; o++)
        for(size_t i = 0; i < n; i++)
        {
            long key = arc_key(n, o, i);
            if(arc && one_octant ? o != so || i < si || i > ei
                                 : arc && (skey <= ekey ? (key < skey || key > ekey) : (key < skey && key > ekey)))
                continue;
            circle_point p = circle_scale(octant_point(oct, n, o, i), scale, scale_y);
            rbg_plot(s, cx + p.x, cy - p.y, c);
        }
    if(has_start && start < 0)
    {
        circle_point p = circle_scale(octant_point(oct, n, so, si), scale, scale_y);
        rbg_draw_line(s, cx, cy, cx + p.x, cy - p.y, c, NULL);
    }
    if(has_end && end < 0)
    {
        circle_point p = circle_scale(octant_point(oct, n, eo, ei), scale, scale_y);
        rbg_draw_line(s, cx, cy, cx + p.x, cy - p.y, c, NULL);
    }
    free(oct);
    rbg_cursor_set(s, lx, ly, cx, cy);
    return RBG_OK;
}

/** The colour a tile gives absolute pixel (x, y). */
static int tile_color(const rbg_mode *m, const uint8_t *tile, size_t length, int x, int y)
{
    if(m->planes > 1)
    {
        size_t rows = (length + (size_t)m->planes - 1) / (size_t)m->planes, row = (size_t)y % rows;
        int    bit = 7 - (x & 7), c = 0;
        for(int p = 0; p < m->planes; p++)
        {
            size_t i = row * (size_t)m->planes + (size_t)p;
            if(i < length) c |= ((tile[i] >> bit) & 1) << p;
        }
        return c;
    }
    int per_byte = 8 / m->bits;
    int shift    = 8 - m->bits * (x % per_byte + 1);
    return (tile[(size_t)y % length] >> shift) & ((1 << m->bits) - 1);
}

/** Whether the tile's row for absolute row y is the background's, which never counts as painted. */
static bool tile_row_is_background(const rbg_mode *m, const uint8_t *tile, size_t length, int y,
                                   const uint8_t *background, size_t background_length)
{
    if(tile == NULL || background == NULL || background_length == 0) return false;
    size_t row = m->planes > 1 ? (size_t)m->planes : 1, rows = (length + row - 1) / row, r = (size_t)y % rows;
    for(size_t i = 0; i < row; i++)
    {
        uint8_t t = r * row + i < length ? tile[r * row + i] : 0, b = i < background_length ? background[i] : 0;
        if(t != b) return false;
    }
    return true;
}

int rbg_flood(rbg_screen *s, int x, int y, int color, const uint8_t *tile, size_t tile_length, int border,
              const uint8_t *background, size_t background_length)
{
    const rbg_mode *m = s->mode;
    int             ox, oy, sx, sy;
    rbg_frame(s, &ox, &oy, &sx, &sy);
    x += ox;
    y += oy;
    if(x < s->view_x1 || x > s->view_x2 || y < s->view_y1 || y > s->view_y2) return RBG_OK;
    uint8_t *p    = s->page[s->active_page];
    size_t   w    = (size_t)m->width;
    /*
     * QBasic paints a row's run between borders, then the runs above and below it. A run the paint leaves as it was
     * counts as painted already, and the paint goes no further from it: that is where a tile stops on a background
     * that looks like one of its rows, unless PAINT's background names that row.
     */
    uint8_t *seen = calloc(w * (size_t)m->height, 1);
    size_t   cap = 1024, top = 0;
    int     *stack = malloc(cap * 2 * sizeof(int));
    if(seen == NULL || stack == NULL)
    {
        free(seen);
        free(stack);
        return RB_ERR_OUT_OF_MEMORY;
    }
    stack[top * 2]     = x;
    stack[top * 2 + 1] = y;
    top++;
    while(top > 0)
    {
        top--;
        int    cx = stack[top * 2], cy = stack[top * 2 + 1];
        size_t row = (size_t)cy * w;
        if(seen[row + (size_t)cx] || p[row + (size_t)cx] == border) continue;
        int l = cx, r = cx;
        while(l > s->view_x1 && p[row + (size_t)l - 1] != border) l--;
        while(r < s->view_x2 && p[row + (size_t)r + 1] != border) r++;
        bool changed = tile_row_is_background(m, tile, tile_length, cy, background, background_length);
        for(int i = l; i <= r; i++)
        {
            uint8_t c = (uint8_t)(tile != NULL ? tile_color(m, tile, tile_length, i, cy) : color);
            if(p[row + (size_t)i] != c) changed = true;
            p[row + (size_t)i]    = c;
            seen[row + (size_t)i] = 1;
        }
        if(!changed) continue;
        for(int dy = -1; dy <= 1; dy += 2)
        {
            int ny = cy + dy;
            if(ny < s->view_y1 || ny > s->view_y2) continue;
            size_t nrow = (size_t)ny * w;
            for(int i = l; i <= r; i++)
            {
                if(seen[nrow + (size_t)i] || p[nrow + (size_t)i] == border) continue;
                if(i > l && !seen[nrow + (size_t)i - 1] && p[nrow + (size_t)i - 1] != border) continue;
                if(top == cap)
                {
                    int *grown = realloc(stack, cap * 4 * sizeof(int));
                    if(grown == NULL)
                    {
                        free(seen);
                        free(stack);
                        return RB_ERR_OUT_OF_MEMORY;
                    }
                    stack = grown;
                    cap *= 2;
                }
                stack[top * 2]     = i;
                stack[top * 2 + 1] = ny;
                top++;
            }
        }
    }
    free(seen);
    free(stack);
    return RBG_OK;
}

int rbg_paint(rbg_screen *s, rbg_coord at, bool has_color, long color, const uint8_t *tile, size_t tile_length,
              bool has_border, long border, const uint8_t *background, size_t background_length)
{
    const rbg_mode *m = s->mode;
    if(m == NULL) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(tile != NULL)
    {
        if(tile_length == 0 || tile_length > 64) return RB_ERR_ILLEGAL_FUNCTION_CALL;
        /* A background the tile has in two rows running would stop QBasic's painting: it refuses it. */
        size_t row = m->planes > 1 ? (size_t)m->planes : 1, rows = (tile_length + row - 1) / row;
        if(background != NULL && background_length > 0)
            for(size_t r = 0; r + 1 < rows; r++)
            {
                bool same = true;
                for(size_t i = 0; i < row * 2 && same; i++)
                {
                    size_t  t = r * row + i;
                    uint8_t b = i % row < background_length ? background[i % row] : 0;
                    same      = (t < tile_length ? tile[t] : 0) == b;
                }
                if(same) return RB_ERR_ILLEGAL_FUNCTION_CALL;
            }
    }
    double lx, ly;
    int    px, py, err = rbg_resolve(s, at, &lx, &ly, &px, &py);
    if(err) return err;
    int c = has_color && tile == NULL ? rbg_color_value(s, color) : s->foreground;
    int b = has_border ? rbg_color_value(s, border) : c;
    if(tile == NULL) s->draw_color = c;
    if((err = rbg_flood(s, px, py, c, tile, tile_length, b, background, background_length))) return err;
    rbg_cursor_set(s, lx, ly, px, py);
    return RBG_OK;
}