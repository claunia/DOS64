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
 * @file bitmap_font.c
 * @brief The loader of Sapphire bitmap font files (.SBF, D269): a proportional bitmap font read from a
 * file of its own at run time, never built into Sapphire or a program.
 *
 * The file is validated in full before any field is taken from it, so a corrupt or truncated font is
 * refused instead of crashing the drawer. The font points into the caller's bytes; nothing is copied.
 */

#include "sap_font.h"

#include <string.h>

#define SBF_MAGIC   "SBF1"
#define SBF_VERSION 1

_Static_assert(sizeof(sap_sbf_header) == 32, "the .SBF header is 32 bytes");

/** Reads a little-endian 16-bit word from @p p, whatever its alignment. */
static uint16_t read_u16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

/** Reads a little-endian 32-bit word from @p p, whatever its alignment. */
static uint32_t read_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

bool sap_bitmap_font_load(sap_bitmap_font *font, const void *data, size_t size)
{
    if(!font || !data || size < sizeof(sap_sbf_header)) return false;

    const uint8_t *bytes = data;

    if(memcmp(bytes, SBF_MAGIC, 4) != 0) return false;

    uint16_t version = read_u16(bytes + 4);
    uint16_t flags   = read_u16(bytes + 6);
    uint16_t first   = read_u16(bytes + 8);
    uint16_t last    = read_u16(bytes + 10);
    uint16_t height  = read_u16(bytes + 12);
    uint16_t baseline = read_u16(bytes + 14);
    uint16_t max_width = read_u16(bytes + 20);
    uint16_t stride  = read_u16(bytes + 22);
    uint16_t name_len = read_u16(bytes + 24);
    uint16_t reserved = read_u16(bytes + 26);
    uint32_t atlas_size = read_u32(bytes + 28);

    if(version != SBF_VERSION || flags != 0 || reserved != 0) return false;
    if(first > last || last > 255) return false;
    if(height == 0 || stride == 0) return false;
    if(baseline > height) return false;
    if(name_len == 0) return false;

    size_t nchars = (size_t)(last - first + 1);

    /* The tables must fit the data, and the atlas must be exactly stride * height bytes. */
    if((uint64_t)stride * height != atlas_size) return false;

    uint64_t need = sizeof(sap_sbf_header) + nchars + name_len + (uint64_t)atlas_size;

    if(need > size) return false;

    const uint8_t *widths = bytes + sizeof(sap_sbf_header);
    const uint8_t *name   = widths + nchars;
    const uint8_t *atlas  = name + name_len;

    if(name[name_len - 1] != 0) return false;

    /* The widths must fit the atlas and max_width must be their maximum. */
    uint32_t columns = 0, widest = 0;

    for(size_t i = 0; i < nchars; i++)
    {
        columns += widths[i];
        if(widths[i] > widest) widest = widths[i];
    }

    if(columns > (uint32_t)stride * 8) return false;
    if(widest != max_width) return false;

    sap_bitmap_font loaded = {
        .height   = height,
        .glyphs   = atlas,
        .first    = first,
        .last     = last,
        .widths   = widths,
        .stride   = stride,
        .baseline = baseline,
    };

    *font = loaded;
    return true;
}
