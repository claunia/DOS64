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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file tools.c
 * @brief PAINT.APP's drawing tools as pure functions on the picture's pixel buffer (D466, D469).
 *
 * The behaviors follow GEM Paint 2.01 as observed running in the MS-DOS VM: the pattern's half
 * dither is a one-pixel checkerboard aligned to the picture, the brush stamps its tip with the
 * top left at the pointer, the width thickens the line and the pencil with a square brush centered
 * on the path, the fill spreads over the contiguous pixels of the seed's own index, and the
 * Selection menu's Clear paints the rectangle white. D469 adds the Brush Shape dialog's tips,
 * generated procedurally in seven families of five sizes, the tip-masked stamps that use them,
 * and the crop the Size Picture dialog resizes pictures with.
 *
 * This file is pure logic: no Sapphire calls, so the host's unit tests exercise it directly.
 */

#include "tools.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

int pt_pattern_pixel(pt_pattern pat, int x, int y)
{
    if(pat.tile) return pat.tile[(y & 15) * 16 + (x & 15)] & 15;
    if(pat.kind == 0) return pat.fg;
    return ((x + y) & 1) ? pat.bg : pat.fg;
}

static void plot_index(pt_image *img, int x, int y, int index)
{
    if(x < 0 || y < 0 || x >= img->width || y >= img->height) return;
    img->pixels[(size_t)y * img->width + x] = (uint8_t)(index & 15);
}

void pt_plot(pt_image *img, int x, int y, pt_pattern pat, bool transparent)
{
    int index = pt_pattern_pixel(pat, x, y);

    if(transparent && pat.tile && index == 0) return;
    if(transparent && !pat.tile && pat.kind != 0 && index == pat.bg) return;
    plot_index(img, x, y, index);
}

void pt_stamp(pt_image *img, int x, int y, int w, int h, pt_pattern pat, bool transparent)
{
    for(int dy = 0; dy < h; dy++)
        for(int dx = 0; dx < w; dx++)
            pt_plot(img, x + dx, y + dy, pat, transparent);
}

void pt_stamp_line(pt_image *img, int x0, int y0, int x1, int y1, int w, int h, pt_pattern pat,
                   bool transparent)
{
    int dx = abs(x1 - x0), dy = abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx - dy;

    for(;;)
    {
        pt_stamp(img, x0, y0, w, h, pat, transparent);

        if(x0 == x1 && y0 == y1) break;

        int e2 = 2 * err;
        if(e2 > -dy) { err -= dy; x0 += sx; }
        if(e2 < dx)  { err += dx; y0 += sy; }
    }
}

void pt_thick_line(pt_image *img, int x0, int y0, int x1, int y1, int width, uint8_t ink)
{
    int dx = abs(x1 - x0), dy = abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx - dy;
    int half = (width - 1) / 2;

    if(width < 1) width = 1;

    for(;;)
    {
        for(int oy = 0; oy < width; oy++)
            for(int ox = 0; ox < width; ox++)
                plot_index(img, x0 - half + ox, y0 - half + oy, ink);

        if(x0 == x1 && y0 == y1) break;

        int e2 = 2 * err;
        if(e2 > -dy) { err -= dy; x0 += sx; }
        if(e2 < dx)  { err += dx; y0 += sy; }
    }
}

void pt_flood_fill(pt_image *img, int x, int y, pt_pattern pat, bool transparent)
{
    if(x < 0 || y < 0 || x >= img->width || y >= img->height) return;

    uint8_t seed = img->pixels[(size_t)y * img->width + x];
    uint8_t *seen = calloc((size_t)img->width * img->height, 1);
    /* Each processed pixel pushes at most four neighbours, so four times the pixels suffices. */
    int *stack = malloc(sizeof(int) * 4 * (size_t)img->width * img->height);

    if(!seen || !stack)
    {
        free(seen);
        free(stack);
        return;
    }

    int top = 0;
    stack[top++] = y * img->width + x;

    while(top > 0)
    {
        int p = stack[--top];
        int px = p % img->width, py = p / img->width;

        if(seen[p]) continue;
        seen[p] = 1;

        if(img->pixels[p] != seed) continue;

        pt_plot(img, px, py, pat, transparent);

        if(px > 0) stack[top++] = p - 1;
        if(px < img->width - 1) stack[top++] = p + 1;
        if(py > 0) stack[top++] = p - img->width;
        if(py < img->height - 1) stack[top++] = p + img->width;
    }

    free(seen);
    free(stack);
}

