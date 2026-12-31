// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file draw.c
 * @brief Sapphire's drawing: surfaces, pixels, lines, shapes, fills, bitmaps, text, clipping, the writing modes.
 *
 * Grown from MAXVIEW's gfx.c (D402), extended from 16 colours on a 640x480 surface to true colour at the display's
 * resolution (D269). The components live in SAPPHIRE.EXE, the host; this file is compiled into the host, never into
 * a program.
 */

#include <stdlib.h>
#include <string.h>

#include "sap_draw.h"
#include "sap_text_encoding.h"
#include "sap_text_xform.h"
#include "sap_ttf.h"

/** Bytes a pixel in a format. */
static int format_bpp(sap_pixel_format format)
{
    return format == SAP_PIXEL_RGBA ? 4 : 1;
}

/** The nearest palette entry to a colour, by squared distance in RGB. */
static uint8_t nearest_colour(const sap_colour *palette, sap_colour colour)
{
    int      best = 0;
    uint32_t best_d = UINT32_MAX;

    for(int i = 0; i < 256; i++)
    {
        int     dr = (int)colour.r - (int)palette[i].r;
        int     dg = (int)colour.g - (int)palette[i].g;
        int     db = (int)colour.b - (int)palette[i].b;
        uint32_t d = (uint32_t)(dr * dr + dg * dg + db * db);

        if(d < best_d)
        {
            best_d = d;
            best   = i;
        }
    }

    return (uint8_t)best;
}

/** Writes a colour to a display pixel, in the surface's format, following the surface's writing mode (D402):
 *  replace blends by the colour's alpha; transparent skips fully transparent pixels and replaces the rest; XOR
 *  exclusive-ors the colour channels; reverse transparent skips visible pixels and replaces the transparent ones. */
static void put_pixel(sap_surface *s, int x, int y, sap_colour colour)
{
    if(s->format == SAP_PIXEL_RGBA)
    {
        uint32_t *at = (uint32_t *)((uint8_t *)s->pixels + (size_t)y * s->pitch + (size_t)x * 4);

        switch(s->write_mode)
        {
            case SAP_WRITE_TRANSPARENT:
                if(colour.a == 0) return;
                /* Falls through: replaces, no blending. */
                *at = ((uint32_t)colour.r << s->red_shift) | ((uint32_t)colour.g << s->green_shift) |
                      ((uint32_t)colour.b << s->blue_shift) | ((uint32_t)colour.a << 24);
                return;

            case SAP_WRITE_XOR:
            {
                uint32_t px = *at;
                uint32_t sr = (uint32_t)colour.r << s->red_shift;
                uint32_t sg = (uint32_t)colour.g << s->green_shift;
                uint32_t sb = (uint32_t)colour.b << s->blue_shift;
                /* XORs each channel in place; alpha is kept. */
                uint32_t mask_r = (uint32_t)0xFF << s->red_shift;
                uint32_t mask_g = (uint32_t)0xFF << s->green_shift;
                uint32_t mask_b = (uint32_t)0xFF << s->blue_shift;
                *at = (px & ~(mask_r | mask_g | mask_b)) | ((px ^ sr) & mask_r) | ((px ^ sg) & mask_g) |
                      ((px ^ sb) & mask_b);
                return;
            }

            case SAP_WRITE_REVERSE_TRANSPARENT:
                if(colour.a != 0) return;
                *at = ((uint32_t)colour.r << s->red_shift) | ((uint32_t)colour.g << s->green_shift) |
                      ((uint32_t)colour.b << s->blue_shift) | ((uint32_t)colour.a << 24);
                return;

            case SAP_WRITE_REPLACE:
            default:
                break;
        }

        if(colour.a == 0) return;

        if(colour.a < 0xFF)
        {
            /* Blends: result = (src * a + dst * (255 - a)) / 255, per channel. */
            uint32_t  px = *at;
            sap_colour dst;
            dst.r = (uint8_t)(px >> s->red_shift);
            dst.g = (uint8_t)(px >> s->green_shift);
            dst.b = (uint8_t)(px >> s->blue_shift);
            dst.a = (uint8_t)(px >> 24);

            unsigned a = colour.a, inv = 255 - a;
            colour.r = (uint8_t)(((unsigned)colour.r * a + (unsigned)dst.r * inv) / 255);
            colour.g = (uint8_t)(((unsigned)colour.g * a + (unsigned)dst.g * inv) / 255);
            colour.b = (uint8_t)(((unsigned)colour.b * a + (unsigned)dst.b * inv) / 255);
            colour.a = (uint8_t)(a + (unsigned)dst.a * inv / 255);
        }

        *at = ((uint32_t)colour.r << s->red_shift) | ((uint32_t)colour.g << s->green_shift) |
              ((uint32_t)colour.b << s->blue_shift) | ((uint32_t)colour.a << 24);
    }
    else
    {
        uint8_t *at = (uint8_t *)s->pixels + (size_t)y * s->pitch + x;

        switch(s->write_mode)
        {
            case SAP_WRITE_TRANSPARENT:
                if(colour.a == 0) return;
                *at = s->palette ? nearest_colour(s->palette, colour) : (uint8_t)(colour.r >> 4);
                return;

            case SAP_WRITE_XOR:
                if(s->palette)
                {
                    /* XORs in RGB, then takes the nearest palette entry. */
                    sap_colour dst = s->palette[*at];
                    sap_colour xored = {(uint8_t)(dst.r ^ colour.r), (uint8_t)(dst.g ^ colour.g),
                                        (uint8_t)(dst.b ^ colour.b), 0xFF};
                    *at = nearest_colour(s->palette, xored);
                }
                else
                    *at ^= (uint8_t)(colour.r >> 4);
                return;

            case SAP_WRITE_REVERSE_TRANSPARENT:
                if(colour.a != 0) return;
                *at = s->palette ? nearest_colour(s->palette, colour) : (uint8_t)(colour.r >> 4);
                return;

            case SAP_WRITE_REPLACE:
            default:
                break;
        }

        if(colour.a == 0) return;

        if(colour.a < 0xFF && s->palette)
        {
            /* Blends in RGB, then takes the nearest palette entry. */
            sap_colour dst = s->palette[*at];
            unsigned   a = colour.a, inv = 255 - a;
            colour.r = (uint8_t)(((unsigned)colour.r * a + (unsigned)dst.r * inv) / 255);
            colour.g = (uint8_t)(((unsigned)colour.g * a + (unsigned)dst.g * inv) / 255);
            colour.b = (uint8_t)(((unsigned)colour.b * a + (unsigned)dst.b * inv) / 255);
        }

        *at = s->palette ? nearest_colour(s->palette, colour) : (uint8_t)(colour.r >> 4);
    }
}

/** Draws a Sapphire pixel: a scale by scale block of display pixels at (@p x * scale, @p y * scale) (D269). */
static void put_pixel_sap(sap_surface *s, int x, int y, sap_colour colour)
{
    int scale = s->scale > 1 ? s->scale : 1;
    int dx = x * scale, dy = y * scale;

    for(int row = 0; row < scale; row++)
        for(int col = 0; col < scale; col++)
        {
            int px = dx + col, py = dy + row;

            if(px >= 0 && py >= 0 && px < s->width && py < s->height) put_pixel(s, px, py, colour);
        }
}

