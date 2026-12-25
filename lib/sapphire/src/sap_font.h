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
 * @file sap_font.h
 * @brief Sapphire's fonts: a bitmap font of fixed cells or a TrueType font rasterized live (D269).
 *
 * Everything that draws or measures text takes a sap_font, so the same code serves the BIOS bitmap font,
 * a program's uploaded bitmap font and the system's TrueType font. The struct is standalone: sap_draw.h
 * includes it, and sap_ttf.h includes sap_draw.h, so nothing here may include either.
 */

#ifndef DOS64_SAPPHIRE_SAP_FONT_H
#define DOS64_SAPPHIRE_SAP_FONT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** A font of 8-pixel wide characters, 256 of them, each @c height bytes, a row a byte, its left pixel bit 7. */
    typedef struct
    {
        int            height;
        const uint8_t *glyphs;
    } sap_bitmap_font;

    /** Which kind of font a sap_font wraps. */
    typedef enum
    {
        SAP_FONT_BITMAP,    ///< A sap_bitmap_font of fixed 8-pixel wide cells.
        SAP_FONT_TRUETYPE   ///< A sap_ttf_font rasterized live with stb_truetype.
    } sap_font_kind;

    /** A font, whichever its kind: the line height and the font itself. */
    typedef struct
    {
        sap_font_kind        kind;
        int                  height;  ///< The line height in Sapphire pixels.
        const sap_bitmap_font *bitmap; ///< When kind is SAP_FONT_BITMAP.
        struct sap_ttf_font  *ttf;    ///< When kind is SAP_FONT_TRUETYPE.
    } sap_font;

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SAPPHIRE_SAP_FONT_H
