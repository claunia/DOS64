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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file sap_ttf.h
 * @brief TrueType font rendering for Sapphire, using stb_truetype (D269).
 *
 * The default system font is Atascii Basic, an 8x8 monospace pixel font based on the
 * Atari ST charset (GEM's origin platform), licensed under SIL OFL 1.1, read from
 * C:\\DOS64\\SAPPHIRE\\ATASCIIC.TTF at run time. Glyphs are rasterized on demand at the
 * requested pixel size and cached; the surface's scale handles display scaling.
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

    /** Initializes a TrueType font from @p ttf_data, rasterizing glyphs at @p pixel_height pixels.
     *  Returns NULL when the data is not a valid font or without memory. */
    sap_ttf_font *sap_ttf_init(const unsigned char *ttf_data, size_t ttf_size, float pixel_height);

    /** Frees the font and its glyph cache. */
    void sap_ttf_free(sap_ttf_font *font);

    /** The font's line height in Sapphire pixels: ascent minus descent plus the line gap. */
    int sap_ttf_line_height(const sap_ttf_font *font);

    /** Draws @p length bytes of UTF-8 @p text from @p x, @p y (its top) on @p s.
     *  Returns the x after the last character. */
    int sap_ttf_draw_text(sap_ttf_font *font, sap_surface *s, int x, int y, const char *text, size_t length,
                          sap_colour foreground, sap_colour background);

    /** Measures @p length bytes of UTF-8 @p text: its width and height in Sapphire pixels. */
    void sap_ttf_measure(sap_ttf_font *font, const char *text, size_t length, int *w, int *height);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SAPPHIRE_SAP_TTF_H