/** Reads a pixel as a colour, in the surface's format. */
static sap_colour get_pixel(const sap_surface *s, int x, int y)
{
    sap_colour c = {0, 0, 0, 0xFF};

    if(s->format == SAP_PIXEL_RGBA)
    {
        const uint32_t *at = (const uint32_t *)((const uint8_t *)s->pixels + (size_t)y * s->pitch + (size_t)x * 4);
        uint32_t        px = *at;
        c.r = (uint8_t)(px >> s->red_shift);
        c.g = (uint8_t)(px >> s->green_shift);
        c.b = (uint8_t)(px >> s->blue_shift);
        c.a = (uint8_t)(px >> 24);
    }
    else
    {
        const uint8_t *at = (const uint8_t *)s->pixels + (size_t)y * s->pitch + x;
        if(s->palette)
            c = s->palette[*at];
        else
        {
            c.r = (uint8_t)(*at << 4);
            c.g = (uint8_t)(*at << 4);
            c.b = (uint8_t)(*at << 4);
        }
    }

    return c;
}

/** The surface's dimensions in Sapphire pixels: the display's divided by the scale (D269). */
static int sap_width(const sap_surface *s) { return s->width / (s->scale > 1 ? s->scale : 1); }
static int sap_height(const sap_surface *s) { return s->height / (s->scale > 1 ? s->scale : 1); }

/** Reads a Sapphire pixel: the top-left display pixel of its scale by scale block (D269). */
static sap_colour get_pixel_sap(const sap_surface *s, int x, int y)
{
    int scale = s->scale > 1 ? s->scale : 1;
    return get_pixel(s, x * scale, y * scale);
}

void sap_surface_init(sap_surface *s, void *pixels, int pitch, int width, int height, sap_pixel_format format)
{
    s->pixels  = pixels;
    s->pitch   = pitch;
    s->width   = width;
    s->height  = height;
    s->format  = format;
    s->palette = NULL;
    s->scale   = 1;
    s->write_mode = SAP_WRITE_REPLACE;
    /* Default byte order: red in the low byte, as a little-endian RGBA pixel. The host sets the shifts from
     * the video map's when they differ (D269). */
    s->red_shift   = 0;
    s->green_shift = 8;
    s->blue_shift  = 16;
    sap_surface_unclip(s);
}

sap_surface *sap_surface_new(int width, int height, sap_pixel_format format)
{
    if(width <= 0 || height <= 0) return NULL;

    sap_surface *s = calloc(1, sizeof(sap_surface));

    if(!s) return NULL;

    int bpp = format == SAP_PIXEL_RGBA ? 4 : 1;
    int pitch = width * bpp;

    void *pixels = calloc((size_t)pitch * (size_t)height, 1);

    if(!pixels)
    {
        free(s);
        return NULL;
    }

    sap_surface_init(s, pixels, pitch, width, height, format);

    return s;
}

void sap_surface_free(sap_surface *s)
{
    if(!s) return;

    free(s->pixels);
    free(s);
}

void sap_surface_set_scale(sap_surface *s, int scale)
{
    s->scale = scale > 1 ? scale : 1;
    sap_surface_unclip(s);
}

void sap_surface_set_write_mode(sap_surface *s, sap_write_mode mode) { s->write_mode = mode; }

void sap_surface_unclip(sap_surface *s) { s->clip = (sap_rect){0, 0, sap_width(s), sap_height(s)}; }

sap_rect sap_rect_intersect(sap_rect a, sap_rect b)
{
    int left = a.x > b.x ? a.x : b.x, top = a.y > b.y ? a.y : b.y;
    int right = a.x + a.w < b.x + b.w ? a.x + a.w : b.x + b.w, bottom = a.y + a.h < b.y + b.h ? a.y + a.h : b.y + b.h;

    if(right <= left || bottom <= top) return (sap_rect){left, top, 0, 0};

    return (sap_rect){left, top, right - left, bottom - top};
}

bool sap_rect_contains(sap_rect r, int x, int y) { return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }

void sap_surface_clip(sap_surface *s, sap_rect r)
{
    s->clip = sap_rect_intersect(r, (sap_rect){0, 0, sap_width(s), sap_height(s)});
}

void sap_draw_pixel(sap_surface *s, int x, int y, sap_colour colour)
{
    if(sap_rect_contains(s->clip, x, y)) put_pixel_sap(s, x, y, colour);
}

void sap_draw_fill(sap_surface *s, sap_rect r, sap_colour colour)
{
    r = sap_rect_intersect(r, s->clip);

    for(int y = r.y; y < r.y + r.h; y++)
        for(int x = r.x; x < r.x + r.w; x++) put_pixel_sap(s, x, y, colour);
}

void sap_draw_hline(sap_surface *s, int x, int y, int w, sap_colour colour)
{
    sap_draw_fill(s, (sap_rect){x, y, w, 1}, colour);
}

void sap_draw_vline(sap_surface *s, int x, int y, int height, sap_colour colour)
{
    sap_draw_fill(s, (sap_rect){x, y, 1, height}, colour);
}

void sap_draw_frame(sap_surface *s, sap_rect r, int thickness, sap_colour colour)
{
    sap_draw_fill(s, (sap_rect){r.x, r.y, r.w, thickness}, colour);
    sap_draw_fill(s, (sap_rect){r.x, r.y + r.h - thickness, r.w, thickness}, colour);
    sap_draw_fill(s, (sap_rect){r.x, r.y, thickness, r.h}, colour);
    sap_draw_fill(s, (sap_rect){r.x + r.w - thickness, r.y, thickness, r.h}, colour);
}

void sap_draw_shadow(sap_surface *s, sap_rect r, int offset, sap_colour colour)
{
    /* The silhouette offset by (offset, offset) shows only outside r: the right band, from offset below the
     * top to offset below the bottom, and the bottom band, which takes the corner. */
    sap_draw_pattern_fill_over(s, (sap_rect){r.x + r.w, r.y + offset, offset, r.h}, &sap_half, colour);
    sap_draw_pattern_fill_over(s, (sap_rect){r.x + offset, r.y + r.h, r.w, offset}, &sap_half, colour);
}

void sap_draw_pattern_fill(sap_surface *s, sap_rect r, const sap_pattern *pattern, sap_colour foreground,
                           sap_colour background)
{
    r = sap_rect_intersect(r, s->clip);

    for(int y = r.y; y < r.y + r.h; y++)
    {
        uint8_t row = pattern->rows[y & 7];

        for(int x = r.x; x < r.x + r.w; x++)
            put_pixel_sap(s, x, y, row & (0x80 >> (x & 7)) ? foreground : background);
    }
}

void sap_draw_pattern_fill_over(sap_surface *s, sap_rect r, const sap_pattern *pattern, sap_colour foreground)
{
    r = sap_rect_intersect(r, s->clip);

    for(int y = r.y; y < r.y + r.h; y++)
    {
        uint8_t row = pattern->rows[y & 7];

        for(int x = r.x; x < r.x + r.w; x++)
            if(row & (0x80 >> (x & 7))) put_pixel_sap(s, x, y, foreground);
    }
}