/* Normalizes a corner pair into x0 <= x1, y0 <= y1. */
static void norm(int *x0, int *y0, int *x1, int *y1)
{
    if(*x0 > *x1) { int t = *x0; *x0 = *x1; *x1 = t; }
    if(*y0 > *y1) { int t = *y0; *y0 = *y1; *y1 = t; }
}

void pt_fill_rect(pt_image *img, int x0, int y0, int x1, int y1, pt_pattern pat, bool transparent)
{
    norm(&x0, &y0, &x1, &y1);

    for(int y = y0; y <= y1; y++)
        for(int x = x0; x <= x1; x++)
            pt_plot(img, x, y, pat, transparent);
}

void pt_fill_round_rect(pt_image *img, int x0, int y0, int x1, int y1, int radius, pt_pattern pat,
                        bool transparent)
{
    norm(&x0, &y0, &x1, &y1);

    int w = x1 - x0, h = y1 - y0;
    if(radius < 0) radius = 0;
    if(radius > w / 2) radius = w / 2;
    if(radius > h / 2) radius = h / 2;

    for(int y = y0; y <= y1; y++)
    {
        int dy = 0;
        if(y < y0 + radius) dy = y0 + radius - y;
        else if(y > y1 - radius) dy = y - (y1 - radius);

        int inset = 0;
        if(dy > 0)
        {
            /* The corner arc: the row starts radius - sqrt(radius^2 - dy^2) pixels in from the
             * side, the horizontal inset where the circle of the radius passes. */
            int r2 = radius * radius, d2 = dy * dy;
            int root = 0;

            while((root + 1) * (root + 1) <= r2 - d2) root++;
            inset = radius - root;
        }

        for(int x = x0 + inset; x <= x1 - inset; x++)
            pt_plot(img, x, y, pat, transparent);
    }
}

void pt_fill_ellipse(pt_image *img, int x0, int y0, int x1, int y1, pt_pattern pat, bool transparent)
{
    norm(&x0, &y0, &x1, &y1);

    double cx = (x0 + x1) / 2.0, cy = (y0 + y1) / 2.0;
    double rx = (x1 - x0) / 2.0, ry = (y1 - y0) / 2.0;

    if(rx < 0.5) rx = 0.5;
    if(ry < 0.5) ry = 0.5;

    for(int y = y0; y <= y1; y++)
    {
        double ny = (y - cy) / ry;
        double s = 1.0 - ny * ny;
        if(s < 0) continue;

        /* The row's ends round from the centre, which falls between two pixels in a box of even width, and
         * stay inside the box. */
        double hw = rx * sqrt(s);
        int    xa = (int)floor(cx - hw + 0.5), xb = (int)floor(cx + hw + 0.5);

        if(xa < x0) xa = x0;
        if(xb > x1) xb = x1;

        for(int x = xa; x <= xb; x++)
            pt_plot(img, x, y, pat, transparent);
    }
}

