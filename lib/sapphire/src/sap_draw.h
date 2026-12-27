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
 * The VDI's part (D402), grown from MAXVIEW's gfx.c. These are the components inside SAPPHIRE.EXE, the host: they
 * work on surfaces directly. Programs never include this header; they use the bindings in the SDK, which reach the
 * host over a pipe (D343).
 *
 * Colours are red, green, blue and alpha, 8 bits each (D269); a colour with alpha below 255 blends with what is
 * under it. Surfaces are in the display's format, or indexed with a palette for the classic modes. A program draws
 * in Sapphire's pixels, the display's divided by a whole-number scale: at scale 2, a Sapphire pixel is 2x2 display
 * pixels, and the surface's width and height in Sapphire pixels are the display's divided by the scale.
 */

#ifndef DOS64_SAPPHIRE_DRAW_H
#define DOS64_SAPPHIRE_DRAW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "sap_font.h"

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

    /** The pixel format of a surface. */
    typedef enum
    {
        SAP_PIXEL_RGBA,   ///< 4 bytes a pixel: red, green, blue, alpha.
        SAP_PIXEL_INDEXED ///< 1 byte a pixel, an index into the palette.
    } sap_pixel_format;

    /** The writing modes (D402). */
    typedef enum
    {
        SAP_WRITE_REPLACE,            ///< Pixels replace what is there.
        SAP_WRITE_TRANSPARENT,        ///< The background is left; only the foreground is drawn.
        SAP_WRITE_XOR,                ///< Pixels are XORed with what is there; twice gives them back.
        SAP_WRITE_REVERSE_TRANSPARENT ///< The foreground is left; only the background is drawn.
    } sap_write_mode;

    /** What is drawn on, and the rectangle drawing is clipped to. */
    typedef struct
    {
        void           *pixels;  ///< The pixels, in the format's size a pixel.
        int             pitch;   ///< Bytes a row.
        int             width, height;  ///< In display pixels.
        sap_pixel_format format;
        sap_colour     *palette; ///< SAP_PIXEL_INDEXED: the palette, 256 entries; NULL for none.
        sap_rect        clip;    ///< The rectangle drawing is clipped to, in Sapphire pixels.
        uint8_t         red_shift, green_shift, blue_shift; ///< SAP_PIXEL_RGBA: bit shifts in the 32-bit pixel.
        int             scale;   ///< Display pixels per Sapphire pixel, 1 or more (D269).
        sap_write_mode  write_mode; ///< How drawn pixels combine with what is there (D402).
    } sap_surface;

    /** An 8x8 pattern: a byte a row, bit 7 its left pixel. */
    typedef struct
    {
        uint8_t rows[8];
    } sap_pattern;

    /** A 1-bit image: @c mask says which pixels are drawn, @c image which of those take the foreground. */
    typedef struct
    {
        int            width, height;  ///< Width a multiple of 8.
        const uint8_t *mask;
        const uint8_t *image;
    } sap_bitmap;

    extern const sap_pattern sap_solid, sap_half;  ///< Every pixel; every other one, as GEM's grey desktop.

    /** Initializes a surface over @p pixels; sap_surface_unclip() gives the whole surface back. */
    void sap_surface_init(sap_surface *s, void *pixels, int pitch, int width, int height, sap_pixel_format format);

    /** Creates an off-screen surface of @p width by @p height Sapphire pixels, with its own pixel buffer, in
     *  @p format. The scale is 1; sap_surface_set_scale() changes it. Returns NULL without memory (D402). */
    sap_surface *sap_surface_new(int width, int height, sap_pixel_format format);

    /** Frees a surface sap_surface_new() made, its pixel buffer included. */
    void sap_surface_free(sap_surface *s);

    /** Sets the scale: display pixels per Sapphire pixel, 1 or more (D269). */
    void sap_surface_set_scale(sap_surface *s, int scale);

    /** Sets the writing mode: how drawn pixels combine with what is there (D402). */
    void sap_surface_set_write_mode(sap_surface *s, sap_write_mode mode);

    /** Clips drawing to @p r within the surface; sap_surface_unclip() gives the whole surface back. */
    void sap_surface_clip(sap_surface *s, sap_rect r);
    void sap_surface_unclip(sap_surface *s);

    /** The part of @p a in @p b; empty (w or h 0) when they do not meet. */
    sap_rect sap_rect_intersect(sap_rect a, sap_rect b);

    /** Whether @p r contains @p x, @p y. */
    bool sap_rect_contains(sap_rect r, int x, int y);

    void sap_draw_pixel(sap_surface *s, int x, int y, sap_colour colour);
    void sap_draw_fill(sap_surface *s, sap_rect r, sap_colour colour);
    void sap_draw_hline(sap_surface *s, int x, int y, int w, sap_colour colour);
    void sap_draw_vline(sap_surface *s, int x, int y, int height, sap_colour colour);

    /** A frame @p thickness pixels wide inside @p r. */
    void sap_draw_frame(sap_surface *s, sap_rect r, int thickness, sap_colour colour);

    /** How far a window's or dialog's drop shadow reaches past its bottom and right edges (D435). */
    #define SAP_SHADOW 4

    /** A drop shadow: @p r's silhouette offset by (@p offset, @p offset), drawn only in the bands that fall
     *  outside @p r — right and bottom — as a half dither of @p colour over what is beneath (D435). */
    void sap_draw_shadow(sap_surface *s, sap_rect r, int offset, sap_colour colour);

    /** Fills @p r with a pattern, aligned to the surface so that neighbouring fills meet. */
    void sap_draw_pattern_fill(sap_surface *s, sap_rect r, const sap_pattern *pattern, sap_colour foreground,
                               sap_colour background);

    /** Draws @p pattern's set pixels over what is in @p r, in @p foreground, leaving the others. */
    void sap_draw_pattern_fill_over(sap_surface *s, sap_rect r, const sap_pattern *pattern, sap_colour foreground);

    /** Inverts the colours of @p r; twice gives them back. */
    void sap_draw_invert(sap_surface *s, sap_rect r);

    /** Draws @p length bytes of @p text from @p x, @p y, its top; the background too unless it is transparent.
     *  Dispatches on @p font's kind: a bitmap font's cells or a TrueType font rasterized live (D269).
     *  Returns the x after it. */
    int sap_draw_text(sap_surface *s, const sap_font *font, int x, int y, const char *text, size_t length,
                      sap_colour foreground, sap_colour background);

    /** Draws text with @p attr's effects, rotation and box (NULL: none), and returns the pen's x after
     *  it. The effects style the ink; the ink can reach past the returned x (italic), so measure with
     *  sap_font_measure_ex for the block's extent (D269). A box lays the ink out in it per the
     *  alignment; a rotation turns the block about its top-left corner, which stays at (@p x, @p y),
     *  and the call then returns the x just past the rotated block's right edge. */
    int sap_draw_text_ex(sap_surface *s, const sap_font *font, int x, int y, const char *text, size_t length,
                         sap_colour foreground, sap_colour background, const sap_text_attr *attr);

    /** Measures @p length bytes of @p text in @p font: its width and the font's line height, in Sapphire pixels.
     *  Either output may be NULL. */
    void sap_font_measure(const sap_font *font, const char *text, size_t length, int *w, int *h);

    /** Measures text with @p attr's effects, rotation and box (NULL: none): the block's extent — the
     *  ink's own, or the box's when @p attr has one, swapped by a quarter turn — so it bounds what
     *  sap_draw_text_ex plots unless the text overflows its box (D269). Either output may be NULL. */
    void sap_font_measure_ex(const sap_font *font, const char *text, size_t length, int *w, int *h,
                             const sap_text_attr *attr);

    /** Advances a word wrap of @p text to @p width pixels in @p font (D420): sets @p off and @p len to the
     *  next line's byte offset and length in @p text, @p pos past it, and returns true; returns false when
     *  the text is exhausted. Lines break at spaces, a word wider than the line splits mid-word, and a
     *  wrapped line's leading spaces are dropped. @p pos starts at 0. */
    bool sap_text_wrap_next(const char *text, const sap_font *font, int width, size_t *pos, size_t *off,
                            size_t *len);

    /** Draws a bitmap with its top left at @p x, @p y. */
    void sap_draw_bitmap(sap_surface *s, const sap_bitmap *b, int x, int y, sap_colour foreground,
                         sap_colour background);

    /** Copies @p r to @p x, @p y within the surface, overlapping or not, unclipped. */
    void sap_draw_copy(sap_surface *s, sap_rect r, int x, int y);

    /** Blits @p r of @p src to @p x, @p y of @p dst, in Sapphire pixels, with the source's writing mode
     *  respected: transparent pixels (alpha 0) are left (D402). The rectangles are clipped to both surfaces. */
    void sap_draw_blit(sap_surface *dst, int x, int y, const sap_surface *src, sap_rect r);

    /** Bytes sap_draw_save() needs for @p r. */
    size_t sap_draw_save_size(sap_rect r, int bytes_per_pixel);

    /** Copies the pixels of @p r, within the surface, to @p buffer; sap_draw_restore() puts them back. */
    void sap_draw_save(const sap_surface *s, sap_rect r, void *buffer, int bytes_per_pixel);
    void sap_draw_restore(sap_surface *s, sap_rect r, const void *buffer, int bytes_per_pixel);

    /** Draws a dotted line, every other pixel, as menus separate their groups and focus rectangles ring
     *  a focused control's label. */
    void sap_draw_dotted_hline(sap_surface *s, int x, int y, int w, sap_colour colour);
    void sap_draw_dotted_vline(sap_surface *s, int x, int y, int height, sap_colour colour);

    /** A filled disc and a circle of radius @p r around @p cx, @p cy, as radio buttons are drawn. */
    void sap_draw_disc(sap_surface *s, int cx, int cy, int r, sap_colour colour);
    void sap_draw_circle(sap_surface *s, int cx, int cy, int r, sap_colour colour);

    /** A line from @p x0, @p y0 to @p x1, @p y1 (Bresenham). */
    void sap_draw_line(sap_surface *s, int x0, int y0, int x1, int y1, sap_colour colour);

    /** Line styles (D402). */
    typedef enum
    {
        SAP_LINE_SOLID,   ///< A continuous line.
        SAP_LINE_DOTTED,  ///< Every other pixel.
        SAP_LINE_DASHED,  ///< Long dashes.
        SAP_LINE_DASHDOT  ///< A dash, a gap, a dot, a gap.
    } sap_line_style;

    /** A line with a style and width; @p style repeats every 8 Sapphire pixels, @p width draws that many
     *  parallel lines (D402). */
    void sap_draw_line_styled(sap_surface *s, int x0, int y0, int x1, int y1, sap_colour colour,
                              sap_line_style style, int width);

    /** Flood fill: from @p x, @p y, replaces the connected area of the colour found there with @p colour
     *  (D402). */
    void sap_draw_flood_fill(sap_surface *s, int x, int y, sap_colour colour);

    /** An arc inside @p r, from @p start_angle to @p end_angle, in tenths of a degree, counterclockwise from
     *  3 o'clock (D402). */
    void sap_draw_arc(sap_surface *s, sap_rect r, int start_angle, int end_angle, sap_colour colour);

    /** A pie slice inside @p r, from @p start_angle to @p end_angle, filled (D402). */
    void sap_draw_pie_slice(sap_surface *s, sap_rect r, int start_angle, int end_angle, sap_colour colour);

    /* ----- Mouse pointer shapes (D402). */

    /** A mouse pointer shape: a 1-bit image with its hotspot, the pixel that points. */
    typedef struct
    {
        int            width, height; ///< In Sapphire pixels.
        int            hot_x, hot_y;  ///< The hotspot, from the top left.
        const uint8_t *mask;          ///< Which pixels are drawn, a bit a pixel, rows padded to bytes.
        const uint8_t *image;         ///< Which of those take the foreground; the rest take the background.
    } sap_cursor;

    /** The standard pointer shapes. */
    extern const sap_cursor sap_cursor_arrow, sap_cursor_hourglass, sap_cursor_cross, sap_cursor_hand,
        sap_cursor_ibeam;

    /** Draws a mouse pointer with its hotspot at @p x, @p y, in Sapphire pixels (D402). */
    void sap_draw_cursor(sap_surface *s, const sap_cursor *cursor, int x, int y, sap_colour foreground,
                         sap_colour background);

    /* ----- Colour images (D402). */

    /** A colour image: pixels in a format, with transparency by alpha (D402). */
    typedef struct sap_image sap_image;

    /** Creates an image of @p width by @p height Sapphire pixels, copying @p pixels, in @p format. @p pixels
     *  holds width*height pixels, 4 bytes each for SAP_PIXEL_RGBA, 1 for SAP_PIXEL_INDEXED. Returns NULL without
     *  memory. */
    sap_image *sap_image_new(int width, int height, sap_pixel_format format, const void *pixels);

    /** Frees an image. */
    void sap_image_free(sap_image *img);

    /** Draws an image with its top left at @p x, @p y, in Sapphire pixels. Pixels with alpha 0 are left
     *  (D402). */
    void sap_draw_image(sap_surface *s, const sap_image *img, int x, int y);

    /** A filled rectangle with rounded corners of radius @p radius. */
    void sap_draw_round_box(sap_surface *s, sap_rect r, int radius, sap_colour colour);

    /** An ellipse inside @p r. */
    void sap_draw_ellipse(sap_surface *s, sap_rect r, sap_colour colour);

    /** A filled polygon of @p count points (scanline fill). */
    void sap_draw_polygon(sap_surface *s, const sap_point *points, int count, sap_colour colour);

    /** A polyline of @p count points. */
    void sap_draw_polyline(sap_surface *s, const sap_point *points, int count, sap_colour colour);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SAPPHIRE_DRAW_H