void sap_draw_invert(sap_surface *s, sap_rect r)
{
    r = sap_rect_intersect(r, s->clip);

    for(int y = r.y; y < r.y + r.h; y++)
        for(int x = r.x; x < r.x + r.w; x++)
        {
            sap_colour c = get_pixel_sap(s, x, y);
            c.r = (uint8_t)~c.r;
            c.g = (uint8_t)~c.g;
            c.b = (uint8_t)~c.b;
            put_pixel_sap(s, x, y, c);
        }
}

/** Draws @p rows of 8-pixel rows, @p bytes a row, from @p x, @p y in Sapphire pixels: @p mask's set pixels,
 *  foreground where @p image's are set. A NULL mask draws every pixel; a transparent background leaves the clear
 *  ones. Each bit becomes a scale by scale block of display pixels (D269). */
/** The coverage of the pixel at (@p column, @p row) in a packed 1bpp image of @p width pixels a row,
 *  @p bytes a row; outside the image is uncovered. */
static bool bit_at(const uint8_t *image, int bytes, int width, int rows, int column, int row)
{
    if(column < 0 || column >= width || row < 0 || row >= rows) return false;
    return (image[(size_t)row * bytes + column / 8] & (uint8_t)(0x80 >> (column & 7))) != 0;
}

/** Whether an ink pixel is plotted under the effects (D269): light thins it, outlined hollows it.
 *  @p up/down/left/right are the neighbours' coverage. */
static bool effect_plots(unsigned effects, int column, int row, bool up, bool down, bool left, bool right)
{
    if((effects & SAP_TEXT_LIGHT) && ((column + row) & 1)) return false;
    if((effects & SAP_TEXT_OUTLINED) && up && down && left && right) return false;
    return true;
}

/** The x shift the italic effect gives a row (D269): the upper rows move right. */
static int effect_dx(unsigned effects, int row, int rows)
{
    return (effects & SAP_TEXT_ITALIC) ? (rows - 1 - row) / 4 : 0;
}

/** Draws a Sapphire pixel where the surface's clip allows it. */
static void put_pixel_clipped(sap_surface *s, int x, int y, sap_colour colour)
{
    if(sap_rect_contains(s->clip, x, y)) put_pixel_sap(s, x, y, colour);
}

static void draw_bits(sap_surface *s, int x, int y, int width, int rows, const uint8_t *mask, const uint8_t *image,
                      sap_colour foreground, sap_colour background, bool transparent_bg, unsigned effects,
                      const text_xform *xf)
{
    int bytes = (width + 7) / 8;

    for(int row = 0; row < rows; row++)
    {
        int py = y + row;

        if(!xf && (py < s->clip.y || py >= s->clip.y + s->clip.h)) continue;

        for(int column = 0; column < width; column++)
        {
            int     px  = x + column;
            uint8_t bit = (uint8_t)(0x80 >> (column & 7));
            size_t  at  = (size_t)row * bytes + column / 8;

            /* A column outside the clip may still shift ink into it, by italic or bold: the ink is clipped where
             * it lands, the background where its column is. */
            bool column_in = xf || (px >= s->clip.x && px < s->clip.x + s->clip.w);

            if(mask && !(mask[at] & bit)) continue;

            if(image[at] & bit)
            {
                if(!effect_plots(effects, column, row,
                                 bit_at(image, bytes, width, rows, column, row - 1),
                                 bit_at(image, bytes, width, rows, column, row + 1),
                                 bit_at(image, bytes, width, rows, column - 1, row),
                                 bit_at(image, bytes, width, rows, column + 1, row)))
                    continue;

                int tx = px + effect_dx(effects, row, rows);

                if(xf)
                {
                    int sx, sy;

                    text_map(xf, tx, py, &sx, &sy);
                    put_pixel_clipped(s, sx, sy, foreground);

                    if(effects & SAP_TEXT_BOLD)
                    {
                        text_map(xf, tx + 1, py, &sx, &sy);
                        put_pixel_clipped(s, sx, sy, foreground);
                    }
                }
                else
                {
                    put_pixel_clipped(s, tx, py, foreground);
                    if(effects & SAP_TEXT_BOLD) put_pixel_clipped(s, tx + 1, py, foreground);
                }
            }
            else if(!transparent_bg && column_in)
            {
                if(xf)
                {
                    int sx, sy;

                    text_map(xf, px, py, &sx, &sy);
                    put_pixel_clipped(s, sx, sy, background);
                }
                else
                    put_pixel_sap(s, px, py, background);
            }
        }
    }
}

/** Draws a glyph of @p width pixels from bit column @p col0 of a proportional font's atlas, @p stride bytes
 *  a row, at @p x, @p y in Sapphire pixels: foreground where the atlas's bits are set, the background where
 *  they are clear unless it is transparent. Each bit becomes a scale by scale block of display pixels (D269). */
/** The coverage of the pixel at (@p column, @p row) of a glyph in a packed atlas: the glyph starts at
 *  bit column @p col0, the atlas is @p stride bytes a row; outside the glyph is uncovered. */
static bool atlas_bit_at(const uint8_t *atlas, int stride, int col0, int width, int rows, int column, int row)
{
    if(column < 0 || column >= width || row < 0 || row >= rows) return false;
    int bit_col = col0 + column;
    return (atlas[(size_t)row * stride + bit_col / 8] & (uint8_t)(0x80 >> (bit_col & 7))) != 0;
}

static void draw_atlas_bits(sap_surface *s, int x, int y, const uint8_t *atlas, int stride, int col0, int width,
                            int rows, sap_colour foreground, sap_colour background, bool transparent_bg,
                            unsigned effects, const text_xform *xf)
{
    for(int row = 0; row < rows; row++)
    {
        int py = y + row;

        if(!xf && (py < s->clip.y || py >= s->clip.y + s->clip.h)) continue;

        for(int column = 0; column < width; column++)
        {
            int px = x + column;

            /* A column outside the clip may still shift ink into it, by italic or bold: the ink is clipped where
             * it lands, the background where its column is. */
            bool column_in = xf || (px >= s->clip.x && px < s->clip.x + s->clip.w);

            if(atlas_bit_at(atlas, stride, col0, width, rows, column, row))
            {
                if(!effect_plots(effects, column, row,
                                 atlas_bit_at(atlas, stride, col0, width, rows, column, row - 1),
                                 atlas_bit_at(atlas, stride, col0, width, rows, column, row + 1),
                                 atlas_bit_at(atlas, stride, col0, width, rows, column - 1, row),
                                 atlas_bit_at(atlas, stride, col0, width, rows, column + 1, row)))
                    continue;

                int tx = px + effect_dx(effects, row, rows);

                if(xf)
                {
                    int sx, sy;

                    text_map(xf, tx, py, &sx, &sy);
                    put_pixel_clipped(s, sx, sy, foreground);

                    if(effects & SAP_TEXT_BOLD)
                    {
                        text_map(xf, tx + 1, py, &sx, &sy);
                        put_pixel_clipped(s, sx, sy, foreground);
                    }
                }
                else
                {
                    put_pixel_clipped(s, tx, py, foreground);
                    if(effects & SAP_TEXT_BOLD) put_pixel_clipped(s, tx + 1, py, foreground);
                }
            }
            else if(!transparent_bg && column_in)
            {
                if(xf)
                {
                    int sx, sy;

                    text_map(xf, px, py, &sx, &sy);
                    put_pixel_clipped(s, sx, sy, background);
                }
                else
                    put_pixel_sap(s, px, py, background);
            }
        }
    }
}

