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
 * @file sbf.c
 * @brief The writer of Sapphire's bitmap font format (.SBF, D269): a 32-byte little-endian header,
 * the advance widths, the face name and the atlas, read at run time by sap_bitmap_font_load().
 */

#include "gemfonts.h"

#include <stdlib.h>
#include <string.h>

#define SBF_HEADER_SIZE 32

static void wr16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)(v >> 8);
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)(v >> 24);
}

bool sbf_serialize(const gem_font *font, uint8_t **out, size_t *out_size)
{
    if(!font || !out || !out_size || !font->atlas) return false;
    if(font->first > font->last || font->last > 255) return false;
    if(font->cell_height == 0 || font->stride == 0) return false;
    if(font->baseline > font->cell_height) return false;

    size_t nchars = (size_t)(font->last - font->first + 1);
    size_t name_len = strlen(font->name) + 1;

    if(name_len > 0xFFFF) return false;

    /* The widths must fit the atlas, as the loader checks. */
    uint32_t columns = 0, widest = 0;

    for(size_t i = 0; i < nchars; i++)
    {
        uint8_t w = font->widths[font->first + i];
        columns += w;
        if(w > widest) widest = w;
    }

    if(columns > (uint32_t)font->stride * 8) return false;

    size_t atlas_size = (size_t)font->stride * font->cell_height;
    size_t total      = SBF_HEADER_SIZE + nchars + name_len + atlas_size;

    uint8_t *buf = malloc(total);

    if(!buf) return false;

    memset(buf, 0, SBF_HEADER_SIZE);
    memcpy(buf, "SBF1", 4);
    wr16(buf + 4, 1);                         /* version */
    wr16(buf + 6, 0);                         /* flags */
    wr16(buf + 8, font->first);
    wr16(buf + 10, font->last);
    wr16(buf + 12, font->cell_height);
    wr16(buf + 14, font->baseline);
    wr16(buf + 16, font->ascent);
    wr16(buf + 18, font->descent);
    wr16(buf + 20, (uint16_t)widest);         /* max_width */
    wr16(buf + 22, font->stride);
    wr16(buf + 24, (uint16_t)name_len);
    wr16(buf + 26, 0);                        /* reserved */
    wr32(buf + 28, (uint32_t)atlas_size);

    uint8_t *p = buf + SBF_HEADER_SIZE;

    for(size_t i = 0; i < nchars; i++) *p++ = font->widths[font->first + i];

    memcpy(p, font->name, name_len);
    p += name_len;

    memcpy(p, font->atlas, atlas_size);

    *out      = buf;
    *out_size = total;
    return true;
}
