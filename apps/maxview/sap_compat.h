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
 * @file sap_compat.h
 * @brief MAXVIEW's compatibility layer: its gfx_* and input_* interfaces over Sapphire's bindings (D402, D403).
 *
 * MAXVIEW was written to draw directly on a mapped VGA surface, a byte a pixel. As a Sapphire .APP it cannot: the
 * host owns the screen, and every drawing call goes to it over a pipe. This layer keeps MAXVIEW's interface, so
 * ui.c, view.c and the rest compile unchanged, and carries each call to the host through the bindings of
 * sdk/sapphire.
 *
 * Colours are MAXVIEW's 16, mapped to Sapphire's RGBA through a palette the layer keeps. Text and bitmaps are
 * uploaded to the host once and drawn by handle. Events come from sap_event_wait(), with the double-click detection
 * MAXVIEW's input.c did itself.
 */

#ifndef MAXVIEW_SAP_COMPAT_H
#define MAXVIEW_SAP_COMPAT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <sapphire/sapphire.h>

#define SCREEN_WIDTH  640
#define SCREEN_HEIGHT 480

#ifdef __cplusplus
extern "C"
{
#endif

    /* ----- The gfx.h interface, over Sapphire bindings. */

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

    /* gfx_rect is layout-identical to sap_rect; the alias lets sap_rect_* functions take gfx_rect values directly. */
    typedef sap_rect gfx_rect;

    /** A font of 8-pixel wide characters, 256 of them, each @c height bytes, a row a byte, its left pixel bit 7. */
    typedef struct
    {
        int            height;
        const uint8_t *glyphs;
        sap_font      *handle;  ///< The host's font, once uploaded; NULL before.
    } gfx_font;

    /** What is drawn on: the Sapphire screen surface, and the palette colours map through. */
    typedef struct
    {
        sap_handle  *h;       ///< The Sapphire connection.
        sap_surface *screen;  ///< The host's screen surface.
        sap_colour   palette[16];  ///< GFX_* index to RGBA.
        int          width, height;
        gfx_rect     clip;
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
        sap_bitmap    *handle;  ///< The host's bitmap, once uploaded; NULL before.
    } gfx_bitmap;

    extern const gfx_pattern gfx_solid, gfx_half;

    /** Connects to the host and sets up the screen surface and palette. False when the host is not there. */
    bool gfx_open(gfx_surface *s, sap_handle *h, int width, int height);

    /** Disconnects from the host. */
    void gfx_close(gfx_surface *s);

    void gfx_init(gfx_surface *s, uint8_t *pixels, int pitch, int width, int height);

    void gfx_clip(gfx_surface *s, gfx_rect r);
    void gfx_unclip(gfx_surface *s);

    gfx_rect gfx_intersect(gfx_rect a, gfx_rect b);
    bool     gfx_contains(gfx_rect r, int x, int y);

    void gfx_pixel(gfx_surface *s, int x, int y, uint8_t colour);
    /** The palette index of the pixel at @p x, @p y, read back from the host. */
    uint8_t gfx_get_pixel(gfx_surface *s, int x, int y);
    void gfx_fill(gfx_surface *s, gfx_rect r, uint8_t colour);
    void gfx_hline(gfx_surface *s, int x, int y, int w, uint8_t colour);
    void gfx_vline(gfx_surface *s, int x, int y, int h, uint8_t colour);
    void gfx_frame(gfx_surface *s, gfx_rect r, int thickness, uint8_t colour);

    void gfx_pattern_fill(gfx_surface *s, gfx_rect r, const gfx_pattern *pattern, uint8_t foreground,
                          uint8_t background);
    void gfx_pattern_fill_over(gfx_surface *s, gfx_rect r, const gfx_pattern *pattern, uint8_t foreground);

    void gfx_invert(gfx_surface *s, gfx_rect r);

    int gfx_text(gfx_surface *s, const gfx_font *font, int x, int y, const char *text, size_t length, int foreground,
                 int background);

    void gfx_bitmap_draw(gfx_surface *s, const gfx_bitmap *b, int x, int y, uint8_t foreground, uint8_t background);

    void gfx_copy(gfx_surface *s, gfx_rect r, int x, int y);

    size_t gfx_save_size(gfx_rect r);
    void   gfx_save(const gfx_surface *s, gfx_rect r, uint8_t *buffer);
    void   gfx_restore(gfx_surface *s, gfx_rect r, const uint8_t *buffer);

    void gfx_dotted_hline(gfx_surface *s, int x, int y, int w, uint8_t colour);

    void gfx_disc(gfx_surface *s, int cx, int cy, int r, uint8_t colour);
    void gfx_circle(gfx_surface *s, int cx, int cy, int r, uint8_t colour);

    /** Shows what was drawn in @p r now. */
    void gfx_present(gfx_surface *s, gfx_rect r);

    /* ----- The input.h interface, over Sapphire bindings. */

    typedef enum
    {
        EVENT_NONE,
        EVENT_KEY,
        EVENT_PRESS,
        EVENT_DOUBLE,
        EVENT_RELEASE,
        EVENT_MOVE,
    } event_kind;

#define INPUT_SHIFT 0x01
#define INPUT_CTRL  0x02
#define INPUT_ALT   0x04

    typedef struct
    {
        event_kind kind;
        int        x, y;
        unsigned   buttons;
        uint16_t   key;
        unsigned   shift;
    } event;

    /** Sets up event translation for the connection @p h. */
    void input_open(sap_handle *h);

    /** The next event, waiting up to @p milliseconds for one; EVENT_NONE when none came. */
    void input_next(event *e, unsigned milliseconds);

    /** Sets how soon a second press must come to make a double click. */
    void input_double_click(unsigned milliseconds);

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_SAP_COMPAT_H