/* Fills the polygon of n points with even-odd scanline spans. */
void pt_fill_polygon(pt_image *img, const int *xs, const int *ys, int n, pt_pattern pat,
                     bool transparent)
{
    if(n < 3) return;

    int ymin = ys[0], ymax = ys[0];
    for(int i = 1; i < n; i++)
    {
        if(ys[i] < ymin) ymin = ys[i];
        if(ys[i] > ymax) ymax = ys[i];
    }

    int *nodes = malloc(sizeof(int) * (size_t)n * 2);
    if(!nodes) return;

    for(int y = ymin; y <= ymax; y++)
    {
        int count = 0;
        for(int i = 0; i < n; i++)
        {
            int j = (i + 1) % n;
            int yi = ys[i], yj = ys[j];

            if((yi <= y && yj > y) || (yj <= y && yi > y))
            {
                int x = xs[i] + (y - yi) * (xs[j] - xs[i]) / (yj - yi);
                nodes[count++] = x;
            }
        }

        /* Sort the crossings and fill between the pairs. */
        for(int i = 0; i < count; i++)
            for(int j = i + 1; j < count; j++)
                if(nodes[j] < nodes[i]) { int t = nodes[i]; nodes[i] = nodes[j]; nodes[j] = t; }

        for(int i = 0; i + 1 < count; i += 2)
            for(int x = nodes[i]; x <= nodes[i + 1]; x++)
                pt_plot(img, x, y, pat, transparent);
    }

    free(nodes);

    /* The scanline rule leaves out a pointy end's row, so the vertices go in directly. */
    for(int i = 0; i < n; i++)
        pt_plot(img, xs[i], ys[i], pat, transparent);
}

void pt_fill_triangle(pt_image *img, int x0, int y0, int x1, int y1, pt_pattern pat, bool transparent)
{
    /* The right angle stays at the (x0, y0) corner, the legs along the box's edges. */
    int xs[3] = {x0, x1, x0};
    int ys[3] = {y0, y0, y1};
    pt_fill_polygon(img, xs, ys, 3, pat, transparent);
}

void pt_fill_pie(pt_image *img, int x0, int y0, int x1, int y1, pt_pattern pat, bool transparent)
{
    /* The quarter ellipse with its corner at (x0, y0), opening towards (x1, y1). */
    int rx = x1 - x0, ry = y1 - y0;
    int sx = rx < 0 ? -1 : 1, sy = ry < 0 ? -1 : 1;
    if(rx < 0) rx = -rx;
    if(ry < 0) ry = -ry;
    if(rx < 1) rx = 1;
    if(ry < 1) ry = 1;

    int n = 4 * (rx + ry) + 8;
    if(n > 256) n = 256;

    int *xs = malloc(sizeof(int) * (size_t)n);
    int *ys = malloc(sizeof(int) * (size_t)n);
    if(!xs || !ys)
    {
        free(xs);
        free(ys);
        return;
    }

    int count = 0;
    xs[count] = x0; ys[count] = y0; count++;
    for(int i = 0; i <= n - 2; i++)
    {
        double a = (3.14159265358979 / 2.0) * i / (n - 2);
        xs[count] = x0 + (int)(sx * rx * cos(a) + 0.5);
        ys[count] = y0 + (int)(sy * ry * sin(a) + 0.5);
        count++;
    }

    pt_fill_polygon(img, xs, ys, count, pat, transparent);

    free(xs);
    free(ys);
}

/* Clips a rectangle to the picture, returning false when nothing remains. */
static bool clip_rect(pt_image *img, int *x0, int *y0, int *x1, int *y1)
{
    norm(x0, y0, x1, y1);
    if(*x0 < 0) *x0 = 0;
    if(*y0 < 0) *y0 = 0;
    if(*x1 >= img->width) *x1 = img->width - 1;
    if(*y1 >= img->height) *y1 = img->height - 1;
    return *x0 <= *x1 && *y0 <= *y1;
}

void pt_clear_rect(pt_image *img, int x0, int y0, int x1, int y1)
{
    if(!clip_rect(img, &x0, &y0, &x1, &y1)) return;

    for(int y = y0; y <= y1; y++)
        memset(img->pixels + (size_t)y * img->width + x0, 0, (size_t)(x1 - x0 + 1));
}

