// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file font.c
 * @brief TrueType font rendering for Sapphire, using FreeType (D269).
 *
 * Glyphs are rasterized on demand at the native pixel size into a cache indexed by codepoint.
 * FreeType runs the font's own TrueType hinting bytecode (interpreter v35, classic full hinting),
 * which snaps stems to the pixel grid — the crisp dark text an OS gives, where an unhinted
 * rasterizer gives grey mush at small sizes. Each cached glyph is an 8-bit alpha bitmap; drawing
 * blends the foreground and the background by each pixel's coverage, so edges come out grey, and
 * over a transparent background the foreground is plotted at its coverage for the surface to blend
 * in. The surface's scale handles display scaling transparently through sap_draw_pixel().
 */

#include "sap_ttf.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <ft2build.h>
#include FT_FREETYPE_H

#include "sap_gpos.h"
#include "sap_text_encoding.h"
#include "sap_text_xform.h"

/** The glyph cache: a fixed array of cached glyphs indexed by codepoint (0-255). */
#define TTF_CACHE_SIZE 256

/** FreeType's library handle, shared by every font in the process; the host is one thread, one
 *  address space (D403), so a lazy one-time init is enough. Never torn down: faces come and go,
 *  the library lives as long as the process. */
static FT_Library ft_library;
static bool       ft_library_ready;

static bool ft_ready(void)
{
    if(ft_library_ready) return true;

    if(FT_Init_FreeType(&ft_library)) return false;

    ft_library_ready = true;
    return true;
}

/** A cached glyph's bitmap and metrics. */
typedef struct
{
    uint8_t *bitmap;   ///< Alpha values, w * h bytes; NULL when not yet rasterized.
    int      w, h;     ///< Bitmap dimensions in pixels.
    int      xoff, yoff; ///< Offset from the draw origin to the bitmap's top-left.
    int      advance;  ///< Horizontal advance to the next character, in pixels.
    uint16_t index;    ///< The glyph index, for GPOS kerning.
    bool     valid;    ///< Whether this entry has been rasterized.
} ttf_glyph;

/** The TrueType font state. */
struct sap_ttf_font
{
    FT_Face     face;        ///< The FreeType face; the file data is owned by the caller.
    const unsigned char *data; ///< The font file data, owned by the caller.
    float     scale;         ///< Font units to pixels, for GPOS kerning.
    float     em_pixels;     ///< The em size in pixels.
    bool      hinting;       ///< Whether glyphs load hinted (FreeType's default; D269).
    int       ascent;        ///< Scaled ascent in pixels.
    int       descent;       ///< Scaled descent in pixels (negative).
    int       line_gap;      ///< Scaled line gap in pixels.
    sap_gpos *gpos;          ///< GPOS kerning, NULL when the font has none.
    ttf_glyph cache[TTF_CACHE_SIZE]; ///< Per-codepoint glyph cache, for the first TTF_CACHE_SIZE codepoints.
    ttf_glyph scratch;       ///< A higher codepoint's glyph, rasterized on every call.
};

/** The offset of the first face inside the file, for reading tables directly (GPOS): 0 for a
 *  plain font, the first offset table's entry for a collection. The font has passed
 *  sap_ttf_check(), so the header is sound. */
static size_t face0_offset(const unsigned char *data, size_t size)
{
    if(size >= 16 && memcmp(data, "ttcf", 4) == 0)
    {
        uint32_t off = ((uint32_t)data[12] << 24) | ((uint32_t)data[13] << 16) |
                       ((uint32_t)data[14] << 8) | (uint32_t)data[15];

        if(off < size) return off;
    }

    return 0;
}

/** Finds a table in the font's directory; the font has passed sap_ttf_check(), so the directory is
 *  sound. Table offsets are absolute within the file. Returns false when the table is absent. */
