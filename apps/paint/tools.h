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
 * @file tools.h
 * @brief PAINT.APP's drawing tools as pure functions on the picture's pixel buffer (D466).
 *
 * Everything here works on a pt_image's pixels alone, with no Sapphire dependency, so the host
 * tests exercise the tools directly. The behaviors follow what GEM Paint 2.01 does, observed in
 * the MS-DOS VM: the line and the pencil draw in the ink, the brush, the shapes, the fill and the
 * airbrush draw in the pattern, the eraser paints white with the brush's tip, and the width
 * setting thickens only the line and the pencil.
 */

#ifndef PT_TOOLS_H
#define PT_TOOLS_H

#include <stdbool.h>
#include <stdint.h>

#include "img.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /* A fill pattern: two palette indices and a kind, 0 solid, 1 a half dither (a one-pixel
     * checkerboard of the two, the foreground where x+y is even, as GEM Paint's panel shows), or
     * a full 16x16 tile of colour indices from a .PAT file, tiled over the picture from (0, 0).
     * The tile wins when it is not NULL; fg, bg and kind then only name the pattern. */
    typedef struct
    {
        uint8_t        fg, bg, kind;
        const uint8_t *tile; /* NULL, or PT_PAT_W * PT_PAT_H colour indices, row by row */
    } pt_pattern;

    /* The pattern's color index at the picture pixel (x, y). */
    int pt_pattern_pixel(pt_pattern pat, int x, int y);

    /* Plots one pixel of the pattern at (x, y), clipped to the picture. In transparent mode a
     * dither pattern's background pixels are not plotted, leaving what was underneath; a tiled
     * pattern's pixels of index 0 are not plotted either, as GEM's transparent fill leaves the
     * background colour's pixels. */
    void pt_plot(pt_image *img, int x, int y, pt_pattern pat, bool transparent);

    /* Stamps a w by h rectangle of the pattern with its top left at (x, y): the brush's tip and
     * the eraser's (the eraser passes a white pattern). */
    void pt_stamp(pt_image *img, int x, int y, int w, int h, pt_pattern pat, bool transparent);

    /* Stamps the tip at every point of the line from (x0, y0) to (x1, y1), so a fast drag leaves
     * no gaps between the mouse's events. */
    void pt_stamp_line(pt_image *img, int x0, int y0, int x1, int y1, int w, int h, pt_pattern pat,
                       bool transparent);

    /* A line from (x0, y0) to (x1, y1) of the given width in a flat ink index: a square brush of
     * the width's side centered on the path, as GEM Paint's width setting thickens it. */
    void pt_thick_line(pt_image *img, int x0, int y0, int x1, int y1, int width, uint8_t ink);

    /* Flood fill from (x, y) over the contiguous pixels of the seed's own index, plotting the
     * pattern. */
    void pt_flood_fill(pt_image *img, int x, int y, pt_pattern pat, bool transparent);

    /* The filled shapes, bounded by the rectangle (x0, y0)-(x1, y1) in any corner order, plotted
     * with the pattern. The triangle keeps its right angle at the (x0, y0) corner; the pie is the
     * quarter ellipse with its corner there too. */
    void pt_fill_rect(pt_image *img, int x0, int y0, int x1, int y1, pt_pattern pat, bool transparent);
    void pt_fill_round_rect(pt_image *img, int x0, int y0, int x1, int y1, int radius, pt_pattern pat,
                            bool transparent);
    void pt_fill_ellipse(pt_image *img, int x0, int y0, int x1, int y1, pt_pattern pat, bool transparent);
    void pt_fill_triangle(pt_image *img, int x0, int y0, int x1, int y1, pt_pattern pat, bool transparent);
    void pt_fill_pie(pt_image *img, int x0, int y0, int x1, int y1, pt_pattern pat, bool transparent);

    /* The filled polygon of n points (xs[i], ys[i]), used by the freeform tool. */
    void pt_fill_polygon(pt_image *img, const int *xs, const int *ys, int n, pt_pattern pat,
                         bool transparent);

    /* The Selection menu's operations on the rectangle (x0, y0)-(x1, y1), clipped to the picture:
     * Clear paints it white, Complement inverts each pixel's palette index, Flip mirrors the
     * content within the rectangle. */
    void pt_clear_rect(pt_image *img, int x0, int y0, int x1, int y1);
    void pt_complement_rect(pt_image *img, int x0, int y0, int x1, int y1);
    void pt_flip_h(pt_image *img, int x0, int y0, int x1, int y1);
    void pt_flip_v(pt_image *img, int x0, int y0, int x1, int y1);

    /* Plots rendered text into the picture: coverage is a buffer of w by h bytes, a byte a pixel
     * from 0 (no ink) to 255 (all ink), and the pixels with half their ink or more take the ink
     * index, as GEM Paint plots its text. */
    void pt_plot_coverage(pt_image *img, int x, int y, const uint8_t *coverage, int w, int h, uint8_t ink);

#ifdef __cplusplus
}
#endif

#endif