void pt_complement_rect(pt_image *img, int x0, int y0, int x1, int y1)
{
    if(!clip_rect(img, &x0, &y0, &x1, &y1)) return;

    for(int y = y0; y <= y1; y++)
        for(int x = x0; x <= x1; x++)
        {
            uint8_t *p = img->pixels + (size_t)y * img->width + x;
            *p = (uint8_t)(15 - (*p & 15));
        }
}

void pt_flip_h(pt_image *img, int x0, int y0, int x1, int y1)
{
    if(!clip_rect(img, &x0, &y0, &x1, &y1)) return;

    uint8_t *row = malloc((size_t)(x1 - x0 + 1));
    if(!row) return;

    for(int y = y0; y <= y1; y++)
    {
        uint8_t *p = img->pixels + (size_t)y * img->width + x0;
        memcpy(row, p, (size_t)(x1 - x0 + 1));
        for(int x = x0; x <= x1; x++)
            p[x - x0] = row[x1 - x];
    }

    free(row);
}

void pt_flip_v(pt_image *img, int x0, int y0, int x1, int y1)
{
    if(!clip_rect(img, &x0, &y0, &x1, &y1)) return;

    int w = x1 - x0 + 1;
    uint8_t *row = malloc((size_t)w);
    if(!row) return;

    for(int y = y0; y < (y0 + y1) / 2 + 1; y++)
    {
        int other = y0 + y1 - y;
        if(other == y) break;
        uint8_t *a = img->pixels + (size_t)y * img->width + x0;
        uint8_t *b = img->pixels + (size_t)other * img->width + x0;
        memcpy(row, a, (size_t)w);
        memcpy(a, b, (size_t)w);
        memcpy(b, row, (size_t)w);
    }

    free(row);
}

void pt_plot_coverage(pt_image *img, int x, int y, const uint8_t *coverage, int w, int h, uint8_t ink)
{
    for(int dy = 0; dy < h; dy++)
        for(int dx = 0; dx < w; dx++)
            if(coverage[(size_t)dy * w + dx] >= 128)
                plot_index(img, x + dx, y + dy, ink);
}

/* ----- The brush's tips (D472). */

/* The families' sizes, width then height, increasing with the size index; all within PT_TIP_MAX.
 * They reproduce the tips of the original's high-resolution resource variant pixel for pixel, and
 * the largest square is the 14 by 12 solid rectangle its dialog opens with selected. */
static const uint8_t tip_dims[PT_TIP_FAMILY_COUNT][PT_TIP_SIZES][2] = {
    {{1, 11}, {1, 5}, {2, 5}, {2, 8}, {2, 12}},      /* PT_TIP_VBAR */
    {{13, 1}, {7, 1}, {6, 1}, {10, 1}, {14, 1}},     /* PT_TIP_HBAR */
    {{5, 9}, {3, 5}, {6, 5}, {9, 8}, {13, 12}},      /* PT_TIP_DIAG_UP */
    {{5, 9}, {3, 5}, {6, 5}, {9, 8}, {13, 12}},      /* PT_TIP_DIAG_DOWN */
    {{8, 6}, {6, 4}, {7, 7}, {11, 11}, {13, 13}},    /* PT_TIP_DIAMOND */
    {{15, 11}, {11, 7}, {7, 6}, {12, 11}, {14, 14}}, /* PT_TIP_CIRCLE */
    {{2, 1}, {4, 3}, {6, 6}, {10, 8}, {14, 12}},     /* PT_TIP_SQUARE */
};

/* The solid circles' semi-axes in quarter pixels, per size; the two smallest sizes are dotted
 * outlines and take no axes. */
static const uint8_t circle_axes[PT_TIP_SIZES][2] = {{0, 0}, {0, 0}, {14, 11}, {24, 22}, {27, 27}};

