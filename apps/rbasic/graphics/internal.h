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
 * @file internal.h
 * @brief What RBASIC's graphics files share: coordinates, pixels and lines.
 */

#ifndef RBASIC_GRAPHICS_INTERNAL_H
#define RBASIC_GRAPHICS_INTERNAL_H

#include "graphics/gfx.h"

/** A statement's line style: a 16-bit mask, its first pixel the top bit, and how far it has gone. */
typedef struct rbg_style
{
    unsigned mask;
    unsigned index;
} rbg_style;

/** Rounds as QBasic's CINT does, half to even; false when the result is beyond an INTEGER. */
bool rbg_cint(long double value, int *result);

/** The view's frame: where its coordinates' origin is, in absolute pixels, and the size WINDOW maps onto. */
void rbg_frame(const rbg_screen *s, int *origin_x, int *origin_y, int *span_x, int *span_y);

/** A coordinate pair resolved: STEP added, mapped by WINDOW, rounded to pixels of the frame. */
int rbg_resolve(const rbg_screen *s, rbg_coord c, double *lx, double *ly, int *px, int *py);

/**
 * A statement's second coordinate pair resolved: its STEP is relative to the first pair, (lx0, ly0) in WINDOW's units
 * and (px0, py0) in pixels of the frame, not to the graphics cursor, as LINE's and GET's are in QBasic.
 */
int rbg_resolve_second(const rbg_screen *s, double lx0, double ly0, int px0, int py0, rbg_coord c, double *lx,
                       double *ly, int *px, int *py);

/** Puts the graphics cursor at frame pixel (px, py), at (lx, ly) in WINDOW's units. */
void rbg_cursor_set(rbg_screen *s, double lx, double ly, int px, int py);

/** Puts the graphics cursor in the middle of the viewport. */
void rbg_cursor_centre(rbg_screen *s);

/** The colour drawn for what the program gave, as QBasic takes colours beyond the mode's. */
int rbg_color_value(const rbg_screen *s, long color);

/** Plots at frame pixel (x, y) when it is inside the viewport. */
void rbg_plot(rbg_screen *s, int x, int y, int color);

/** The attribute at absolute pixel (x, y) of the active page, or -1 off the screen. */
int rbg_pixel(const rbg_screen *s, int x, int y);

/** Draws a line between frame pixels, with a style when style is not NULL. */
void rbg_draw_line(rbg_screen *s, int x1, int y1, int x2, int y2, int color, rbg_style *style);

/** Fills the region of (x, y), a frame pixel, up to the border, with a colour or a tile. */
int rbg_flood(rbg_screen *s, int x, int y, int color, const uint8_t *tile, size_t tile_length, int border,
              const uint8_t *background, size_t background_length);

#endif