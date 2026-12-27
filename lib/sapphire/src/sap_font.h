// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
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

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** A bitmap font: fixed 8-pixel wide cells of 256 characters, or a proportional font whose cells are packed
     *  in an atlas. Fixed cells are @c height bytes a character, a row a byte, its left pixel bit 7. A
     *  proportional font's atlas is @c stride bytes a row of @c height rows, its glyphs packed left to right
     *  in character order by their @c widths, a row's left pixel bit 7; character @c c starts at bit column
     *  the sum of the widths of the characters before it and advances the pen by its own width. */
    typedef struct
    {
        int            height;   ///< The cell height in pixels, the line height.
        const uint8_t *glyphs;   ///< The fixed cells, or the proportional atlas.
        int            first;    ///< Proportional: the first character code.
        int            last;     ///< Proportional: the last character code.
        const uint8_t *widths;   ///< Proportional: last-first+1 advance widths in pixels; NULL for fixed cells.
        int            stride;   ///< Proportional: the atlas's bytes per row.
        int            baseline; ///< Proportional: the baseline row within the cell.
    } sap_bitmap_font;

    /** Which kind of font a sap_font wraps. */
    typedef enum
    {
        SAP_FONT_BITMAP,    ///< A sap_bitmap_font of fixed 8-pixel wide cells.
        SAP_FONT_TRUETYPE   ///< A sap_ttf_font rasterized live with FreeType.
    } sap_font_kind;

    /** A font, whichever its kind: the line height and the font itself. */
    typedef struct
    {
        sap_font_kind        kind;
        int                  height;  ///< The line height in Sapphire pixels.
        const sap_bitmap_font *bitmap; ///< When kind is SAP_FONT_BITMAP.
        struct sap_ttf_font  *ttf;    ///< When kind is SAP_FONT_TRUETYPE.
    } sap_font;

    /** The text effects (D269), as GEM's vst_effects gave them: a bitmask for sap_text_attr. They style
     *  the ink pixels; the background is plotted as it is. */
    #define SAP_TEXT_BOLD       0x01u  ///< Thickened: every ink pixel is also plotted one to the right.
    #define SAP_TEXT_LIGHT      0x02u  ///< Thinned: only every other ink pixel is plotted.
    #define SAP_TEXT_ITALIC     0x04u  ///< Slanted: the upper rows shift right.
    #define SAP_TEXT_UNDERLINED 0x08u  ///< A line under the text.
    #define SAP_TEXT_OUTLINED   0x10u  ///< Hollow: only the ink's edge pixels are plotted.

    /** The right-angle rotations (D269), as GEM's vst_rotation gave them in tenths of degrees: quarter
     *  turns clockwise, for sap_text_attr's rotation. The text block turns about its top-left corner,
     *  which stays where the caller put it. */
    #define SAP_TEXT_ROTATE_0   0u  ///< No rotation.
    #define SAP_TEXT_ROTATE_90  1u  ///< A quarter turn clockwise: the text reads top to bottom.
    #define SAP_TEXT_ROTATE_180 2u  ///< Half a turn: the text reads right to left, upside down.
    #define SAP_TEXT_ROTATE_270 3u  ///< Three quarter turns clockwise: the text reads bottom to top.

    /** The text alignments (D269), for sap_text_attr's alignment within its box. */
    #define SAP_TEXT_ALIGN_LEFT   0u  ///< The text starts at the box's left edge.
    #define SAP_TEXT_ALIGN_CENTER 1u  ///< The text centres in the box.
    #define SAP_TEXT_ALIGN_RIGHT  2u  ///< The text ends at the box's right edge.
    #define SAP_TEXT_JUSTIFY      3u  ///< The text spreads its characters so it fills the box.

    /** The text encodings (D269), for sap_text_attr's encoding. */
    #define SAP_TEXT_ENCODING_DEFAULT   0u  ///< Each path's own: a bitmap font's bytes are code-page codes, a TrueType font's text is UTF-8.
    #define SAP_TEXT_ENCODING_CODEPAGE  1u  ///< The bytes are codes of the attr's code page.
    #define SAP_TEXT_ENCODING_UTF8      2u  ///< The text is UTF-8.

    /** Attributes for the _ex text calls (D269). NULL means the defaults: no effects, no rotation, no box,
     *  each path's own encoding. A box (box_width above zero) makes the text block the box: the measure
     *  calls return the box's extent, and the draw calls lay the ink out in it per the alignment — left,
     *  centred, right, or justified, which spreads the characters so the text fills the box. A rotation
     *  turns the block about its top-left corner, which stays where the caller put it; a quarter turn
     *  swaps the block's width and height. A text wider than its box sticks out of it. The encoding says
     *  what the text's bytes are: code-page codes, converted through the attr's code page where a path
     *  needs Unicode, or UTF-8. */
    typedef struct
    {
        unsigned effects;    ///< A bitmask of SAP_TEXT_*.
        unsigned rotation;   ///< A SAP_TEXT_ROTATE_* value: quarter turns clockwise.
        unsigned alignment;  ///< A SAP_TEXT_ALIGN_* value; needs box_width to take effect.
        int      box_width;  ///< The box to align within, in Sapphire pixels; 0: no box.
        unsigned encoding;   ///< A SAP_TEXT_ENCODING_* value.
        uint16_t codepage;   ///< The code page for the encoding; 0: 437, the system's default.
    } sap_text_attr;

    /** The header of a Sapphire bitmap font file (.SBF, D269), little-endian and 32 bytes, followed by the
     *  advance widths (last-first+1 bytes), the face name (name_len bytes, NUL-terminated) and the atlas
     *  (atlas_size bytes, atlas_stride bytes a row of cell_height rows, glyphs packed by their widths). */    typedef struct
    {
        uint8_t  magic[4];     ///< "SBF1".
        uint16_t version;      ///< 1.
        uint16_t flags;        ///< 0.
        uint16_t first;        ///< The first character code.
        uint16_t last;         ///< The last character code.
        uint16_t cell_height;  ///< The cell height in pixels, the line height.
        uint16_t baseline;     ///< The baseline row within the cell.
        uint16_t ascent;       ///< Pixels above the baseline.
        uint16_t descent;      ///< Pixels below the baseline.
        uint16_t max_width;    ///< The widest advance in pixels.
        uint16_t atlas_stride; ///< The atlas's bytes per row.
        uint16_t name_len;     ///< The face name's length in bytes, the NUL included.
        uint16_t reserved;     ///< 0.
        uint32_t atlas_size;   ///< The atlas's size in bytes: atlas_stride * cell_height.
    } sap_sbf_header;

    /** Loads a Sapphire bitmap font file from @p data, pointing @p font into it; the caller keeps the bytes
     *  alive while the font is used. Returns false, leaving @p font untouched, when the data is not a valid
     *  file: a bad magic or version, truncated or inconsistent tables, character codes outside a byte. */
    bool sap_bitmap_font_load(sap_bitmap_font *font, const void *data, size_t size);

    /** The row within a line of text, relative to the text's top, where an underline goes: the line's last
     *  ink row, below the baseline, so the underline never crosses the letters (D269). The same row the
     *  SAP_TEXT_UNDERLINED effect draws at: a TrueType font's ascent minus descent minus one, a bitmap
     *  font's last cell row. */
    int sap_font_underline_row(const sap_font *font);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SAPPHIRE_SAP_FONT_H