void pt_tip_make(pt_tip *tip, int family, int size)
{
    memset(tip, 0, sizeof(*tip));

    if(family < 0 || family >= PT_TIP_FAMILY_COUNT) family = PT_TIP_SQUARE;
    if(size < 0 || size >= PT_TIP_SIZES) size = PT_TIP_SIZES - 1;

    int w = tip_dims[family][size][0];
    int h = tip_dims[family][size][1];

    if(w > PT_TIP_MAX) w = PT_TIP_MAX;
    if(h > PT_TIP_MAX) h = PT_TIP_MAX;

    tip->w = w;
    tip->h = h;

    /* The two smallest sizes of the round families are dotted outlines rather than solid shapes:
     * the boundary of the shape that fills the tip's box, keeping every other pixel. */
    if((family == PT_TIP_DIAMOND || family == PT_TIP_CIRCLE) && size < 2)
    {
        bool filled[PT_TIP_MAX * PT_TIP_MAX];

        for(int y = 0; y < h; y++)
            for(int x = 0; x < w; x++)
            {
                if(family == PT_TIP_DIAMOND)
                {
                    /* The largest diamond inside the box, the one touching all four of its edges. */
                    int rx = (w - 1) + (w % 2 == 0), ry = (h - 1) + (h % 2 == 0);
                    filled[y * PT_TIP_MAX + x] =
                        abs(2 * x - (w - 1)) + abs(2 * y - (h - 1)) <= (rx > ry ? rx : ry);
                }
                else
                {
                    /* The ellipse inscribed in the box. */
                    int a4 = 2 * w, b4 = 2 * h;
                    int u = 4 * x - 2 * (w - 1), v = 4 * y - 2 * (h - 1);
                    filled[y * PT_TIP_MAX + x] =
                        (u * b4) * (u * b4) + (v * a4) * (v * a4) < (a4 * b4) * (a4 * b4);
                }
            }

        for(int y = 0; y < h; y++)
            for(int x = 0; x < w; x++)
            {
                if(!filled[y * PT_TIP_MAX + x] || (x + y) % 2 != 0) continue;
                if(x == 0 || y == 0 || x == w - 1 || y == h - 1 || !filled[y * PT_TIP_MAX + x - 1] ||
                   !filled[y * PT_TIP_MAX + x + 1] || !filled[(y - 1) * PT_TIP_MAX + x] ||
                   !filled[(y + 1) * PT_TIP_MAX + x])
                    tip->rows[y] |= (uint16_t)(0x8000 >> x);
            }
        return;
    }

    for(int y = 0; y < h; y++)
        for(int x = 0; x < w; x++)
        {
            bool on = false;

            switch(family)
            {
                case PT_TIP_VBAR:
                    /* The two smallest sizes are dotted, every other row. */
                    on = size < 2 ? y % 2 == 0 : true;
                    break;
                case PT_TIP_HBAR:
                    /* The two smallest sizes are dotted, every third column. */
                    on = size < 2 ? x % 3 == 0 : true;
                    break;
                case PT_TIP_DIAG_UP:
                    /* The two smallest sizes are one-pixel lines; the rest are solid bands whose
                     * thickness grows with the size. */
                    on = size < 2 ? y == (h - 1) - 2 * x
                                  : abs(y * (w - 1) - (h - 1) * (w - 1 - x)) < (w - 1);
                    break;
                case PT_TIP_DIAG_DOWN:
                    on = size < 2 ? y == 2 * x : abs(y * (w - 1) - (h - 1) * x) < (w - 1);
                    break;
                case PT_TIP_DIAMOND:
                    on = abs(2 * x - (w - 1)) + abs(2 * y - (h - 1)) <= (w - 1);
                    break;
                case PT_TIP_CIRCLE:
                {
                    /* An ellipse around the box's centre, its semi-axes per size. */
                    int a4 = circle_axes[size][0], b4 = circle_axes[size][1];
                    int u = 4 * x - 2 * (w - 1), v = 4 * y - 2 * (h - 1);
                    on = (u * b4) * (u * b4) + (v * a4) * (v * a4) < (a4 * b4) * (a4 * b4);
                    break;
                }
                default: on = true; break; /* the square: the whole rectangle */
            }

            if(on) tip->rows[y] |= (uint16_t)(0x8000 >> x);
        }
}