static bool find_table(const unsigned char *data, size_t size, size_t font_start, const char tag[4],
                       size_t *off, size_t *len)
{
    if(font_start > size || size - font_start < 12) return false;

    const unsigned char *d = data + font_start;
    uint16_t             num = (uint16_t)((uint16_t)(d[4] << 8) | d[5]);

    if((size_t)num > (size - font_start - 12) / 16) return false;

    for(uint16_t i = 0; i < num; i++)
    {
        const unsigned char *rec = d + 12 + (size_t)i * 16;

        if(memcmp(rec, tag, 4) != 0) continue;

        uint32_t o = ((uint32_t)rec[8] << 24) | ((uint32_t)rec[9] << 16) | ((uint32_t)rec[10] << 8) |
                     rec[11];
        uint32_t l = ((uint32_t)rec[12] << 24) | ((uint32_t)rec[13] << 16) | ((uint32_t)rec[14] << 8) |
                     rec[15];

        if((uint64_t)o + l > size) return false;

        *off = o;
        *len = l;
        return true;
    }
    return false;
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

/** The coverage of the pixel at (@p col, @p row) of a cached glyph; outside the glyph is uncovered. */
static bool glyph_bit(const ttf_glyph *g, int col, int row)
{
    if(col < 0 || col >= g->w || row < 0 || row >= g->h) return false;
    return g->bitmap[(size_t)row * g->w + col] > 0;
}

/** Rasterizes and caches the glyph for @p codepoint. Returns the cached entry. */
static const ttf_glyph *get_glyph(sap_ttf_font *font, uint32_t codepoint)
{
    /* The cache holds the first TTF_CACHE_SIZE codepoints, indexed by codepoint. A higher codepoint is
     *  rasterized into the scratch entry on every call: caching it would take a slot per codepoint, and
     *  indexing the cache with it would read far outside the array (D269). */
    bool      cached = codepoint < TTF_CACHE_SIZE;
    ttf_glyph *g     = cached ? &font->cache[codepoint] : &font->scratch;

    if(cached && g->valid) return g;

    if(!cached)
    {
        free(g->bitmap);  /* the scratch entry's previous glyph */
        memset(g, 0, sizeof(*g));
    }

    FT_UInt glyph_index = FT_Get_Char_Index(font->face, (FT_ULong)codepoint);

    if(glyph_index == 0 && codepoint != 0)
        glyph_index = FT_Get_Char_Index(font->face, 0xFFFD);

    g->index = (uint16_t)glyph_index;

    /* Hinted loading runs the font's own TrueType bytecode (interpreter v35): stems snap to the
     *  pixel grid and come out as full pixels instead of grey mush (D269). A font without
     *  instructions renders unhinted either way, which is what a pixel font wants. */
    FT_Int32 load_flags = font->hinting ? FT_LOAD_DEFAULT : FT_LOAD_NO_HINTING;

    if(FT_Load_Glyph(font->face, glyph_index, load_flags) ||
       FT_Render_Glyph(font->face->glyph, FT_RENDER_MODE_NORMAL))
    {
        /* A glyph FreeType refuses renders as nothing rather than crashing the host. */
        g->valid = true;
        return g;
    }

    FT_GlyphSlot slot = font->face->glyph;
    FT_Bitmap   *bm   = &slot->bitmap;

    g->advance = (int)((slot->advance.x + 32) >> 6);
    g->w       = (int)bm->width;
    g->h       = (int)bm->rows;
    g->xoff    = slot->bitmap_left;
    g->yoff    = -slot->bitmap_top;  /* bitmap_top is above the baseline, y grows down here */

    if(g->w > 0 && g->h > 0 && bm->buffer && bm->pixel_mode == FT_PIXEL_MODE_GRAY)
    {
        g->bitmap = malloc((size_t)(g->w * g->h));

        if(g->bitmap)
            /* FT_RENDER_MODE_NORMAL always gives 256 grays; copy the rows honoring the pitch,
             *  which may be padded or negative (bottom-up). */
            for(int row = 0; row < g->h; row++)
            {
                const uint8_t *src;

                if(bm->pitch >= 0)
                    src = bm->buffer + (size_t)row * (size_t)bm->pitch;
                else
                    src = bm->buffer + (size_t)(g->h - 1 - row) * (size_t)(-bm->pitch);

                memcpy(g->bitmap + (size_t)row * (size_t)g->w, src, (size_t)g->w);
            }
    }
    else
        g->bitmap = NULL;

    g->valid = true;
    return g;
}

sap_ttf_font *sap_ttf_init(const unsigned char *ttf_data, size_t ttf_size, float em_pixels)
{
    if(!ttf_data || ttf_size == 0 || em_pixels <= 0) return NULL;

    /* Refuse a corrupt font, and any font that is not a TrueType glyf font (CFF OpenType is
     *  refused, D269), before FreeType reads its tables. */
    if(!sap_ttf_check(ttf_data, ttf_size)) return NULL;

    if(!ft_ready()) return NULL;

    sap_ttf_font *font = calloc(1, sizeof(sap_ttf_font));

    if(!font) return NULL;

    font->data = ttf_data;

    if(FT_New_Memory_Face(ft_library, ttf_data, (FT_Long)ttf_size, 0, &font->face))
    {
        free(font);
        return NULL;
    }

    /* The size is the em's pixel size, the way OS point sizes work (8pt at 72dpi is an 8-pixel
     *  em), not the ascent-plus-descent height: at small sizes the latter renders far smaller
     *  than the same nominal size everywhere else (D269). */
    if(FT_Set_Char_Size(font->face, 0, (FT_F26Dot6)(em_pixels * 64.0f + 0.5f), 72, 72))
    {
        FT_Done_Face(font->face);
        free(font);
        return NULL;
    }

    FT_Size_Metrics *m = &font->face->size->metrics;

    /* Nearest-pixel rounding for both signs: truncating (int)(x + 0.5f) would turn a descent of
     *  exactly -1 pixel into 0 and disagree with the line height FreeType reports. */
    font->ascent   = (int)lroundf(m->ascender / 64.0f);
    font->descent  = (int)lroundf(m->descender / 64.0f);
    font->line_gap = (int)lroundf(m->height / 64.0f) - (font->ascent - font->descent);
    font->scale    = em_pixels / (float)font->face->units_per_EM;
    font->em_pixels = em_pixels;
    font->hinting  = true;

    /* GPOS kerning, when the font carries any (D269). */
    size_t gpos_off, gpos_len;
    if(find_table(ttf_data, ttf_size, face0_offset(ttf_data, ttf_size), "GPOS", &gpos_off, &gpos_len))
        font->gpos = sap_gpos_parse(ttf_data + gpos_off, gpos_len);

    return font;
}

void sap_ttf_free(sap_ttf_font *font)
{
    if(!font) return;

    for(int i = 0; i < TTF_CACHE_SIZE; i++)
        free(font->cache[i].bitmap);

    free(font->scratch.bitmap);
    sap_gpos_free(font->gpos);
    FT_Done_Face(font->face);
    free(font);
}

void sap_ttf_set_hinting(sap_ttf_font *font, bool on)
{
    if(!font || font->hinting == on) return;

    font->hinting = on;

    /* The cached glyphs keep the rasterization they were drawn with, so drop them: every glyph
     *  rasterizes under the new setting from now on. */
    for(int i = 0; i < TTF_CACHE_SIZE; i++)
    {
        free(font->cache[i].bitmap);
        memset(&font->cache[i], 0, sizeof(font->cache[i]));
    }

    free(font->scratch.bitmap);
    memset(&font->scratch, 0, sizeof(font->scratch));
}

int sap_ttf_line_height(const sap_ttf_font *font)
{
    if(!font) return 0;

    return font->ascent - font->descent + font->line_gap;
}

int sap_font_underline_row(const sap_font *font)
{
    if(!font) return 0;

    /* ViewMAX 2 draws the mnemonic underline a clear row below the letters' bottom (D427): one row under
     *  the baseline, which for a TrueType font is its ascent plus one and for a bitmap font the row below
     *  its cell. */
    if(font->kind == SAP_FONT_TRUETYPE && font->ttf)
        return font->ttf->ascent + 1;

    return font->height;
}

int sap_ttf_draw_text(sap_ttf_font *font, sap_surface *s, int x, int y, const char *text, size_t length,
                      sap_colour foreground, sap_colour background)
{
    return sap_ttf_draw_text_ex(font, s, x, y, text, length, foreground, background, NULL);
}

int sap_ttf_draw_text_ex(sap_ttf_font *font, sap_surface *s, int x, int y, const char *text, size_t length,
                         sap_colour foreground, sap_colour background, const sap_text_attr *attr)
{
    if(!font || !s || !text || length == 0) return x;

    unsigned effects   = attr ? attr->effects : 0;
    unsigned rotation  = attr ? (attr->rotation & 3u) : 0u;
    unsigned alignment = attr ? (attr->alignment & 3u) : 0u;
    int      box_width = attr ? attr->box_width : 0;
    unsigned encoding  = attr ? attr->encoding : 0;
    uint16_t codepage  = attr ? attr->codepage : 0;
    int      bold      = (effects & SAP_TEXT_BOLD) ? 1 : 0;
    bool transparent = background.a == 0;
    size_t pos = 0;
    uint16_t prev = 0;
    bool have_prev = false;
    int  x_start = x;

    /* A boxed or rotated block: the ink is measured first, laid out in its box, and drawn through
     *  the rotation's map, which is the identity without a rotation (D269). */
    text_xform  xf  = {x, y, 0, 0, rotation};
    text_layout lay = {0, 0, 0};
    int         gap = 0, drawn = 0, chars = 0;

    if(rotation || box_width > 0)
    {
        int ink_w = 0, h = 0;

        /* The ink's natural extent: the measure with the rotation, the alignment and the box masked
         *  out, but the encoding kept, or the measure would count the bytes another encoding draws
         *  (D269). */
        sap_text_attr natural = {effects, 0, 0, 0, encoding, codepage};
        sap_ttf_measure_ex(font, text, length, &ink_w, &h, &natural);

        /* The drawn characters, for the justify's gaps. */
        for(size_t p = 0; p < length;)
        {
            size_t consumed;
            text_next_codepoint(text, length, p, encoding, codepage, &consumed);

            if(consumed == 0) break;
            p += consumed;
            chars++;
        }

        lay  = text_layout_compute(alignment, box_width, ink_w, chars);
        xf.a = box_width > 0 ? box_width : ink_w;
        xf.h = h;
        x   += lay.offset;  /* the pen starts where the layout puts the ink */
    }

    while(pos < length)
    {
        size_t consumed;
        uint32_t cp = text_next_codepoint(text, length, pos, encoding, codepage, &consumed);

        if(consumed == 0) break;
        pos += consumed;

        const ttf_glyph *g = get_glyph(font, cp);

        /* GPOS kerning: the pair's x advance adjustment moves the pen before this glyph (D269). */
        if(have_prev && font->gpos)
        {
            int k = sap_gpos_kern(font->gpos, prev, g->index);
            if(k != 0) x += (int)floorf((float)k * font->scale + 0.5f);
        }

        if(g->bitmap && g->w > 0 && g->h > 0)
        {
            int base_y = y + font->ascent;

            for(int row = 0; row < g->h; row++)
                for(int col = 0; col < g->w; col++)
                {
                    uint8_t alpha = g->bitmap[row * g->w + col];
                    int     px = x + g->xoff + col, py = base_y + g->yoff + row;

                    if(alpha == 0) continue;  /* uncovered pixels leave what is there */

                    /* The effects style the ink (D269). */
                    if(!effect_plots(effects, col, row,
                                     glyph_bit(g, col, row - 1), glyph_bit(g, col, row + 1),
                                     glyph_bit(g, col - 1, row), glyph_bit(g, col + 1, row)))
                        continue;

                    sap_colour c;

                    if(transparent)
                        /* Grey edges over what is there: the foreground at the glyph's coverage,
                         *  which the surface's replace mode blends in. */
                        c = (sap_colour){foreground.r, foreground.g, foreground.b,
                                         (uint8_t)((unsigned)foreground.a * alpha / 255)};
                    else
                    {
                        /* Grey edges between the foreground and the background, by the coverage. */
                        unsigned a = alpha, inv = 255 - alpha;

                        c = (sap_colour){(uint8_t)((foreground.r * a + background.r * inv) / 255),
                                         (uint8_t)((foreground.g * a + background.g * inv) / 255),
                                         (uint8_t)((foreground.b * a + background.b * inv) / 255),
                                         (uint8_t)((foreground.a * a + background.a * inv) / 255)};
                    }

                    /* Italic slants the line as a whole: each row shifts by its height in the line, from the
                     * line's bottom, so every glyph leans alike and the baseline stays where it is. */
                    int ux = px + effect_dx(effects, font->ascent + g->yoff + row, font->ascent - font->descent),
                        uy = py;
                    int sx = ux, sy = uy;

                    if(rotation) text_map(&xf, ux - x_start, uy - y, &sx, &sy);

                    sap_draw_pixel(s, sx, sy, c);

                    if(effects & SAP_TEXT_BOLD)
                    {
                        int bsx = ux + 1, bsy = uy;

                        if(rotation) text_map(&xf, ux + 1 - x_start, uy - y, &bsx, &bsy);

                        sap_draw_pixel(s, bsx, bsy, c);
                    }
                }
        }

        x += g->advance + bold;
        drawn++;

        if(drawn < chars) x += text_justify_share(&lay, gap++);

        prev = g->index;
        have_prev = true;
    }

    /* The underline: a line under the text, in the ink's colour; it spans the text's advance and
     *  turns with the block (D269). */
    if(effects & SAP_TEXT_UNDERLINED)
    {
        int u = x - x_start - lay.offset;

        if(u > 0)
        {
            if(!rotation)
                sap_draw_hline(s, x_start + lay.offset, y + font->ascent - font->descent - 1, u, foreground);
            else
                switch(rotation)
                {
                    case SAP_TEXT_ROTATE_90:  sap_draw_vline(s, x_start, y + lay.offset, u, foreground);                 break;
                    case SAP_TEXT_ROTATE_180: sap_draw_hline(s, x_start + xf.a - lay.offset - u, y, u, foreground);       break;
                    case SAP_TEXT_ROTATE_270: sap_draw_vline(s, x_start + xf.h - 1, y + xf.a - lay.offset - u, u, foreground); break;
                    default: break;
                }
        }
    }

    return rotation ? x_start + ((rotation & 1u) ? xf.h : xf.a) : x;
}

void sap_ttf_measure(sap_ttf_font *font, const char *text, size_t length, int *w, int *height)
{
    sap_ttf_measure_ex(font, text, length, w, height, NULL);
}

void sap_ttf_measure_ex(sap_ttf_font *font, const char *text, size_t length, int *w, int *height,
                        const sap_text_attr *attr)
{
    if(!font)
    {
        if(w) *w = 0;
        if(height) *height = 0;
        return;
    }

    unsigned effects   = attr ? attr->effects : 0;
    unsigned rotation  = attr ? (attr->rotation & 3u) : 0u;
    int      box_width = attr ? attr->box_width : 0;
    unsigned encoding  = attr ? attr->encoding : 0;
    uint16_t codepage  = attr ? attr->codepage : 0;
    int      bold      = (effects & SAP_TEXT_BOLD) ? 1 : 0;

    int width = 0;
    size_t pos = 0;
    uint16_t prev = 0;
    bool have_prev = false;

    while(pos < length)
    {
        size_t consumed;
        uint32_t cp = text_next_codepoint(text, length, pos, encoding, codepage, &consumed);

        if(consumed == 0) break;
        pos += consumed;

        const ttf_glyph *g = get_glyph(font, cp);

        /* The same GPOS kerning the draw applies, so the measure matches it (D269). */
        if(have_prev && font->gpos)
        {
            int k = sap_gpos_kern(font->gpos, prev, g->index);
            if(k != 0) width += (int)floorf((float)k * font->scale + 0.5f);
        }

        width += g->advance + bold;
        prev = g->index;
        have_prev = true;
    }

    /* The italic's shear reaches past the last advance. */
    if(effects & SAP_TEXT_ITALIC) width += (font->ascent - font->descent - 1) / 4;

    /* A box makes the block the box (D269). */
    if(box_width > 0) width = box_width;

    /* A quarter turn swaps the block's width and height (D269). */
    int h = font->ascent - font->descent;

    if(rotation & 1u)
    {
        if(w) *w = h;
        if(height) *height = width;
    }
    else
    {
        if(w) *w = width;
        if(height) *height = h;
    }
}