int sap_draw_text(sap_surface *s, const sap_font *font, int x, int y, const char *text, size_t length,
                  sap_colour foreground, sap_colour background)
{
    return sap_draw_text_ex(s, font, x, y, text, length, foreground, background, NULL);
}

int sap_draw_text_ex(sap_surface *s, const sap_font *font, int x, int y, const char *text, size_t length,
                     sap_colour foreground, sap_colour background, const sap_text_attr *attr)
{
    if(!font || !text || length == 0) return x;

    unsigned effects   = attr ? attr->effects : 0;
    unsigned rotation  = attr ? (attr->rotation & 3u) : 0u;
    unsigned alignment = attr ? (attr->alignment & 3u) : 0u;
    int      box_width = attr ? attr->box_width : 0;
    unsigned encoding  = attr ? attr->encoding : 0;
    uint16_t codepage  = attr ? attr->codepage : 0;
    int      bold      = (effects & SAP_TEXT_BOLD) ? 1 : 0;

    if(font->kind == SAP_FONT_TRUETYPE && font->ttf)
        return sap_ttf_draw_text_ex(font->ttf, s, x, y, text, length, foreground, background, attr);

    if(!font->bitmap) return x;

    bool transparent = background.a == 0;
    int  x_start     = x;
    int  height      = font->bitmap->height;

    /* A boxed or rotated block: the ink is measured first, laid out in its box, and drawn through
     *  the rotation's map, which is the identity without a rotation (D269). */
    if(rotation || box_width > 0)
    {
        int ink_w = 0, h = 0;

        /* The ink's natural extent: the measure with the rotation, the alignment and the box masked
         *  out, but the encoding kept, or the measure would count the bytes another encoding draws
         *  (D269). */
        sap_text_attr natural = {effects, 0, 0, 0, encoding, codepage};
        sap_font_measure_ex(font, text, length, &ink_w, &h, &natural);

        /* The drawn characters, for the justify's gaps: a character with no glyph, or outside a
         *  proportional font's range, is skipped, in drawing and in measuring alike. */
        int    chars = 0;
        size_t pos   = 0;

        while(pos < length)
        {
            size_t consumed;
            int    byte = text_next_glyph_byte(text, length, pos, encoding, codepage, &consumed);
            pos += consumed;

            if(byte < 0) continue;

            if(font->bitmap->widths)
            {
                const sap_bitmap_font *bm = font->bitmap;

                if(byte < bm->first || byte > bm->last) continue;
            }

            chars++;
        }

        text_layout lay = text_layout_compute(alignment, box_width, ink_w, chars);
        int         a   = box_width > 0 ? box_width : ink_w;
        text_xform  xf  = {x, y, a, h, rotation};
        int         off = lay.offset;
        int         gap = 0, drawn = 0;

        if(font->bitmap->widths)
        {
            const sap_bitmap_font *bm = font->bitmap;
            size_t               pos = 0;

            while(pos < length)
            {
                size_t consumed;
                int    byte = text_next_glyph_byte(text, length, pos, encoding, codepage, &consumed);
                pos += consumed;

                if(byte < 0 || byte < bm->first || byte > bm->last) continue;

                int idx = byte - bm->first;
                int col = 0;

                for(int k = 0; k < idx; k++) col += bm->widths[k];

                draw_atlas_bits(s, off, 0, bm->glyphs, bm->stride, col, bm->widths[idx], bm->height, foreground,
                                background, transparent, effects, &xf);

                off += bm->widths[idx] + bold;
                drawn++;

                if(drawn < chars) off += text_justify_share(&lay, gap++);
            }
        }
        else
        {
            size_t pos = 0;

            while(pos < length)
            {
                size_t consumed;
                int    byte = text_next_glyph_byte(text, length, pos, encoding, codepage, &consumed);
                pos += consumed;

                if(byte < 0) continue;

                draw_bits(s, off, 0, 8, font->bitmap->height, NULL,
                          font->bitmap->glyphs + (size_t)byte * font->bitmap->height, foreground,
                          background, transparent, effects, &xf);

                off += 8 + bold;
                drawn++;

                if(drawn < chars) off += text_justify_share(&lay, gap++);
            }
        }

        /* The underline spans the text's advance and turns with the block: under it at 0, at its
         *  left at 90, over it at 180, at its right at 270 (D269). */
        int u = off - lay.offset;

        if((effects & SAP_TEXT_UNDERLINED) && u > 0)
        {
            if(!rotation)
                sap_draw_hline(s, x + lay.offset, y + h - 1, u, foreground);
            else
                switch(rotation)
                {
                    case SAP_TEXT_ROTATE_90:  sap_draw_vline(s, x, y + lay.offset, u, foreground);                 break;
                    case SAP_TEXT_ROTATE_180: sap_draw_hline(s, x + a - lay.offset - u, y, u, foreground);         break;
                    case SAP_TEXT_ROTATE_270: sap_draw_vline(s, x + h - 1, y + a - lay.offset - u, u, foreground); break;
                    default: break;
                }
        }

        if(!rotation) return x + off;

        return x + ((rotation & 1u) ? h : a);
    }

    /* A proportional font: each character's cell is drawn from the atlas and the pen advances by its width.
     *  Characters outside the font's range are skipped, in drawing and in measuring alike. */
    if(font->bitmap->widths)
    {
        const sap_bitmap_font *bm = font->bitmap;
        size_t               pos = 0;

        while(pos < length)
        {
            size_t consumed;
            int    byte = text_next_glyph_byte(text, length, pos, encoding, codepage, &consumed);
            pos += consumed;

            if(byte < 0 || byte < bm->first || byte > bm->last) continue;

            int idx = byte - bm->first;
            int col = 0;

            for(int k = 0; k < idx; k++) col += bm->widths[k];

            draw_atlas_bits(s, x, y, bm->glyphs, bm->stride, col, bm->widths[idx], bm->height, foreground,
                            background, transparent, effects, NULL);

            x += bm->widths[idx] + bold;
        }
    }
    else
    {
        size_t pos = 0;

        while(pos < length)
        {
            size_t consumed;
            int    byte = text_next_glyph_byte(text, length, pos, encoding, codepage, &consumed);
            pos += consumed;

            if(byte < 0) continue;

            draw_bits(s, x, y, 8, font->bitmap->height, NULL,
                      font->bitmap->glyphs + (size_t)byte * font->bitmap->height, foreground, background,
                      transparent, effects, NULL);

            x += 8 + bold;
        }
    }

    /* The underline: a line under the text, in the ink's colour (D269). */
    if(effects & SAP_TEXT_UNDERLINED)
        sap_draw_hline(s, x_start, y + height - 1, x - x_start, foreground);

    return x;
}

