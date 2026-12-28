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
            /* The corner arc: the horizontal inset where the circle of the radius passes. */
            int r2 = radius * radius, d2 = dy * dy;
            inset = radius;
            while(inset > 0 && (radius - inset) * (radius - inset) + d2 > r2) inset--;
            inset = radius - inset;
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

        int half = (int)(rx * sqrt(s) + 0.5);
        for(int x = (int)(cx + 0.5) - half; x <= (int)(cx + 0.5) + half; x++)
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

/* ----- The brush's tips (D469). */

/* The families' sizes, width then height, increasing with the size index; all within PT_TIP_MAX.
 * The largest square is the 14 by 12 solid rectangle the original's dialog opens with selected. */
static const uint8_t tip_dims[PT_TIP_FAMILY_COUNT][PT_TIP_SIZES][2] = {
    {{1, 4}, {1, 6}, {2, 8}, {2, 12}, {3, 16}},   /* PT_TIP_VBAR */
    {{4, 1}, {6, 1}, {8, 2}, {12, 2}, {16, 3}},   /* PT_TIP_HBAR */
    {{4, 4}, {6, 6}, {8, 8}, {12, 12}, {16, 16}}, /* PT_TIP_DIAG_UP */
    {{4, 4}, {6, 6}, {8, 8}, {12, 12}, {16, 16}}, /* PT_TIP_DIAG_DOWN */
    {{3, 3}, {5, 5}, {7, 7}, {11, 11}, {15, 15}}, /* PT_TIP_DIAMOND */
    {{3, 3}, {5, 5}, {7, 7}, {11, 11}, {15, 15}}, /* PT_TIP_CIRCLE */
    {{2, 2}, {4, 4}, {6, 6}, {10, 10}, {14, 12}}, /* PT_TIP_SQUARE */
};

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

    /* The diagonals' thickness grows with the size; the round families' radius is half their side. */
    int thick = size < 2 ? 0 : size < 4 ? 1 : 2;
    int radius = (w - 1) / 2;

    for(int y = 0; y < h; y++)
        for(int x = 0; x < w; x++)
        {
            bool on = false;

            switch(family)
            {
                case PT_TIP_DIAG_UP:   on = abs(x + y - (w - 1)) <= thick; break;
                case PT_TIP_DIAG_DOWN: on = abs(x - y) <= thick; break;
                case PT_TIP_DIAMOND:
                    on = abs(x - (w - 1) / 2) + abs(y - (h - 1) / 2) <= radius;
                    break;
                case PT_TIP_CIRCLE:
                {
                    int dx = x - (w - 1) / 2, dy = y - (h - 1) / 2;
                    on = dx * dx + dy * dy <= radius * radius + radius / 2;
                    break;
                }
                default: on = true; break; /* the bars and the square: the whole rectangle */
            }

            /* The smallest two sizes of each family are dotted, a half dither. The diagonals
             * dither along x: a checkerboard would keep or erase a one-pixel diagonal whole,
             * depending on its parity. */
            if(on && size < 2)
                on = (family == PT_TIP_DIAG_UP || family == PT_TIP_DIAG_DOWN) ? (x & 1) == 0
                                                                              : ((x + y) & 1) == 0;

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