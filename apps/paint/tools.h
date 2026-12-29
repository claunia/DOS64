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
#include <stddef.h>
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

    /* The filled arched triangle through three points (D480): each side bulges outward, away
     * from the third point, by half the triangle's height at that side. The arched-triangle
     * tool's three clicked points. */
    void pt_fill_arched_triangle(pt_image *img, int ax, int ay, int bx, int by, int cx, int cy,
                                 pt_pattern pat, bool transparent);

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

    /* ----- The brush's tips (D469). */

    /* A brush tip: a w by h bitmap, one bit a pixel (0x8000 >> x set means the pixel belongs to
     * the tip), stamped with its top left at the pointer. The Brush Shape dialog's thirty-five
     * tips — seven shape families in five sizes — are generated procedurally by pt_tip_make(). */
#define PT_TIP_MAX 16

    typedef struct
    {
        int      w, h;
        uint16_t rows[PT_TIP_MAX];
    } pt_tip;

    /* The tip families, in the Brush Shape dialog's row order. */
    enum
    {
        PT_TIP_VBAR,      /* a vertical bar */
        PT_TIP_HBAR,      /* a horizontal bar */
        PT_TIP_DIAG_UP,   /* a / diagonal */
        PT_TIP_DIAG_DOWN, /* a \ diagonal */
        PT_TIP_DIAMOND,
        PT_TIP_CIRCLE,
        PT_TIP_SQUARE,
        PT_TIP_FAMILY_COUNT
    };

    /* The sizes per family, increasing left to right in the dialog; the smallest two are dotted
     * (a half dither), as the original's dialog shows. */
#define PT_TIP_SIZES 5

    /* Builds the tip of @p family (PT_TIP_*) and @p size (0 to PT_TIP_SIZES-1). The largest
     * square, the original's default, is a solid 14 by 12 rectangle. */
    void pt_tip_make(pt_tip *tip, int family, int size);

    /* Whether the tip's pixel (x, y) belongs to it; false outside the tip. */
    bool pt_tip_pixel(const pt_tip *tip, int x, int y);

    /* Stamps the tip with its top left at (x, y), plotting the pattern only on the tip's pixels. */
    void pt_stamp_tip(pt_image *img, int x, int y, const pt_tip *tip, pt_pattern pat, bool transparent);

    /* Stamps the tip at every point of the line from (x0, y0) to (x1, y1), so a fast drag leaves
     * no gaps between the mouse's events. */
    void pt_stamp_line_tip(pt_image *img, int x0, int y0, int x1, int y1, const pt_tip *tip,
                           pt_pattern pat, bool transparent);

    /* Stamps the tip scaled so its bounding box is size by size pixels, top left at (x, y): the
     * width slider's mark size for the brush and the eraser (D480). */
    void pt_stamp_tip_sized(pt_image *img, int x, int y, const pt_tip *tip, int size,
                            pt_pattern pat, bool transparent);

    /* The sized tip stamped at every point of the line from (x0, y0) to (x1, y1). */
    void pt_stamp_line_tip_sized(pt_image *img, int x0, int y0, int x1, int y1, const pt_tip *tip,
                                 int size, pt_pattern pat, bool transparent);

    /* Resizes the picture to w by h keeping its top left, padding new pixels with white (index 0);
     * the Size Picture dialog's resizes use it. Returns 0 on success, -1 when the allocation
     * fails (the picture is left unchanged then). */
    int pt_crop(pt_image *img, int w, int h);

    /* The picture's size mode, as GEM Paint 2.01 numbers them (D474): its Size Picture dialog's
     * radio buttons are the objects 8 to 11, and the mode value doubles as the radio's object
     * index. The modes form a ladder, Quarter < Half < Full < Screen. */
#define PT_MODE_FULL 8
#define PT_MODE_HALF 9
#define PT_MODE_QUARTER 10
#define PT_MODE_SCREEN 11

    /* The modes' dimensions on a square-pixel display (D474). GEM Paint makes a Full page 480
     * pixels wide and round(600 * pixel width / pixel height) & ~31 tall — 576 for square
     * pixels — with Half and Quarter half that height and Quarter half the width; Screen is the
     * desktop's size. */
#define PT_FULL_W 480
#define PT_FULL_H 576
#define PT_HALF_H 288
#define PT_QUARTER_W 240

    /* Simulates GEM Paint's Size Picture cascade (D474): clicking an option walks the picture's
     * size mode along the ladder to the clicked one, one rung at a time — Quarter to Half and
     * back doubles or halves the width, Half to Full and back the height, Full to Screen takes
     * the desktop's size and Screen to Full the Full page's — and answers the dimensions the
     * walk ends at. Clicking the mode the picture already has changes nothing. */
    void pt_size_dims(int mode, int target, int w, int h, int desk_w, int desk_h, int *out_w,
                      int *out_h);

    /* The size mode GEM Paint gives a picture of these dimensions when it is opened (D474):
     * wider than the Full page only fits the Screen; physically taller than half a page — the
     * file's pixel aspect against the square screen — is a Full; wider than the Quarter page is
     * a Half; anything else is a Quarter. pixel_w and pixel_h are the file's pixel size, any
     * unit, used only as a ratio; pass 0 for square pixels. */
    int pt_mode_for_dims(int w, int h, int pixel_w, int pixel_h);

    /* The bytes GEM Paint 2.01's memory model charges a w by h picture (D478): four bit planes
     * packed sixteen pixels to the word, so ceil(w/16) words a row of two bytes each. */
    size_t pt_picture_bytes(int w, int h);

    /* GEM Paint's quarter page in bytes at its 640x480 square-pixel screen (D478): a 240x288
     * four-plane picture, (240/8) * 288 * 4; a Full page is four of them. */
#define PT_QUARTER_PAGE_BYTES 34560

    /* The quarter pages GEM Paint's Paint Info charges a w by h picture (D478), rounded up. */
    unsigned pt_quarter_pages(int w, int h);

#ifdef __cplusplus
}
#endif

#endif