void sap_font_measure(const sap_font *font, const char *text, size_t length, int *w, int *h)
{
    sap_font_measure_ex(font, text, length, w, h, NULL);
}

void sap_font_measure_ex(const sap_font *font, const char *text, size_t length, int *w, int *h,
                         const sap_text_attr *attr)
{
    if(w) *w = 0;
    if(h) *h = 0;

    if(!font) return;

    unsigned effects   = attr ? attr->effects : 0;
    unsigned rotation  = attr ? (attr->rotation & 3u) : 0u;
    int      box_width = attr ? attr->box_width : 0;
    unsigned encoding  = attr ? attr->encoding : 0;
    uint16_t codepage  = attr ? attr->codepage : 0;
    int      bold      = (effects & SAP_TEXT_BOLD) ? 1 : 0;

    if(font->kind == SAP_FONT_TRUETYPE && font->ttf)
    {
        sap_ttf_measure_ex(font->ttf, text, length, w, h, attr);
        return;
    }

    /* A proportional font measures the sum of its characters' advances; characters outside its range count
     *  nothing, as drawing skips them. */
    if(font->bitmap && font->bitmap->widths)
    {
        const sap_bitmap_font *bm = font->bitmap;
        int width = 0;
        size_t pos = 0;

        while(pos < length)
        {
            size_t consumed;
            int    byte = text_next_glyph_byte(text, length, pos, encoding, codepage, &consumed);
            pos += consumed;

            if(byte < 0 || byte < bm->first || byte > bm->last) continue;

            width += bm->widths[byte - bm->first] + bold;
        }

        /* The italic's shear reaches past the last advance. */
        if(effects & SAP_TEXT_ITALIC) width += (bm->height - 1) / 4;

        /* A box makes the block the box (D269). */
        if(box_width > 0) width = box_width;

        /* A quarter turn swaps the block's width and height (D269). */
        if(rotation & 1u)
        {
            if(w) *w = font->height;
            if(h) *h = width;
        }
        else
        {
            if(w) *w = width;
            if(h) *h = font->height;
        }
        return;
    }

    /* A fixed font measures its characters' cells; in UTF-8 a character the code page lacks is skipped,
     *  as drawing skips it, so it counts nothing. */
    int count = (int)length;

    if(encoding == SAP_TEXT_ENCODING_UTF8)
    {
        count = 0;
        size_t pos = 0;

        while(pos < length)
        {
            size_t consumed;
            int    byte = text_next_glyph_byte(text, length, pos, encoding, codepage, &consumed);
            pos += consumed;

            if(byte >= 0) count++;
        }
    }

    int width = count * (8 + bold) + ((effects & SAP_TEXT_ITALIC) ? (font->height - 1) / 4 : 0);

    if(box_width > 0) width = box_width;

    if(rotation & 1u)
    {
        if(w) *w = font->height;
        if(h) *h = width;
    }
    else
    {
        if(w) *w = width;
        if(h) *h = font->height;
    }
}

/* ----- Word wrap (D420). */

bool sap_text_wrap_next(const char *text, const sap_font *font, int width, size_t *pos, size_t *off,
                        size_t *len)
{
    if(!text || !font || !pos || !off || !len) return false;

    size_t n = strlen(text), p = *pos;

    if(p >= n) return false;

    /* A wrapped line starts at its first word: leading spaces are dropped. */
    while(p < n && text[p] == ' ') p++;

    if(p >= n)
    {
        *pos = n;
        return false;
    }

    size_t start = p, fit = p, space = (size_t)-1, i = p;

    /* The longest prefix that fits, and the last space inside it. */
    while(i < n)
    {
        int w = 0;
        sap_font_measure(font, text + start, i + 1 - start, &w, NULL);

        if(width > 0 && w > width) break;

        fit = i + 1;
        if(text[i] == ' ') space = i;
        i++;
    }

    if(i >= n)
    {
        /* The rest fits on this line. */
        *off = start;
        *len = n - start;
        *pos = n;
        return true;
    }

    /* The character that did not fit is a space: the words before it fit whole, and the line breaks there. */
    if(text[i] == ' ') space = i;

    if(space != (size_t)-1 && space > start)
    {
        /* Break at the last space that fits, without the spaces before it; the next line starts after it. */
        size_t end = space;

        while(end > start && text[end - 1] == ' ') end--;

        *off = start;
        *len = end - start;
        *pos = space + 1;
    }
    else
    {
        /* A word wider than the line splits mid-word; one character always goes, so this cannot loop. */
        if(fit <= start) fit = start + 1;
        *off   = start;
        *len   = fit - start;
        *pos   = fit;
    }

    return true;
}

void sap_draw_bitmap(sap_surface *s, const sap_bitmap *b, int x, int y, sap_colour foreground, sap_colour background)
{
    draw_bits(s, x, y, b->width, b->height, b->mask, b->image, foreground, background, background.a == 0, 0, NULL);
}

void sap_draw_blit(sap_surface *dst, int x, int y, const sap_surface *src, sap_rect r)
{
    /* Clips the source rectangle to the source surface, in Sapphire pixels. */
    r = sap_rect_intersect(r, (sap_rect){0, 0, sap_width(src), sap_height(src)});

    if(r.w <= 0 || r.h <= 0) return;

    /* Clips the destination to the destination's clip, in Sapphire pixels. */
    sap_rect dst_r = sap_rect_intersect((sap_rect){x, y, r.w, r.h}, dst->clip);

    if(dst_r.w <= 0 || dst_r.h <= 0) return;

    /* Adjusts the source rectangle for the clipped destination. */
    int src_x = r.x + (dst_r.x - x);
    int src_y = r.y + (dst_r.y - y);

    for(int row = 0; row < dst_r.h; row++)
        for(int col = 0; col < dst_r.w; col++)
        {
            sap_colour c = get_pixel_sap(src, src_x + col, src_y + row);

            /* Transparent pixels are left, whatever the writing mode. */
            if(c.a == 0) continue;

            put_pixel_sap(dst, dst_r.x + col, dst_r.y + row, c);
        }
}

void sap_draw_copy(sap_surface *s, sap_rect r, int x, int y)
{
    int bpp = format_bpp(s->format);

    r = sap_rect_intersect(r, (sap_rect){0, 0, s->width, s->height});

    sap_rect to = sap_rect_intersect((sap_rect){x, y, r.w, r.h}, (sap_rect){0, 0, s->width, s->height});

    /* Rows in the order that does not overwrite those still to copy. */
    int dx = to.x - x, dy = to.y - y, w = to.w, h = to.h;

    if(y <= r.y)
        for(int row = 0; row < h; row++)
            memmove((uint8_t *)s->pixels + (size_t)(to.y + row) * s->pitch + (size_t)to.x * bpp,
                    (uint8_t *)s->pixels + (size_t)(r.y + dy + row) * s->pitch + (size_t)(r.x + dx) * bpp,
                    (size_t)w * bpp);
    else
        for(int row = h - 1; row >= 0; row--)
            memmove((uint8_t *)s->pixels + (size_t)(to.y + row) * s->pitch + (size_t)to.x * bpp,
                    (uint8_t *)s->pixels + (size_t)(r.y + dy + row) * s->pitch + (size_t)(r.x + dx) * bpp,
                    (size_t)w * bpp);
}

