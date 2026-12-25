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
 * @file fuzz_ttf.c
 * @brief libFuzzer target for Sapphire's TrueType font table check and stb_truetype (D269).
 *
 * Feeds arbitrary bytes to sap_ttf_check(), and when the check passes, to stb_truetype itself,
 * checking that a corrupt font is refused without crashing either. Built on the host with:
 *
 *   clang -fsanitize=fuzzer,address -I third_party/stb -I lib/sapphire/src \
 *       tests/fuzz/fuzz_ttf.c lib/sapphire/src/ttf_check.c -o fuzz_ttf
 *
 * Run with: ./fuzz_ttf -max_len=1048576 corpus/
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "sap_ttf.h"

/* As in lib/sapphire/src/font.c: stb_truetype's internal assertions fire on fp rounding in its
 *  rasterizer even for sound fonts, so they are disabled and a bad font is refused by the check
 *  instead of aborting. */
#define STBTT_assert(x) ((void)0)

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

/** The largest glyph bitmap rasterized while fuzzing, so a hostile font cannot exhaust memory. */
#define FUZZ_MAX_BITMAP (128 * 128)

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    /* The check must never crash, whatever the input, and refuses what is not a valid font. */
    if(!sap_ttf_check(data, size)) return 0;

    /* The check passed: stb_truetype must not crash on the font either. */
    int offset = stbtt_GetFontOffsetForIndex(data, 0);
    if(offset < 0) return 0;

    stbtt_fontinfo info;
    if(!stbtt_InitFont(&info, data, offset)) return 0;

    float scale = stbtt_ScaleForPixelHeight(&info, 16.0f);
    if(scale <= 0) return 0;

    for(int cp = 32; cp < 127; cp++)
    {
        int glyph = stbtt_FindGlyphIndex(&info, cp);

        /* Sapphire clamps the glyph index to the font's range before calling stbtt_truetype:
         *  stbtt_GetGlyphHMetrics does not range-check it, and a cmap's idDelta arithmetic can map
         *  outside it. Mirror that clamp here. */
        if(glyph < 0 || glyph >= info.numGlyphs) glyph = 0;

        int advance, lsb;
        stbtt_GetGlyphHMetrics(&info, glyph, &advance, &lsb);

        int x0, y0, x1, y1;
        stbtt_GetGlyphBitmapBox(&info, glyph, scale, scale, &x0, &y0, &x1, &y1);

        int w = x1 - x0, h = y1 - y0;
        if(w <= 0 || h <= 0 || w > 128 || h > 128 || w * h > FUZZ_MAX_BITMAP) continue;

        uint8_t bitmap[FUZZ_MAX_BITMAP];
        stbtt_MakeGlyphBitmap(&info, bitmap, w, h, w, scale, scale, glyph);
    }

    return 0;
}
