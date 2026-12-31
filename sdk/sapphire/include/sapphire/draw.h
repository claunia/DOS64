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
 * @brief Sapphire's drawing, as programs see it: surfaces, pixels, lines, shapes, fills, bitmaps, text, clipping.
 *
 * The VDI's part (D402). Every call takes the sap_handle first and goes to the host through the function table
 * (D343); the host draws with the components of lib/sapphire. A program draws in Sapphire's pixels, the display's
 * times a whole-number scale (D269), in true colour, red, green, blue and alpha, 8 bits each.
 *
 * A program never draws outside a redraw message: the host sends SAP_EVENT_REDRAW with the rectangle that became
 * visible or invalid, the program draws clipped to it and calls sap_draw_flush().
 *
 * The types (sap_colour, sap_rect, sap_point, sap_surface, sap_bitmap, sap_font, sap_pattern, sap_save,
 * sap_1bit_bitmap) are defined in <sapphire/sapphire.h>, which includes this header.
 */

#ifndef DOS64_SDK_SAPPHIRE_DRAW_H
#define DOS64_SDK_SAPPHIRE_DRAW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <sapphire/sapphire.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** GEM's 16 colours, as named constants (D269). */
    extern const sap_colour SAP_BLACK, SAP_BLUE, SAP_GREEN, SAP_CYAN, SAP_RED, SAP_MAGENTA, SAP_BROWN, SAP_LIGHT_GRAY,
        SAP_DARK_GRAY, SAP_LIGHT_BLUE, SAP_LIGHT_GREEN, SAP_LIGHT_CYAN, SAP_LIGHT_RED, SAP_LIGHT_MAGENTA, SAP_YELLOW,
        SAP_WHITE;

    /** The common patterns. */
    extern const sap_pattern SAP_PATTERN_SOLID, SAP_PATTERN_HALF;

    /** The screen surface, in Sapphire's pixels. */
    sap_surface *sap_draw_screen(sap_handle *h);

    /** The part of @p a in @p b; empty (w or h 0) when they do not meet. */
    sap_rect sap_rect_intersect(sap_rect a, sap_rect b);

    /** Whether @p r contains @p x, @p y. */
    bool sap_rect_contains(sap_rect r, int x, int y);

    /** Clips drawing to @p r within the surface; sap_draw_unclip() gives the whole surface back. */
    void sap_draw_clip(sap_handle *h, sap_surface *s, sap_rect r);
    void sap_draw_unclip(sap_handle *h, sap_surface *s);

    void sap_draw_pixel(sap_handle *h, sap_surface *s, int x, int y, sap_colour colour);
    void sap_draw_fill(sap_handle *h, sap_surface *s, sap_rect r, sap_colour colour);
    void sap_draw_hline(sap_handle *h, sap_surface *s, int x, int y, int w, sap_colour colour);
    void sap_draw_vline(sap_handle *h, sap_surface *s, int x, int y, int height, sap_colour colour);

    /** A frame @p thickness pixels wide inside @p r. */
    void sap_draw_frame(sap_handle *h, sap_surface *s, sap_rect r, int thickness, sap_colour colour);

    /** A line from @p x0, @p y0 to @p x1, @p y1. */
    void sap_draw_line(sap_handle *h, sap_surface *s, int x0, int y0, int x1, int y1, sap_colour colour);

    /** A line in a style, @p width pixels wide, 1 to 64: the width is added across the line, half to each
     *  side, so a line more wide than long is a bar. */
    void sap_draw_line_styled(sap_handle *h, sap_surface *s, int x0, int y0, int x1, int y1, sap_colour colour,
                              sap_line_style style, int width);

    /** A filled rectangle with rounded corners of radius @p radius. */
    void sap_draw_round_box(sap_handle *h, sap_surface *s, sap_rect r, int radius, sap_colour colour);

    /** A filled disc and a circle of radius @p r around @p cx, @p cy. */
    void sap_draw_disc(sap_handle *h, sap_surface *s, int cx, int cy, int r, sap_colour colour);
    void sap_draw_circle(sap_handle *h, sap_surface *s, int cx, int cy, int r, sap_colour colour);

    /** An ellipse inside @p r. */
    void sap_draw_ellipse(sap_handle *h, sap_surface *s, sap_rect r, sap_colour colour);

    /** A filled polygon of @p count points. */
    void sap_draw_polygon(sap_handle *h, sap_surface *s, const sap_point *points, int count, sap_colour colour);

    /** A polyline of @p count points. */
    void sap_draw_polyline(sap_handle *h, sap_surface *s, const sap_point *points, int count, sap_colour colour);

    /** Inverts the colours of @p r; twice gives them back. */
    void sap_draw_invert(sap_handle *h, sap_surface *s, sap_rect r);

    /** Creates a bitmap off the screen, @p w by @p height pixels, black. Returns NULL when there is no memory. */
    sap_bitmap *sap_draw_bitmap_new(sap_handle *h, int w, int height);

    /** Frees a bitmap, and with it its surface. */
    void sap_draw_bitmap_free(sap_handle *h, sap_bitmap *b);

    /** The surface of a bitmap sap_draw_bitmap_new() made, which every drawing function takes in the place of
     *  the screen's to draw in the bitmap, in the bitmap's own coordinates. Returns NULL for any other bitmap. */
    sap_surface *sap_draw_bitmap_surface(sap_handle *h, sap_bitmap *b);

    /** Copies @p r from @p from to @p x, @p y in @p to, overlapping or not, clipped to the clip of @p to. Each
     *  is the screen's surface or a bitmap's. */
    void sap_draw_copy(sap_handle *h, sap_surface *to, int x, int y, sap_surface *from, sap_rect r);

    /** Draws @p length bytes of UTF-8 @p text from @p x, @p y, its top, in @p font. Returns the x after it. */
    int sap_draw_text(sap_handle *h, sap_surface *s, sap_font *font, int x, int y, const char *text, size_t length,
                      sap_colour foreground, sap_colour background);

    /** Measures @p length bytes of UTF-8 @p text in @p font: its width and height. */
    void sap_draw_text_measure(sap_handle *h, sap_font *font, const char *text, size_t length, int *w, int *height);

    /** Draws @p length bytes of @p text from @p x, @p y with @p attr's effects, rotation, box and encoding
     *  (NULL: the defaults, as sap_draw_text()). Returns the pen's x after it, or, under a rotation, the x
     *  just past the rotated block's right edge (D269). */
    int sap_draw_text_ex(sap_handle *h, sap_surface *s, sap_font *font, int x, int y, const char *text,
                         size_t length, sap_colour foreground, sap_colour background, const sap_text_attr *attr);

    /** Measures @p length bytes of @p text in @p font with @p attr's attributes (NULL: the defaults, as
     *  sap_draw_text_measure()): the block's extent, the box's when @p attr has one (D269). */
    void sap_draw_text_measure_ex(sap_handle *h, sap_font *font, const char *text, size_t length, int *w,
                                  int *height, const sap_text_attr *attr);

    /** Tells the host the program has finished drawing the rectangle @p r; the host presents it and
     *  draws back what the windows above the draw target covered: their frames at once, their content
     *  on a redraw to their owners (D253). */
    void sap_draw_flush(sap_handle *h, sap_rect r);

    /* ----- Draw target (D402). */

    /** Sets the draw target to @p w's content area: drawing is clipped to the content rectangle, in
     *  desktop coordinates, so the program draws where the window is. The windows above @p w may cover
     *  part of it; what they cover is drawn back at the next sap_draw_flush() (D253). */
    void sap_draw_set_window(sap_handle *h, sap_window *w);

    /** Clears the draw target: drawing goes to the whole screen again. */
    void sap_draw_clear_window(sap_handle *h);

    /* ----- Additional operations for MAXVIEW's compatibility layer (D402). */

    /** The colour of the pixel at @p x, @p y. */
    sap_colour sap_draw_get_pixel(sap_handle *h, sap_surface *s, int x, int y);

    /** Fills @p r with a pattern, aligned to the surface so that neighbouring fills meet. */
    void sap_draw_pattern_fill(sap_handle *h, sap_surface *s, sap_rect r, const sap_pattern *pattern,
                               sap_colour foreground, sap_colour background);

    /** Draws @p pattern's set pixels over what is in @p r, in @p foreground, leaving the others. */
    void sap_draw_pattern_fill_over(sap_handle *h, sap_surface *s, sap_rect r, const sap_pattern *pattern,
                                    sap_colour foreground);

    /* ----- Pattern-filled shapes (D462). The host's table has no pattern-shape calls, so these are composed
     * program-side from its primitives: they walk the shape scanline by scanline and fill each span with
     * sap_draw_pattern_fill(), which aligns the pattern to the surface, so neighbouring spans meet. The
     * outline is the program's to draw over the fill. */

    /** Fills the polygon of @p count points with @p pattern; outline it with sap_draw_polyline(). */
    void sap_draw_pattern_polygon(sap_handle *h, sap_surface *s, const sap_point *points, int count,
                                  const sap_pattern *pattern, sap_colour foreground, sap_colour background);

    /** Fills the ellipse inside @p r with @p pattern; outline it with sap_draw_ellipse(). */
    void sap_draw_pattern_ellipse(sap_handle *h, sap_surface *s, sap_rect r, const sap_pattern *pattern,
                                  sap_colour foreground, sap_colour background);

    /** Fills a rectangle with rounded corners of radius @p radius with @p pattern; outline it with
     * sap_draw_round_box_outline(). */
    void sap_draw_pattern_round_box(sap_handle *h, sap_surface *s, sap_rect r, int radius,
                                    const sap_pattern *pattern, sap_colour foreground, sap_colour background);

    /** The one-pixel outline of a rectangle with rounded corners of radius @p radius. */
    void sap_draw_round_box_outline(sap_handle *h, sap_surface *s, sap_rect r, int radius, sap_colour colour);

    /** Draws a dotted line, every other pixel, as menus separate their groups. */
    void sap_draw_dotted_hline(sap_handle *h, sap_surface *s, int x, int y, int w, sap_colour colour);

    /** Renders SVG data at @p x, @p y, scaled to @p width by @p height Sapphire pixels (D344).
     *  Returns 0 on success, -1 when the SVG cannot be parsed. */
    int sap_draw_svg(sap_handle *h, sap_surface *s, const char *svg_data, int svg_size,
                     int x, int y, int width, int height);

    /** Renders PNG data at @p x, @p y, scaled to @p width by @p height Sapphire pixels (D344).
     *  Returns 0 on success, -1 when the PNG cannot be decoded. */
    int sap_draw_png(sap_handle *h, sap_surface *s, const unsigned char *png_data, int png_size,
                     int x, int y, int width, int height);

    /** Saves the pixels of @p r; sap_draw_restore() puts them back. Returns NULL without memory. */
    sap_save *sap_draw_save(sap_handle *h, sap_surface *s, sap_rect r);

    /** Puts back what sap_draw_save() saved. */
    void sap_draw_restore(sap_handle *h, sap_surface *s, sap_save *save, sap_rect r);

    /** Frees a save buffer. */
    void sap_draw_save_free(sap_handle *h, sap_save *save);

    /** Uploads a 1-bit bitmap to the host. Returns a handle for sap_draw_bitmap_draw(), or NULL. */
    sap_bitmap *sap_draw_bitmap_upload(sap_handle *h, const sap_1bit_bitmap *b);

    /** Draws a bitmap with its top left at @p x, @p y: an uploaded one in @p foreground where its image is set
     *  and @p background elsewhere in its mask, any other in its own colours. */
    void sap_draw_bitmap_draw(sap_handle *h, sap_surface *s, sap_bitmap *b, int x, int y, sap_colour foreground,
                              sap_colour background);

    /** Uploads font glyphs: 256 characters, @p height bytes each, a row a byte, left pixel bit 7.
     *  Returns a font handle for sap_draw_text(), or NULL. */
    sap_font *sap_font_upload(sap_handle *h, int height, const uint8_t *glyphs);

    /** Loads a font from the file @p path: a Sapphire bitmap font (.SBF), which has the size of its file, or a
     *  TrueType or OpenType font, drawn at an em of @p size pixels, the default font's when @p size is 0. A
     *  file name without a directory is one of Sapphire's own fonts. Returns a font handle for the text
     *  functions, or NULL when the file cannot be read or is no font. */
    sap_font *sap_font_load(sap_handle *h, const char *path, int size);

    /** Lists the TrueType and OpenType fonts installed in Sapphire's FONTS directory (D525), the ones a bare file
     *  name of sap_font_load() finds: up to @p max of them into @p out, in the order the directory lists them, and
     *  returns how many there are, which may be more than @p max. @p out may be NULL with @p max 0, to count them.
     *  Each font's family and style are the names the font gives itself. Returns -1 without memory, or when the
     *  host does not list fonts. */
    int sap_font_enumerate(sap_handle *h, sap_font_info *out, int max);

    /** Frees a font sap_font_upload() or sap_font_load() gave. */
    void sap_font_free(sap_handle *h, sap_font *f);

    /** Rasterizes @p length bytes of @p text in @p font (NULL: the default) with @p attr's attributes (NULL:
     *  none) into @p coverage, a buffer of the program's of @p width by @p height bytes: a byte a pixel in rows
     *  from the top, 0 where there is no ink to 255 where the pixel is all ink, the text's top left corner at
     *  the buffer's. What does not fit is cut off; sap_draw_text_measure_ex() gives the size that fits. Returns
     *  false, with the buffer as it was, when there is no memory. */
    bool sap_font_render(sap_handle *h, sap_font *font, const char *text, size_t length,
                         const sap_text_attr *attr, uint8_t *coverage, int width, int height);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SDK_SAPPHIRE_DRAW_H