size_t sap_draw_save_size(sap_rect r, int bytes_per_pixel)
{
    return r.w > 0 && r.h > 0 ? (size_t)r.w * (size_t)r.h * (size_t)bytes_per_pixel : 0;
}

void sap_draw_save(const sap_surface *s, sap_rect r, void *buffer, int bytes_per_pixel)
{
    uint8_t *out = buffer;

    for(int y = 0; y < r.h; y++)
        for(int x = 0; x < r.w; x++)
        {
            int px = r.x + x, py = r.y + y;

            if(px >= 0 && py >= 0 && px < s->width && py < s->height)
                memcpy(out, (const uint8_t *)s->pixels + (size_t)py * s->pitch + (size_t)px * bytes_per_pixel,
                       (size_t)bytes_per_pixel);
            else
                memset(out, 0, (size_t)bytes_per_pixel);

            out += bytes_per_pixel;
        }
}

void sap_draw_restore(sap_surface *s, sap_rect r, const void *buffer, int bytes_per_pixel)
{
    const uint8_t *in = buffer;

    for(int y = 0; y < r.h; y++)
        for(int x = 0; x < r.w; x++)
        {
            int px = r.x + x, py = r.y + y;

            if(px >= 0 && py >= 0 && px < s->width && py < s->height)
                memcpy((uint8_t *)s->pixels + (size_t)py * s->pitch + (size_t)px * bytes_per_pixel, in,
                       (size_t)bytes_per_pixel);

            in += bytes_per_pixel;
        }
}

void sap_draw_dotted_hline(sap_surface *s, int x, int y, int w, sap_colour colour)
{
    for(int i = 0; i < w; i += 2) sap_draw_pixel(s, x + i, y, colour);
}

void sap_draw_dotted_vline(sap_surface *s, int x, int y, int height, sap_colour colour)
{
    for(int i = 0; i < height; i += 2) sap_draw_pixel(s, x, y + i, colour);
}

void sap_draw_disc(sap_surface *s, int cx, int cy, int r, sap_colour colour)
{
    for(int dy = -r; dy <= r; dy++)
        for(int dx = -r; dx <= r; dx++)
            if(dx * dx + dy * dy <= r * r + r) sap_draw_pixel(s, cx + dx, cy + dy, colour);
}

void sap_draw_circle(sap_surface *s, int cx, int cy, int r, sap_colour colour)
{
    for(int dy = -r; dy <= r; dy++)
        for(int dx = -r; dx <= r; dx++)
        {
            int d = dx * dx + dy * dy;

            if(d <= r * r + r && d > (r - 1) * (r - 1) + (r - 1)) sap_draw_pixel(s, cx + dx, cy + dy, colour);
        }
}

void sap_draw_line(sap_surface *s, int x0, int y0, int x1, int y1, sap_colour colour)
{
    int dx = abs(x1 - x0), dy = abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx - dy;

    for(;;)
    {
        sap_draw_pixel(s, x0, y0, colour);

        if(x0 == x1 && y0 == y1) break;

        int e2 = 2 * err;

        if(e2 > -dy)
        {
            err -= dy;
            x0  += sx;
        }

        if(e2 < dx)
        {
            err += dx;
            y0  += sy;
        }
    }
}

void sap_draw_round_box(sap_surface *s, sap_rect r, int radius, sap_colour colour)
{
    if(radius <= 0)
    {
        sap_draw_fill(s, r, colour);
        return;
    }

    /* Centre: everything but the corner squares. */
    sap_draw_fill(s, (sap_rect){r.x + radius, r.y, r.w - 2 * radius, r.h}, colour);
    sap_draw_fill(s, (sap_rect){r.x, r.y + radius, radius, r.h - 2 * radius}, colour);
    sap_draw_fill(s, (sap_rect){r.x + r.w - radius, r.y + radius, radius, r.h - 2 * radius}, colour);

    /* Corners: a quarter disc each, centred at the inner corner of the corner square, so the very corner is
     * rounded off. The pixel centres are compared in doubled coordinates. */
    for(int dy = 0; dy < radius; dy++)
        for(int dx = 0; dx < radius; dx++)
            if((2 * dx + 1) * (2 * dx + 1) + (2 * dy + 1) * (2 * dy + 1) <= 4 * radius * radius)
            {
                sap_draw_pixel(s, r.x + radius - 1 - dx, r.y + radius - 1 - dy, colour);
                sap_draw_pixel(s, r.x + r.w - radius + dx, r.y + radius - 1 - dy, colour);
                sap_draw_pixel(s, r.x + radius - 1 - dx, r.y + r.h - radius + dy, colour);
                sap_draw_pixel(s, r.x + r.w - radius + dx, r.y + r.h - radius + dy, colour);
            }
}

/** Whether the pixel at offset (@p x, @p y) within @p r is inside the ellipse inscribed in @p r. The pixel
 *  centres are compared in doubled coordinates, so that even sizes stay symmetric about the rect's centre. */
static bool ellipse_inside(sap_rect r, int x, int y)
{
    if(x < 0 || y < 0 || x >= r.w || y >= r.h) return false;

    int64_t X = 2 * x + 1 - r.w;
    int64_t Y = 2 * y + 1 - r.h;

    return X * X * r.h * r.h + Y * Y * r.w * r.w <= (int64_t)r.w * r.w * r.h * r.h;
}

void sap_draw_ellipse(sap_surface *s, sap_rect r, sap_colour colour)
{
    /* The outline: the pixels inside the ellipse with a neighbour outside it or outside the rect, so the
     * ellipse stays inside @p r and touches the middle of each of its edges. */
    for(int y = 0; y < r.h; y++)
        for(int x = 0; x < r.w; x++)
            if(ellipse_inside(r, x, y) &&
               (!ellipse_inside(r, x - 1, y) || !ellipse_inside(r, x + 1, y) || !ellipse_inside(r, x, y - 1) ||
                !ellipse_inside(r, x, y + 1)))
                sap_draw_pixel(s, r.x + x, r.y + y, colour);
}

void sap_draw_polyline(sap_surface *s, const sap_point *points, int count, sap_colour colour)
{
    for(int i = 0; i + 1 < count; i++)
        sap_draw_line(s, points[i].x, points[i].y, points[i + 1].x, points[i + 1].y, colour);
}

