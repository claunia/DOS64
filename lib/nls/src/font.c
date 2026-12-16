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
 * @file font.c
 * @brief The console's glyphs for double-byte code pages, in DOS64's DBCSFONT.SYS.
 *
 * Freestanding: the kernel reads the file, and the unit tests check it.
 */

#include <nls/font.h>

#define HEADER_SIZE 16
#define ENTRY_SIZE  16
#define NARROW_SIZE (128 * 16)

static uint16_t read16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t read32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

bool nls_font_find(const void *file, size_t size, uint16_t codepage, nls_font *out)
{
    static const char magic[] = NLS_FONT_MAGIC;
    const uint8_t    *data    = file;

    if(!data || size < HEADER_SIZE || ((uintptr_t)data & 3)) return false;

    for(int i = 0; i < 8; i++)
        if(data[i] != (uint8_t)magic[i]) return false;

    unsigned count = read16(data + 10);

    if(read16(data + 8) != NLS_FONT_VERSION || read32(data + 12) > size ||
       HEADER_SIZE + (size_t)count * ENTRY_SIZE > size)
        return false;

    for(unsigned i = 0; i < count; i++)
    {
        const uint8_t *entry = data + HEADER_SIZE + i * ENTRY_SIZE;

        if(read16(entry) != codepage) continue;

        uint32_t narrow = read32(entry + 4), table = read32(entry + 8);

        if((narrow & 3) || (table & 3) || narrow > size || size - narrow < NARROW_SIZE || table > size ||
           size - table < 8)
            return false;

        uint32_t glyphs = read32(data + table);
        uint64_t index  = ((uint64_t)glyphs * 2 + 3) & ~(uint64_t)3;

        if(8 + index + (uint64_t)glyphs * NLS_FONT_WIDE_SIZE > size - table) return false;

        out->codepage   = codepage;
        out->narrow     = data + narrow;
        out->characters = (const uint16_t *)(data + table + 8);
        out->wide       = data + table + 8 + index;
        out->count      = glyphs;

        return true;
    }

    return false;
}

const uint8_t *nls_font_wide(const nls_font *font, uint32_t character)
{
    if(!font || character > 0xFFFF) return NULL;

    uint32_t low = 0, high = font->count;

    while(low < high)
    {
        uint32_t middle = low + (high - low) / 2;
        uint16_t found  = font->characters[middle];

        if(found == character) return font->wide + (size_t)middle * NLS_FONT_WIDE_SIZE;

        if(found < character)
            low = middle + 1;
        else
            high = middle;
    }

    return NULL;
}