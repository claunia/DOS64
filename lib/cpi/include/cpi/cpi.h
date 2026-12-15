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
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file cpi.h
 * @brief Reading code page fonts from CPI files.
 *
 * CPI (code page information) files hold the screen fonts DISPLAY.SYS and MODE load for each code page. The MS-DOS
 * FONT format and the Windows NT FONT.NT variant are supported; DR-DOS's compressed DRFONT format is not. Every
 * offset read from the file is checked, so a malformed file yields an error instead of a fault.
 */

#ifndef DOS64_CPI_CPI_H
#define DOS64_CPI_CPI_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum
    {
        CPI_OK = 0,
        CPI_TRUNCATED,    ///< An offset or size points outside the file.
        CPI_NOT_CPI,      ///< No FONT signature.
        CPI_UNSUPPORTED,  ///< A CPI variant that cannot be read, such as DRFONT.
        CPI_NOT_FOUND     ///< No screen font for that code page and height.
    } cpi_status;

    /** A screen font inside a CPI file. The glyphs point into the file, which must stay in memory. */
    typedef struct
    {
        uint16_t       codepage;
        uint8_t        width;            ///< Pixels per row; 8 for every font in practice.
        uint8_t        height;           ///< Rows per glyph.
        uint16_t       count;            ///< Number of glyphs, normally 256.
        uint32_t       bytes_per_glyph;  ///< height * ((width + 7) / 8)
        const uint8_t *glyphs;           ///< count glyphs, top row first, most significant bit leftmost.
    } cpi_font;

    /** Returns a short English description of @p status. */
    const char *cpi_status_text(cpi_status status);

    /** Finds the screen font of @p codepage that is @p height rows tall. */
    cpi_status cpi_find_font(const void *file, size_t size, uint16_t codepage, uint8_t height, cpi_font *font);

    /**
     * Lists the code pages with screen fonts, in file order. At most @p max are stored; @p count receives how many
     * there are in total.
     */
    cpi_status cpi_list_codepages(const void *file, size_t size, uint16_t *codepages, uint32_t max, uint32_t *count);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_CPI_CPI_H