void sap_draw_polygon(sap_surface *s, const sap_point *points, int count, sap_colour colour)
{
    if(count < 3) return;

    /* Scanline fill: for each row, find the x crossings and fill between pairs. */
    int min_y = points[0].y, max_y = points[0].y;

    for(int i = 1; i < count; i++)
    {
        if(points[i].y < min_y) min_y = points[i].y;
        if(points[i].y > max_y) max_y = points[i].y;
    }

    int *xs = malloc((size_t)count * sizeof(int));

    if(!xs) return;

    for(int y = min_y; y <= max_y; y++)
    {
        int n = 0;

        for(int i = 0; i < count; i++)
        {
            int j = (i + 1) % count;

            if((points[i].y <= y && points[j].y > y) || (points[j].y <= y && points[i].y > y))
            {
                int x = points[i].x + (y - points[i].y) * (points[j].x - points[i].x) / (points[j].y - points[i].y);
                xs[n++] = x;
            }
        }

        /* Sort the crossings. */
        for(int i = 0; i < n; i++)
            for(int j = i + 1; j < n; j++)
                if(xs[j] < xs[i])
                {
                    int t = xs[i];
                    xs[i] = xs[j];
                    xs[j] = t;
                }

        /* Fill between pairs. */
        for(int i = 0; i + 1 < n; i += 2)
            sap_draw_hline(s, xs[i], y, xs[i + 1] - xs[i] + 1, colour);
    }

    free(xs);
}

/* ----- Line styles (D402). */

/** The pattern of a line style, a bit a Sapphire pixel, repeated every 8. */
static uint8_t line_style_pattern(sap_line_style style)
{
    switch(style)
    {
        case SAP_LINE_DOTTED:   return 0xAA;  /* 10101010: every other pixel. */
        case SAP_LINE_DASHED:   return 0xF0;  /* 11110000: four on, four off. */
        case SAP_LINE_DASHDOT:  return 0xE8;  /* 11101000: dash, gap, dot, gap. */
        case SAP_LINE_SOLID:
        default:                return 0xFF;
    }
}

void sap_draw_line_styled(sap_surface *s, int x0, int y0, int x1, int y1, sap_colour colour,
                          sap_line_style style, int width)
{
    if(width < 1) width = 1;

    uint8_t pattern = line_style_pattern(style);

    int dx = abs(x1 - x0), dy = abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx - dy;
    int step = 0;

    for(;;)
    {
        if(pattern & (0x80 >> (step & 7)))
        {
            /* Draws the pixel, and width-1 more beside it, perpendicular to the line. */
            for(int w = 0; w < width; w++)
            {
                int ox = 0, oy = 0;

                if(dx > dy) oy = w - width / 2;  /* Horizontal line: width goes down. */
                else        ox = w - width / 2;  /* Vertical line: width goes across. */

                sap_draw_pixel(s, x0 + ox, y0 + oy, colour);
            }
        }

        if(x0 == x1 && y0 == y1) break;

        int e2 = 2 * err;

        if(e2 > -dy) { err -= dy; x0 += sx; }
        if(e2 < dx)  { err += dx; y0 += sy; }

        step++;
    }
}

/* ----- Flood fill (D402). */

void sap_draw_flood_fill(sap_surface *s, int x, int y, sap_colour colour)
{
    if(!sap_rect_contains(s->clip, x, y)) return;

    sap_colour target = get_pixel_sap(s, x, y);

    /* The same colour: nothing to do. */
    if(target.r == colour.r && target.g == colour.g && target.b == colour.b && target.a == colour.a) return;

    int w = sap_width(s), h = sap_height(s);

    /* A scanline flood fill with an explicit stack, to stay off the call stack; it grows as the region needs. */
    int  stack_size = w + h + 16;
    int *stack = malloc((size_t)stack_size * 2 * sizeof(int));

    if(!stack) return;

    int sp = 0;
    stack[sp * 2] = x; stack[sp * 2 + 1] = y; sp++;

    while(sp > 0)
    {
        sp--;
        int px = stack[sp * 2], py = stack[sp * 2 + 1];

        if(px < 0 || py < 0 || px >= w || py >= h) continue;
        if(!sap_rect_contains(s->clip, px, py)) continue;

        sap_colour c = get_pixel_sap(s, px, py);

        if(c.r != target.r || c.g != target.g || c.b != target.b || c.a != target.a) continue;

        /* Finds the extent of the row. */
        int left = px, right = px;

        while(left > 0 && sap_rect_contains(s->clip, left - 1, py))
        {
            sap_colour l = get_pixel_sap(s, left - 1, py);
            if(l.r != target.r || l.g != target.g || l.b != target.b || l.a != target.a) break;
            left--;
        }

        while(right < w - 1 && sap_rect_contains(s->clip, right + 1, py))
        {
            sap_colour r = get_pixel_sap(s, right + 1, py);
            if(r.r != target.r || r.g != target.g || r.b != target.b || r.a != target.a) break;
            right++;
        }

        /* Fills the row. */
        for(int fx = left; fx <= right; fx++) put_pixel_sap(s, fx, py, colour);

        /* Pushes one pixel of each run still to fill in the rows above and below. */
        for(int ny = py - 1; ny <= py + 1; ny += 2)
        {
            if(ny < 0 || ny >= h) continue;

            bool in_run = false;

            for(int fx = left; fx <= right; fx++)
            {
                sap_colour n    = get_pixel_sap(s, fx, ny);
                bool       fill = sap_rect_contains(s->clip, fx, ny) && n.r == target.r && n.g == target.g &&
                            n.b == target.b && n.a == target.a;

                if(fill && !in_run)
                {
                    if(sp == stack_size)
                    {
                        int *grown = realloc(stack, (size_t)stack_size * 4 * sizeof(int));

                        if(!grown)
                        {
                            free(stack);
                            return;
                        }

                        stack = grown;
                        stack_size *= 2;
                    }

                    stack[sp * 2]     = fx;
                    stack[sp * 2 + 1] = ny;
                    sp++;
                }

                in_run = fill;
            }
        }
    }

    free(stack);
}

/* ----- Arcs and pie slices (D402). */

/** The angle of a point from a centre, in tenths of a degree, 0 to 3599, counterclockwise from 3 o'clock. */
static int point_angle(int cx, int cy, int x, int y)
{
    int dx = x - cx, dy = cy - y;  /* y is up, not down. */

    if(dx == 0 && dy == 0) return 0;

    /* The angle in the first quadrant, from the smaller side over the larger: atan(t), t from 0 to 1, is close to
     * 45 t + 15.64 t (1 - t) degrees, which avoids the floating-point library. */
    int64_t adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    int64_t num = adx < ady ? adx : ady, den = adx < ady ? ady : adx;
    int     a   = (int)((450 * num) / den + (156 * num * (den - num)) / (den * den));

    if(ady > adx) a = 900 - a;

    /* Then into the point's quadrant. */
    if(dx < 0) a = dy >= 0 ? 1800 - a : 1800 + a;
    else if(dy < 0) a = a ? 3600 - a : 0;

    return a;
}

/** The sweep from @p start to @p end, in tenths of a degree counterclockwise: normalized into 0 to 3599, or all of the
 *  circle when it spans 3600 or more. */
typedef struct
{
    int  start, end;
    bool full;
} arc_sweep;

static arc_sweep arc_sweep_of(int start, int end)
{
    arc_sweep sweep = {start, end, end - start >= 3600};

    sweep.start %= 3600;
    if(sweep.start < 0) sweep.start += 3600;
    sweep.end %= 3600;
    if(sweep.end < 0) sweep.end += 3600;

    return sweep;
}