bool pt_tip_pixel(const pt_tip *tip, int x, int y)
{
    if(x < 0 || y < 0 || x >= tip->w || y >= tip->h || y >= PT_TIP_MAX) return false;
    return (tip->rows[y] & (uint16_t)(0x8000 >> x)) != 0;
}

void pt_stamp_tip(pt_image *img, int x, int y, const pt_tip *tip, pt_pattern pat, bool transparent)
{
    for(int dy = 0; dy < tip->h; dy++)
        for(int dx = 0; dx < tip->w; dx++)
            if(pt_tip_pixel(tip, dx, dy)) pt_plot(img, x + dx, y + dy, pat, transparent);
}

void pt_stamp_line_tip(pt_image *img, int x0, int y0, int x1, int y1, const pt_tip *tip,
                       pt_pattern pat, bool transparent)
{
    int dx = abs(x1 - x0), dy = abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx - dy;

    for(;;)
    {
        pt_stamp_tip(img, x0, y0, tip, pat, transparent);

        if(x0 == x1 && y0 == y1) break;

        int e2 = 2 * err;
        if(e2 > -dy) { err -= dy; x0 += sx; }
        if(e2 < dx)  { err += dx; y0 += sy; }
    }
}

/* Stamps the tip scaled so its bounding box is size by size pixels, with its top left at (x, y):
 * the width slider's mark size for the brush and the eraser (D480). Each destination pixel
 * samples the tip at its own centre, so a size of 1 still plots the tip's middle pixel. */
void pt_stamp_tip_sized(pt_image *img, int x, int y, const pt_tip *tip, int size, pt_pattern pat,
                        bool transparent)
{
    if(size < 1 || tip->w < 1 || tip->h < 1) return;

    for(int dy = 0; dy < size; dy++)
        for(int dx = 0; dx < size; dx++)
        {
            int sx = (2 * dx + 1) * tip->w / (2 * size);
            int sy = (2 * dy + 1) * tip->h / (2 * size);

            if(sx >= tip->w) sx = tip->w - 1;
            if(sy >= tip->h) sy = tip->h - 1;

            if(pt_tip_pixel(tip, sx, sy)) pt_plot(img, x + dx, y + dy, pat, transparent);
        }
}

/* Stamps the sized tip at every point of the line from (x0, y0) to (x1, y1), so a fast drag
 * leaves no gaps between the mouse's events. */
void pt_stamp_line_tip_sized(pt_image *img, int x0, int y0, int x1, int y1, const pt_tip *tip,
                             int size, pt_pattern pat, bool transparent)
{
    int dx = abs(x1 - x0), dy = abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx - dy;

    for(;;)
    {
        pt_stamp_tip_sized(img, x0, y0, tip, size, pat, transparent);

        if(x0 == x1 && y0 == y1) break;

        int e2 = 2 * err;
        if(e2 > -dy) { err -= dy; x0 += sx; }
        if(e2 < dx)  { err += dx; y0 += sy; }
    }
}

/* The filled arched triangle through three points (D480): each side is a quadratic curve from
 * one point to the next whose control point lies beyond the side's midpoint, away from the
 * third point, so every side bulges outward by half the triangle's height at that side. The
 * boundary is sampled into a polygon and filled with it. */
