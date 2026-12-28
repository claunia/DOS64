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
 * @file gemfonts.h
 * @brief gemfonts: converts GEM's bitmap fonts (GDOS .VGA files and PSF system fonts) to Sapphire's
 * bitmap font format (.SBF, D269).
 *
 * The parsers fill a gem_font in memory — the character range, the metrics, the per-character advance
 * widths and the atlas with the glyphs packed left to right in character order — and the writer
 * serializes it as an .SBF file. Everything is validated on the way in: a corrupt font is refused,
 * not crashing the converter.
 */

#ifndef DOS64_GEMFONTS_H
#define DOS64_GEMFONTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** A bitmap font in memory, whichever its source format: the glyphs packed in an atlas in character
 *  order, each character advancing the pen by its width. */
typedef struct
{
    char     name[64];     ///< The face name, NUL-terminated.
    uint16_t first;        ///< The first character code.
    uint16_t last;         ///< The last character code.
    uint16_t cell_height;  ///< The cell height in pixels, the line height.
    uint16_t baseline;     ///< The baseline row within the cell.
    uint16_t ascent;       ///< Pixels above the baseline.
    uint16_t descent;      ///< Pixels below the baseline.
    uint8_t  widths[256];  ///< The advance width in pixels of each character code.
    bool     present[256]; ///< Whether each character code has a glyph.
    uint16_t stride;       ///< The atlas's bytes per row.
    uint8_t *atlas;        ///< The atlas: stride * cell_height bytes, 1bpp, a row's left pixel bit 7.
} gem_font;

/** Parses a PC GEM GDOS bitmap font file (.VGA and the other devices) from @p data, merging the
 *  sections of a multi-section file into one font. Returns false when the data is not a valid font. */
bool gdos_load(const uint8_t *data, size_t size, gem_font *out);

/** Parses a Linux PSF1 console font (GEM's system fonts in the OpenGEM release) from @p data, taking
 *  the face name from @p name. Returns false when the data is not a valid PSF1 font. */
bool psf_load(const uint8_t *data, size_t size, const char *name, gem_font *out);

/** Serializes @p font as an .SBF file into a freshly allocated buffer, returned in @p out with its
 *  size in @p out_size (the caller frees it). Returns false when the font cannot be represented. */
bool sbf_serialize(const gem_font *font, uint8_t **out, size_t *out_size);

/** Makes @p font twice its size: each pixel a block of two by two, the widths and the metrics doubled, as
 *  GEM's VDI doubled a bitmap font for a point size it had no file for (D464). Returns false, with the font
 *  as it was, when twice the size does not fit an .SBF file (a character wider than 127 pixels) or without
 *  memory. */
bool gem_font_double(gem_font *font);

/** Frees the atlas of a gem_font filled by a parser. */
void gem_font_free(gem_font *font);

#endif /* DOS64_GEMFONTS_H */