static bool arc_sweep_has(const arc_sweep *sweep, int angle)
{
    if(sweep->full) return true;
    if(sweep->start <= sweep->end) return angle >= sweep->start && angle <= sweep->end;
    return angle >= sweep->start || angle <= sweep->end;
}

void sap_draw_arc(sap_surface *s, sap_rect r, int start_angle, int end_angle, sap_colour colour)
{
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    int rx = r.w / 2, ry = r.h / 2;

    if(rx <= 0 || ry <= 0) return;

    arc_sweep sweep = arc_sweep_of(start_angle, end_angle);

    for(int y = -ry; y <= ry; y++)
        for(int x = -rx; x <= rx; x++)
        {
            int64_t d = (int64_t)x * x * ry * ry + (int64_t)y * y * rx * rx;
            int64_t r2 = (int64_t)rx * rx * ry * ry;

            /* On the ellipse's edge. */
            if(d > r2 + rx * ry || d <= r2 - rx * ry) continue;

            if(arc_sweep_has(&sweep, point_angle(cx, cy, cx + x, cy + y))) sap_draw_pixel(s, cx + x, cy + y, colour);
        }
}

void sap_draw_pie_slice(sap_surface *s, sap_rect r, int start_angle, int end_angle, sap_colour colour)
{
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    int rx = r.w / 2, ry = r.h / 2;

    if(rx <= 0 || ry <= 0) return;

    arc_sweep sweep = arc_sweep_of(start_angle, end_angle);

    for(int y = -ry; y <= ry; y++)
        for(int x = -rx; x <= rx; x++)
        {
            int64_t d = (int64_t)x * x * ry * ry + (int64_t)y * y * rx * rx;
            int64_t r2 = (int64_t)rx * rx * ry * ry;

            if(d > r2 + rx * ry) continue;  /* Outside the ellipse. */

            if(arc_sweep_has(&sweep, point_angle(cx, cy, cx + x, cy + y))) sap_draw_pixel(s, cx + x, cy + y, colour);
        }
}

/* ----- Mouse pointer shapes (D402). */

/* The standard shapes, 1 bit a pixel, rows padded to whole bytes. */

static const uint8_t arrow_mask[] = {
    0x80, 0x00, 0xC0, 0x00, 0xE0, 0x00, 0xF0, 0x00,
    0xF8, 0x00, 0xFC, 0x00, 0xFE, 0x00, 0xFF, 0x00,
    0xFF, 0x80, 0xFF, 0xC0, 0xFF, 0xE0, 0xF8, 0x00,
    0xD8, 0x00, 0x8C, 0x00, 0x0C, 0x00, 0x06, 0x00,
};

static const uint8_t arrow_image[] = {
    0x80, 0x00, 0xC0, 0x00, 0xE0, 0x00, 0xF0, 0x00,
    0xF8, 0x00, 0xFC, 0x00, 0xFE, 0x00, 0xFF, 0x00,
    0xFF, 0x80, 0xFF, 0xC0, 0xFF, 0xE0, 0xF8, 0x00,
    0xD8, 0x00, 0x8C, 0x00, 0x0C, 0x00, 0x06, 0x00,
};

static const uint8_t hourglass_mask[] = {
    0xFF, 0x7E, 0x3C, 0x18, 0x18, 0x3C, 0x7E, 0xFF,
};

static const uint8_t hourglass_image[] = {
    0xFF, 0x7E, 0x3C, 0x18, 0x18, 0x3C, 0x7E, 0xFF,
};

static const uint8_t cross_mask[] = {
    0x18, 0x18, 0x18, 0x18, 0xFF, 0xFF, 0x18, 0x18, 0x18, 0x18,
};

static const uint8_t cross_image[] = {
    0x18, 0x18, 0x18, 0x18, 0xFF, 0xFF, 0x18, 0x18, 0x18, 0x18,
};

static const uint8_t hand_mask[] = {
    0x30, 0x78, 0xF8, 0xF8, 0xF8, 0xFC, 0xFC, 0x7E, 0x3C, 0x18,
};

static const uint8_t hand_image[] = {
    0x30, 0x78, 0xF8, 0xF8, 0xF8, 0xFC, 0xFC, 0x7E, 0x3C, 0x18,
};

static const uint8_t ibeam_mask[] = {
    0x7E, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x7E,
};

static const uint8_t ibeam_image[] = {
    0x7E, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x7E,
};

const sap_cursor sap_cursor_arrow = {8, 16, 0, 0, arrow_mask, arrow_image};
const sap_cursor sap_cursor_hourglass = {8, 8, 4, 4, hourglass_mask, hourglass_image};
const sap_cursor sap_cursor_cross = {8, 10, 4, 5, cross_mask, cross_image};
const sap_cursor sap_cursor_hand = {8, 10, 2, 0, hand_mask, hand_image};
const sap_cursor sap_cursor_ibeam = {8, 10, 4, 5, ibeam_mask, ibeam_image};

void sap_draw_cursor(sap_surface *s, const sap_cursor *cursor, int x, int y, sap_colour foreground,
                     sap_colour background)
{
    if(!cursor || !cursor->mask || !cursor->image) return;

    int bytes = (cursor->width + 7) / 8;
    int px = x - cursor->hot_x, py = y - cursor->hot_y;

    for(int row = 0; row < cursor->height; row++)
        for(int col = 0; col < cursor->width; col++)
        {
            size_t  at  = (size_t)row * bytes + (size_t)col / 8;
            uint8_t bit = (uint8_t)(0x80 >> (col & 7));

            if(!(cursor->mask[at] & bit)) continue;

            sap_colour c = (cursor->image[at] & bit) ? foreground : background;

            put_pixel_sap(s, px + col, py + row, c);
        }
}

/* ----- Colour images (D402). */

/** A colour image: an off-screen surface holding the pixels. */
struct sap_image
{
    sap_surface *surface;
};

sap_image *sap_image_new(int width, int height, sap_pixel_format format, const void *pixels)
{
    if(width <= 0 || height <= 0 || !pixels) return NULL;

    sap_image *img = calloc(1, sizeof(sap_image));

    if(!img) return NULL;

    img->surface = sap_surface_new(width, height, format);

    if(!img->surface)
    {
        free(img);
        return NULL;
    }

    /* Copies the caller's pixels into the surface's buffer. */
    int bpp = format == SAP_PIXEL_RGBA ? 4 : 1;

    for(int y = 0; y < height; y++)
        memcpy((uint8_t *)img->surface->pixels + (size_t)y * img->surface->pitch,
               (const uint8_t *)pixels + (size_t)y * width * bpp,
               (size_t)width * bpp);

    return img;
}

void sap_image_free(sap_image *img)
{
    if(!img) return;

    sap_surface_free(img->surface);
    free(img);
}

void sap_draw_image(sap_surface *s, const sap_image *img, int x, int y)
{
    if(!s || !img || !img->surface) return;

    sap_draw_blit(s, x, y, img->surface, (sap_rect){0, 0, sap_width(img->surface), sap_height(img->surface)});
}
