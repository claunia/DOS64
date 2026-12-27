// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file sap_ttf.h
 * @brief TrueType font rendering for Sapphire, using FreeType (D269).
 *
 * The default system font is Atascii Basic, an 8x8 monospace pixel font based on the
 * Atari ST charset (GEM's origin platform), licensed under SIL OFL 1.1, read from
 * C:\\DOS64\\SAPPHIRE\\FONTS\\ATASCIIC.TTF at run time. Glyphs are rasterized on demand at the
 * requested em size and cached; FreeType runs the font's TrueType hinting bytecode so stems
 * snap to the pixel grid; the surface's scale handles display scaling.
 */

#ifndef DOS64_SAPPHIRE_SAP_TTF_H
#define DOS64_SAPPHIRE_SAP_TTF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "sap_draw.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** An opaque TrueType font with its glyph cache. */
    typedef struct sap_ttf_font sap_ttf_font;

    /** Checks a font's tables before FreeType reads them: the directory, and head, hhea, maxp, hmtx,
     *  loca and cmap consistent and inside the file. Returns false when @p data is not a structurally
     *  valid TrueType or OpenType font, so a corrupt font is refused instead of crashing the renderer.
     *  Fuzzed on the host with libFuzzer (tests/fuzz/fuzz_ttf.c). */
    bool sap_ttf_check(const unsigned char *data, size_t size);

    /** Initializes a TrueType font from @p ttf_data, rasterizing glyphs at @p em_pixels pixels of em
     *  size — the way OS point sizes work (8pt at 72dpi is an 8-pixel em), so the same nominal size
     *  renders the same size here as elsewhere. Returns NULL when the data is not a valid font or
     *  without memory. */
    sap_ttf_font *sap_ttf_init(const unsigned char *ttf_data, size_t ttf_size, float em_pixels);

    /** Frees the font and its glyph cache. */
    void sap_ttf_free(sap_ttf_font *font);

    /** Turns hinted glyph loading on or off; on by default, and what gives FreeType's crisp
     *  hinted stems (D269). The glyph cache is dropped, so every glyph rasterizes under the new
     *  setting from now on. */
    void sap_ttf_set_hinting(sap_ttf_font *font, bool on);

    /** The font's line height in Sapphire pixels: ascent minus descent plus the line gap. */
    int sap_ttf_line_height(const sap_ttf_font *font);

    /** Draws @p length bytes of UTF-8 @p text from @p x, @p y (its top) on @p s.
     *  Returns the x after the last character. */
    int sap_ttf_draw_text(sap_ttf_font *font, sap_surface *s, int x, int y, const char *text, size_t length,
                          sap_colour foreground, sap_colour background);

    /** Draws text with @p attr's effects, rotation and box (NULL: none); the pen's x after it, or, under
     *  a rotation, the x just past the rotated block's right edge (D269). */
    int sap_ttf_draw_text_ex(sap_ttf_font *font, sap_surface *s, int x, int y, const char *text, size_t length,
                             sap_colour foreground, sap_colour background, const sap_text_attr *attr);

    /** Measures @p length bytes of UTF-8 @p text: its width and height in Sapphire pixels. */
    void sap_ttf_measure(sap_ttf_font *font, const char *text, size_t length, int *w, int *height);

    /** Measures text with @p attr's effects, rotation and box (NULL: none): the block's extent — the
     *  ink's own, or the box's when @p attr has one, swapped by a quarter turn (D269). */
    void sap_ttf_measure_ex(sap_ttf_font *font, const char *text, size_t length, int *w, int *height,
                            const sap_text_attr *attr);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SAPPHIRE_SAP_TTF_H
