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
 * @file scale.c
 * @brief gemfonts: a font at twice its size, each pixel a block of two by two, as GEM's VDI doubled a
 * bitmap font to give a point size it had no file for (D464).
 */

#include "gemfonts.h"

#include <stdlib.h>
#include <string.h>

bool gem_font_double(gem_font *font)
{
    if(!font || !font->atlas || font->cell_height == 0 || font->stride == 0) return false;

    /* Twice the size has to fit the .SBF file's fields: a byte a width, 16 bits the rest. */
    for(int c = 0; c < 256; c++)
        if(font->widths[c] > 127) return false;

    if(font->cell_height > 0x7FFF || font->stride > 0x7FFF || font->baseline > 0x7FFF || font->ascent > 0x7FFF ||
       font->descent > 0x7FFF)
        return false;

    uint16_t stride = (uint16_t)(font->stride * 2);
    uint16_t height = (uint16_t)(font->cell_height * 2);
    uint8_t *atlas  = calloc((size_t)stride * height, 1);

    if(!atlas) return false;

    /* Each pixel becomes two across, and each row is written twice. */
    for(uint32_t row = 0; row < font->cell_height; row++)
    {
        const uint8_t *src = font->atlas + (size_t)row * font->stride;
        uint8_t       *dst = atlas + (size_t)row * 2 * stride;

        for(uint32_t col = 0; col < (uint32_t)font->stride * 8; col++)
            if(src[col >> 3] & (0x80 >> (col & 7)))
            {
                uint32_t at = col * 2;

                dst[at >> 3]       |= (uint8_t)(0x80 >> (at & 7));
                dst[(at + 1) >> 3] |= (uint8_t)(0x80 >> ((at + 1) & 7));
            }

        memcpy(dst + stride, dst, stride);
    }

    for(int c = 0; c < 256; c++) font->widths[c] = (uint8_t)(font->widths[c] * 2);

    free(font->atlas);

    font->atlas       = atlas;
    font->stride      = stride;
    font->cell_height = height;
    font->baseline    = (uint16_t)(font->baseline * 2);
    font->ascent      = (uint16_t)(font->ascent * 2);
    font->descent     = (uint16_t)(font->descent * 2);

    return true;
}