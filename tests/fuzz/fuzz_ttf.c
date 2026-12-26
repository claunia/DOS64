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
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file fuzz_ttf.c
 * @brief libFuzzer target for Sapphire's TrueType font table check and FreeType (D269).
 *
 * Feeds arbitrary bytes to sap_ttf_check(), and when the check passes, to FreeType itself (the
 * renderer SAPPHIRE.EXE uses) and to the GPOS kerning parser, checking that a corrupt font is
 * refused without crashing any of them. Built on the host with:
 *
 *   clang -fsanitize=fuzzer,address -I lib/sapphire/src $(pkg-config --cflags freetype2) \
 *       tests/fuzz/fuzz_ttf.c lib/sapphire/src/ttf_check.c lib/sapphire/src/gpos.c \
 *       $(pkg-config --libs freetype2) -o fuzz_ttf
 *
 * Run with: ./fuzz_ttf -max_len=1048576 corpus/
 *
 * The fuzzer links the host's FreeType; the vendored copy in third_party/freetype is the same
 * upstream line, and SAPPHIRE.EXE's own build of it is exercised by the unit tests and the VM.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <ft2build.h>
#include FT_FREETYPE_H

#include "sap_ttf.h"
#include "sap_gpos.h"

/** The largest glyph bitmap rasterized while fuzzing, so a hostile font cannot exhaust memory. */
#define FUZZ_MAX_BITMAP (128 * 128)

/** Finds a table in the font's directory; the font has passed sap_ttf_check(), so it is sound. */
static bool find_table(const uint8_t *data, size_t size, const char tag[4], size_t *off, size_t *len)
{
    if(size < 12) return false;

    uint16_t num = (uint16_t)((data[4] << 8) | data[5]);
    if((size_t)num > (size - 12) / 16) return false;

    for(uint16_t i = 0; i < num; i++)
    {
        const uint8_t *rec = data + 12 + (size_t)i * 16;
        if(memcmp(rec, tag, 4)) continue;

        uint32_t o = ((uint32_t)rec[8] << 24) | ((uint32_t)rec[9] << 16) | ((uint32_t)rec[10] << 8) |
                     rec[11];
        uint32_t l = ((uint32_t)rec[12] << 24) | ((uint32_t)rec[13] << 16) | ((uint32_t)rec[14] << 8) |
                     rec[15];
        if((uint64_t)o + l > size) return false;

        *off = o;
        *len = l;
        return true;
    }
    return false;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    /* The check must never crash, whatever the input, and refuses what is not a valid font. */
    if(!sap_ttf_check(data, size)) return 0;

    /* The check passed: FreeType must not crash on the font either. */
    static FT_Library lib;
    static bool       lib_ready;

    if(!lib_ready)
    {
        if(FT_Init_FreeType(&lib)) return 0;
        lib_ready = true;
    }

    FT_Face face;
    if(FT_New_Memory_Face(lib, data, (FT_Long)size, 0, &face)) return 0;

    if(!FT_Set_Char_Size(face, 0, 16 * 64, 72, 72))
        for(int cp = 32; cp < 127; cp++)
        {
            FT_UInt glyph = FT_Get_Char_Index(face, (FT_ULong)cp);

            if(FT_Load_Glyph(face, glyph, FT_LOAD_DEFAULT)) continue;
            if(FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL)) continue;

            FT_Bitmap *bm = &face->glyph->bitmap;
            if((int)bm->width > 128 || (int)bm->rows > 128) continue;
            if(bm->width * bm->rows > FUZZ_MAX_BITMAP) continue;

            /* Touch every coverage byte, so a corrupt bitmap cannot hide. */
            volatile uint8_t sink = 0;
            for(unsigned r = 0; r < bm->rows; r++)
                for(unsigned c = 0; c < bm->width; c++)
                    sink ^= bm->buffer[r * bm->pitch + c];
            (void)sink;
        }

    FT_Done_Face(face);

    /* The GPOS kerning parser, when the font carries a GPOS table: it must not crash either. */
    size_t gpos_off, gpos_len;
    if(find_table(data, size, "GPOS", &gpos_off, &gpos_len))
    {
        sap_gpos *gpos = sap_gpos_parse(data + gpos_off, gpos_len);
        if(gpos)
        {
            for(uint16_t a = 0; a < 64; a++)
                for(uint16_t b = 0; b < 64; b++)
                    (void)sap_gpos_kern(gpos, a, b);
            sap_gpos_free(gpos);
        }
    }

    return 0;
}