void pt_fill_arched_triangle(pt_image *img, int ax, int ay, int bx, int by, int cx, int cy,
                             pt_pattern pat, bool transparent)
{
    enum { SEG = 24 };
    int xs[3 * SEG], ys[3 * SEG];
    int px[3] = {ax, bx, cx}, py[3] = {ay, by, cy};
    int n = 0;

    for(int s = 0; s < 3; s++)
    {
        int x0 = px[s], y0 = py[s];
        int x1 = px[(s + 1) % 3], y1 = py[(s + 1) % 3];
        int x2 = px[(s + 2) % 3], y2 = py[(s + 2) % 3];

        /* The control point: the side's midpoint pushed away from the third point by the same
         * again, so the curve's middle bulges outward by half that distance. */
        int mx = (x0 + x1) - x2, my = (y0 + y1) - y2;

        for(int i = 0; i < SEG; i++)
        {
            double t = (double)i / SEG, u = 1.0 - t;

            xs[n]   = (int)(u * u * x0 + 2 * u * t * mx + t * t * x1 + 0.5);
            ys[n++] = (int)(u * u * y0 + 2 * u * t * my + t * t * y1 + 0.5);
        }
    }

    pt_fill_polygon(img, xs, ys, n, pat, transparent);
}

int pt_crop(pt_image *img, int w, int h)
{
    if(w < 1 || h < 1) return -1;

    uint8_t *pixels = calloc((size_t)w * h, 1);

    if(!pixels) return -1;

    int cw = w < img->width ? w : img->width;
    int ch = h < img->height ? h : img->height;

    for(int y = 0; y < ch; y++)
        memcpy(pixels + (size_t)y * w, img->pixels + (size_t)y * img->width, (size_t)cw);

    free(img->pixels);
    img->pixels = pixels;
    img->width  = w;
    img->height = h;
    return 0;
}

void pt_size_dims(int mode, int target, int w, int h, int desk_w, int desk_h, int *out_w, int *out_h)
{
    while(mode != target)
    {
        switch(mode)
        {
            case PT_MODE_QUARTER: /* Quarter -> Half: the width doubles */
                w *= 2;
                mode = PT_MODE_HALF;
                break;

            case PT_MODE_HALF:
                if(target == PT_MODE_QUARTER) /* Half -> Quarter: the width halves */
                {
                    w /= 2;
                    mode = PT_MODE_QUARTER;
                }
                else /* Half -> Full: the height doubles */
                {
                    h *= 2;
                    mode = PT_MODE_FULL;
                }
                break;

            case PT_MODE_FULL:
                if(target == PT_MODE_SCREEN) /* Full -> Screen: the desktop's size */
                {
                    w    = desk_w;
                    h    = desk_h;
                    mode = PT_MODE_SCREEN;
                }
                else /* Full -> Half: the height halves */
                {
                    h /= 2;
                    mode = PT_MODE_HALF;
                }
                break;

            default: /* Screen -> Full: the Full page's size */
                w    = PT_FULL_W;
                h    = PT_FULL_H;
                mode = PT_MODE_FULL;
                break;
        }
    }

    *out_w = w;
    *out_h = h;
}

int pt_mode_for_dims(int w, int h, int pixel_w, int pixel_h)
{
    if(w > PT_FULL_W) return PT_MODE_SCREEN;

    /* The file's physical height in the square screen's rows: round(h * pixel_h / pixel_w). */
    if(pixel_w > 0 && pixel_h > 0)
        h = (int)(((int64_t)h * pixel_h + pixel_w / 2) / pixel_w);

    if(h > PT_HALF_H) return PT_MODE_FULL;
    if(w > PT_QUARTER_W) return PT_MODE_HALF;

    return PT_MODE_QUARTER;
}

size_t pt_picture_bytes(int w, int h)
{
    if(w <= 0 || h <= 0) return 0;

    return (size_t)((w + 15) / 16) * (size_t)h * 4u * 2u;
}

unsigned pt_quarter_pages(int w, int h)
{
    size_t bytes = pt_picture_bytes(w, h);

    return (unsigned)((bytes + PT_QUARTER_PAGE_BYTES - 1) / PT_QUARTER_PAGE_BYTES);
}