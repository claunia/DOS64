// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file draw.h
 * @brief Sapphire's drawing: surfaces, pixels, lines, shapes, fills, bitmaps, text, clipping, the writing modes.
 *
 * The VDI's part (D402). A program draws in Sapphire's pixels, the display's times a whole-number scale (D269),
 * in true colour, red, green, blue and alpha, 8 bits each. Grown from MAXVIEW's gfx.c, which drew in 16 colours on
 * a 640x480 surface.
 */

#ifndef DOS64_SAPPHIRE_DRAW_H
#define DOS64_SAPPHIRE_DRAW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** A colour: red, green, blue, alpha, 8 bits each (D269). */
    typedef struct
    {
        uint8_t r, g, b, a;
    } sap_colour;

    /** GEM's 16 colours, as named constants (D269). */
    extern const sap_colour SAP_BLACK, SAP_BLUE, SAP_GREEN, SAP_CYAN, SAP_RED, SAP_MAGENTA, SAP_BROWN, SAP_LIGHT_GRAY,
        SAP_DARK_GRAY, SAP_LIGHT_BLUE, SAP_LIGHT_GREEN, SAP_LIGHT_CYAN, SAP_LIGHT_RED, SAP_LIGHT_MAGENTA, SAP_YELLOW,
        SAP_WHITE;

    /** A rectangle: x, y, width, height. */
    typedef struct
    {
        int x, y, w, h;
    } sap_rect;

    /** A point. */
    typedef struct
    {
        int x, y;
    } sap_point;

    /** A surface: what is drawn on, and the rectangle drawing is clipped to. */
    typedef struct sap_surface sap_surface;

    /** A bitmap off the screen, to draw on and copy from. */
    typedef struct sap_bitmap sap_bitmap;

    /** A font, bitmap or outline. */
    typedef struct sap_font sap_font;

    /** The writing modes (D402). */
    typedef enum
    {
        SAP_WRITE_REPLACE,            ///< Pixels replace what is there.
        SAP_WRITE_TRANSPARENT,        ///< The background is left; only the foreground is drawn.
        SAP_WRITE_XOR,                ///< Pixels are XORed with what is there; twice gives them back.
        SAP_WRITE_REVERSE_TRANSPARENT ///< The foreground is left; only the background is drawn.
    } sap_write_mode;

    /** The connection to the host, which sap_init() gives and sap_exit() takes back. */
    typedef struct sap_handle sap_handle;

    /** Starts the connection to the host. Returns NULL when the host is not there (D343). */
    sap_handle *sap_init(void);

    /** Ends the connection to the host. */
    void sap_exit(sap_handle *h);

    /** The screen surface, in Sapphire's pixels. */
    sap_surface *sap_draw_screen(sap_handle *h);

    /** The part of @p a in @p b; empty (w or h 0) when they do not meet. */
    sap_rect sap_rect_intersect(sap_rect a, sap_rect b);

    /** Whether @p r contains @p x, @p y. */
    bool sap_rect_contains(sap_rect r, int x, int y);

    /** Clips drawing to @p r within the surface; sap_draw_unclip() gives the whole surface back. */
    void sap_draw_clip(sap_handle *h, sap_surface *s, sap_rect r);
    void sap_draw_unclip(sap_handle *h, sap_surface *s);

    /** Sets the writing mode. */
    void sap_draw_write_mode(sap_handle *h, sap_surface *s, sap_write_mode mode);

    void sap_draw_pixel(sap_handle *h, sap_surface *s, int x, int y, sap_colour colour);
    void sap_draw_fill(sap_handle *h, sap_surface *s, sap_rect r, sap_colour colour);
    void sap_draw_hline(sap_handle *h, sap_surface *s, int x, int y, int w, sap_colour colour);
    void sap_draw_vline(sap_handle *h, sap_surface *s, int x, int y, int height, sap_colour colour);

    /** A frame @p thickness pixels wide inside @p r. */
    void sap_draw_frame(sap_handle *h, sap_surface *s, sap_rect r, int thickness, sap_colour colour);

    /** A line from @p x0, @p y0 to @p x1, @p y1. */
    void sap_draw_line(sap_handle *h, sap_surface *s, int x0, int y0, int x1, int y1, sap_colour colour);

    /** A filled rectangle with rounded corners of radius @p radius. */
    void sap_draw_round_box(sap_handle *h, sap_surface *s, sap_rect r, int radius, sap_colour colour);

    /** A filled circle of radius @p r around @p cx, @p cy. */
    void sap_draw_disc(sap_handle *h, sap_surface *s, int cx, int cy, int r, sap_colour colour);

    /** A circle of radius @p r around @p cx, @p cy. */
    void sap_draw_circle(sap_handle *h, sap_surface *s, int cx, int cy, int r, sap_colour colour);

    /** An ellipse inside @p r. */
    void sap_draw_ellipse(sap_handle *h, sap_surface *s, sap_rect r, sap_colour colour);

    /** A pie slice of the ellipse inside @p r, from angle @p start to @p end, in tenths of a degree. */
    void sap_draw_pie(sap_handle *h, sap_surface *s, sap_rect r, int start, int end, sap_colour colour);

    /** An arc of the ellipse inside @p r, from angle @p start to @p end, in tenths of a degree. */
    void sap_draw_arc(sap_handle *h, sap_surface *s, sap_rect r, int start, int end, sap_colour colour);

    /** A filled polygon of @p count points. */
    void sap_draw_polygon(sap_handle *h, sap_surface *s, const sap_point *points, int count, sap_colour colour);

    /** A polyline of @p count points. */
    void sap_draw_polyline(sap_handle *h, sap_surface *s, const sap_point *points, int count, sap_colour colour);

    /** Flood-fills from @p x, @p y with @p colour, up to the border colour. */
    void sap_draw_flood_fill(sap_handle *h, sap_surface *s, int x, int y, sap_colour colour, sap_colour border);

    /** Creates a bitmap off the screen, @p w by @p h pixels. Returns NULL when there is no memory. */
    sap_bitmap *sap_draw_bitmap_new(sap_handle *h, int w, int height);

    /** Frees a bitmap. */
    void sap_draw_bitmap_free(sap_handle *h, sap_bitmap *b);

    /** Copies @p r from @p from to @p x, @p y in @p to, overlapping or not. */
    void sap_draw_copy(sap_handle *h, sap_surface *to, int x, int y, sap_surface *from, sap_rect r);

    /** Draws @p length bytes of UTF-8 @p text from @p x, @p y, its top, in @p font. Returns the x after it. */
    int sap_draw_text(sap_handle *h, sap_surface *s, sap_font *font, int x, int y, const char *text, size_t length,
                      sap_colour foreground, sap_colour background);

    /** Measures @p length bytes of UTF-8 @p text in @p font: its width and height. */
    void sap_draw_text_measure(sap_handle *h, sap_font *font, const char *text, size_t length, int *w, int *height);

    /** Tells the host the program has finished drawing the rectangle @p r; the host presents it. */
    void sap_draw_flush(sap_handle *h, sap_rect r);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SAPPHIRE_DRAW_H
