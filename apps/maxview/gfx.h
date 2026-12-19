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
 * @file gfx.h
 * @brief MAXVIEW's drawing: rectangles, lines, patterns, text and bitmaps on a 16-colour surface, clipped.
 *
 * A surface is one byte a pixel, a colour of VGA's 16, as DOS64 maps its 640x480 mode (D229). Nothing here calls
 * DOS64, so the drawing is unit tested on the host.
 */

#ifndef MAXVIEW_GFX_H
#define MAXVIEW_GFX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** VGA's 16 colours, as its default palette has them. */
    enum
    {
        GFX_BLACK,
        GFX_BLUE,
        GFX_GREEN,
        GFX_CYAN,
        GFX_RED,
        GFX_MAGENTA,
        GFX_BROWN,
        GFX_LIGHT_GRAY,
        GFX_DARK_GRAY,
        GFX_LIGHT_BLUE,
        GFX_LIGHT_GREEN,
        GFX_LIGHT_CYAN,
        GFX_LIGHT_RED,
        GFX_LIGHT_MAGENTA,
        GFX_YELLOW,
        GFX_WHITE
    };

    typedef struct
    {
        int x, y, w, h;
    } gfx_rect;

    /** A font of 8-pixel wide characters, 256 of them, each @c height bytes, a row a byte, its left pixel bit 7. */
    typedef struct
    {
        int            height;
        const uint8_t *glyphs;
    } gfx_font;

    /** What is drawn on, and the rectangle drawing is clipped to. */
    typedef struct
    {
        uint8_t *pixels;
        int      pitch, width, height;
        gfx_rect clip;
    } gfx_surface;

    /** An 8x8 pattern: a byte a row, bit 7 its left pixel, drawn in the foreground where set. */
    typedef struct
    {
        uint8_t rows[8];
    } gfx_pattern;

    /** A 1-bit image: @c mask says which pixels are drawn, @c image which of those take the foreground. */
    typedef struct
    {
        int            width, height;  ///< Width a multiple of 8.
        const uint8_t *mask;
        const uint8_t *image;
    } gfx_bitmap;

    extern const gfx_pattern gfx_solid, gfx_half;  ///< Every pixel; every other one, as GEM's grey desktop.

    void gfx_init(gfx_surface *s, uint8_t *pixels, int pitch, int width, int height);

    /** Clips drawing to @p r within the surface; gfx_unclip() gives the whole surface back. */
    void gfx_clip(gfx_surface *s, gfx_rect r);
    void gfx_unclip(gfx_surface *s);

    /** The part of @p a in @p b; empty (w or h 0) when they do not meet. */
    gfx_rect gfx_intersect(gfx_rect a, gfx_rect b);
    bool     gfx_contains(gfx_rect r, int x, int y);

    void gfx_pixel(gfx_surface *s, int x, int y, uint8_t colour);
    void gfx_fill(gfx_surface *s, gfx_rect r, uint8_t colour);
    void gfx_hline(gfx_surface *s, int x, int y, int w, uint8_t colour);
    void gfx_vline(gfx_surface *s, int x, int y, int h, uint8_t colour);

    /** A frame @p thickness pixels wide inside @p r. */
    void gfx_frame(gfx_surface *s, gfx_rect r, int thickness, uint8_t colour);

    /** Fills @p r with a pattern, aligned to the surface so that neighbouring fills meet. */
    void gfx_pattern_fill(gfx_surface *s, gfx_rect r, const gfx_pattern *pattern, uint8_t foreground,
                          uint8_t background);

    /** Draws @p pattern's set pixels over what is in @p r, in @p foreground, leaving the others. */
    void gfx_pattern_fill_over(gfx_surface *s, gfx_rect r, const gfx_pattern *pattern, uint8_t foreground);

    /** Inverts the colours of @p r, colour ^ 15, as a selection is shown; twice gives them back. */
    void gfx_invert(gfx_surface *s, gfx_rect r);

    /** Draws @p length bytes of @p text from @p x, @p y, its top; the background too unless it is -1. Returns the
     *  x after it. */
    int gfx_text(gfx_surface *s, const gfx_font *font, int x, int y, const char *text, size_t length, int foreground,
                 int background);

    /** Draws a bitmap with its top left at @p x, @p y. */
    void gfx_bitmap_draw(gfx_surface *s, const gfx_bitmap *b, int x, int y, uint8_t foreground, uint8_t background);

    /** Copies @p r to @p x, @p y within the surface, overlapping or not, unclipped. */
    void gfx_copy(gfx_surface *s, gfx_rect r, int x, int y);

    /** Bytes gfx_save() needs for @p r. */
    size_t gfx_save_size(gfx_rect r);

    /** Copies the pixels of @p r, within the surface, to @p buffer; gfx_restore() puts them back. */
    void gfx_save(const gfx_surface *s, gfx_rect r, uint8_t *buffer);
    void gfx_restore(gfx_surface *s, gfx_rect r, const uint8_t *buffer);

    /** Draws a dotted line, every other pixel, as menus separate their groups. */
    void gfx_dotted_hline(gfx_surface *s, int x, int y, int w, uint8_t colour);

    /** A filled disc and a circle of radius @p r around @p cx, @p cy, as radio buttons are drawn. */
    void gfx_disc(gfx_surface *s, int cx, int cy, int r, uint8_t colour);
    void gfx_circle(gfx_surface *s, int cx, int cy, int r, uint8_t colour);

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_GFX_H