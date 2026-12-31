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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file fonts.h
 * @brief The fonts a program holds in the host (D463): the cells it uploaded and the font files it had loaded,
 *        bitmap (.SBF, D269) or TrueType, and a text rasterized into a buffer of the program's. Pure, so the
 *        host unit tests can check it; reading the file is the host's.
 */

#ifndef SAPPHIRE_HOST_FONTS_H
#define SAPPHIRE_HOST_FONTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "host.h"
#include "sap_draw.h"
#include "sap_font.h"
#include "sap_ttf.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** A font of a program; the handle the program has is the address of @c font, its first member. */
    typedef struct host_font
    {
        sap_font         font;    ///< The handle: what the library's text functions take.
        sap_bitmap_font  bitmap;  ///< A bitmap font: fixed cells in @c data, or a .SBF file's tables in it.
        sap_ttf_font    *ttf;     ///< A TrueType font, rasterizing from @c data; NULL for a bitmap font.
        uint8_t         *data;    ///< The uploaded cells or the file's bytes, which the font owns.
        struct host_font *next;   ///< The program's list of them, which the host keeps.
    } host_font;

    /** The smallest and the largest em size a TrueType font is loaded at, in Sapphire pixels. */
    #define HOST_FONT_EM_MIN 4
    #define HOST_FONT_EM_MAX 512

    /** The largest font file loaded, in bytes. */
    #define HOST_FONT_FILE_MAX (32u * 1024u * 1024u)

    /** Makes a font of fixed cells, copying @p glyphs: 256 characters 8 pixels wide, @p height bytes each, a row
     *  a byte, its left pixel bit 7. Returns NULL without memory, without glyphs, or for a height that is not
     *  one, 1 to 64. */
    host_font *host_font_cells(int height, const uint8_t *glyphs);

    /** Makes a font of a file's bytes, @p data of @p size from malloc(), which the font takes over and frees,
     *  also when it returns NULL. A Sapphire bitmap font file (.SBF) has the size of its file and @p em is
     *  not looked at; anything else is taken for a TrueType or OpenType font, rasterized at an em of @p em
     *  Sapphire pixels, brought into HOST_FONT_EM_MIN to HOST_FONT_EM_MAX, or of @p default_em when @p em is
     *  0 or less. Returns NULL when the data is neither, or without memory. */
    host_font *host_font_from_file(uint8_t *data, size_t size, int em, float default_em);

    /** Frees a font and what it holds. */
    void host_font_destroy(host_font *f);

    /** Where the font file @p path is, in @p out: @p path itself when it names a directory or a drive, and
     *  @p sapphire_dir\FONTS\@p path for a bare file name, as every font of Sapphire's is found (D444).
     *  Returns false, with @p out empty, without a path or when the result does not fit. */
    bool host_font_path(const char *sapphire_dir, const char *path, char *out, size_t size);

    /** Rasterizes @p length bytes of @p text in @p font with @p attr's attributes (NULL: none) into
     *  @p coverage, @p width by @p height bytes, a byte a pixel in rows from the top: 0 where there is no ink
     *  to 255 where a pixel is all ink, the text's top left corner at the buffer's. What does not fit is cut
     *  off. The pixels are Sapphire's, whatever the display's scale. Returns false, with the buffer untouched,
     *  without memory or for a size that is not one. */
    bool host_text_render(const sap_font *font, const char *text, size_t length, const sap_text_attr *attr,
                          uint8_t *coverage, int width, int height);

    /** Reads the family and the style a TrueType or OpenType font of @p size bytes gives itself, from its 'name'
     *  table (D525), into @p family and @p style as UTF-8, zero-terminated and cut to their sizes: the typographic
     *  names where the font has them, else the family and subfamily. The style is "Regular" when it has none.
     *  Returns false, with the family empty, when the font names no family or its table cannot be read. */
    bool host_font_names(const uint8_t *data, size_t size, char *family, size_t family_size, char *style,
                         size_t style_size);

    /** Reads the whole of the file @p path into memory from malloc(), its size in @p size. Returns NULL when it
     *  cannot be read, is empty, or is larger than @p most. */
    uint8_t *host_font_read(const char *path, size_t most, size_t *size);

    /** Whether the file name @p name is a font's: its extension is .TTF or .OTF, in either case. */
    bool host_font_is_file(const char *name);

    /** Describes the font file @p file, of @p data and @p size bytes, in @p out (D525): its family and style from
     *  host_font_names(), the family being the file's name without its extension when the font names none, the
     *  style "Regular" when it has none. Returns false, with @p out untouched, when the bytes are not a font the
     *  renderer accepts (sap_ttf_check()). */
    bool host_font_describe(const uint8_t *data, size_t size, const char *file, host_font_info *out);

#ifdef __cplusplus
}
#endif

#endif  // SAPPHIRE_HOST_FONTS_H