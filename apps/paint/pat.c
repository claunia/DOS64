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
 * @file pat.c
 * @brief The .PAT pattern format of GEM Paint 2.01, read and written byte-compatible with it (D467).
 *        See pat.h for the format.
 */

#include "pat.h"

#include <string.h>

int pt_pat_decode(const uint8_t *data, size_t size, pt_pat_set out)
{
    if(!data || size != PT_PAT_BYTES) return -1;

    memset(out, 0, sizeof(pt_pat_set));

    for(int p = 0; p < PT_PAT_COUNT; p++)
        for(int q = 0; q < 4; q++)
            for(int y = 0; y < PT_PAT_H; y++)
            {
                const uint8_t *row = data + p * 128 + q * 32 + y * 2;
                unsigned       word = ((unsigned)row[0] << 8) | row[1];

                for(int x = 0; x < PT_PAT_W; x++)
                    if(word & (0x8000u >> x)) out[p][y * PT_PAT_W + x] |= (uint8_t)(1u << q);
            }

    return 0;
}

void pt_pat_encode(const pt_pat_set set, uint8_t *out)
{
    memset(out, 0, PT_PAT_BYTES);

    for(int p = 0; p < PT_PAT_COUNT; p++)
        for(int q = 0; q < 4; q++)
            for(int y = 0; y < PT_PAT_H; y++)
            {
                unsigned word = 0;

                for(int x = 0; x < PT_PAT_W; x++)
                    if(set[p][y * PT_PAT_W + x] & (1u << q)) word |= 0x8000u >> x;

                out[p * 128 + q * 32 + y * 2]     = (uint8_t)(word >> 8);
                out[p * 128 + q * 32 + y * 2 + 1] = (uint8_t)(word & 0xFF);
            }
}

void pt_pat_defaults(pt_pat_set out)
{
    /* GEM Paint's built-in set, as its COLOR.PAT holds it: eight solids, then thirteen half
     * dithers. Each dither names the colour where x+y is even first, then where it is odd. */
    static const uint8_t solids[8] = {15, 2, 6, 5, 3, 4, 1, 8};
    static const uint8_t dithers[13][2] = {
        {1, 0}, {4, 1}, {4, 3}, {5, 3}, {6, 5}, {2, 6}, {7, 2},
        {3, 1}, {2, 3}, {4, 2}, {5, 0}, {3, 6}, {1, 7}
    };

    memset(out, 0, sizeof(pt_pat_set));

    for(int p = 0; p < 8; p++)
        memset(out[p], solids[p], PT_PAT_W * PT_PAT_H);

    for(int p = 0; p < 13; p++)
        for(int y = 0; y < PT_PAT_H; y++)
            for(int x = 0; x < PT_PAT_W; x++)
                out[8 + p][y * PT_PAT_W + x] = ((x + y) & 1) ? dithers[p][1] : dithers[p][0];
}

void pt_pat_grab(uint8_t *tile, const uint8_t *pixels, int width, int height, int x, int y)
{
    if(!tile || !pixels || width <= 0 || height <= 0) return;

    for(int dy = 0; dy < PT_PAT_H; dy++)
    {
        int sy = y + dy;

        if(sy < 0 || sy >= height) continue;

        for(int dx = 0; dx < PT_PAT_W; dx++)
        {
            int sx = x + dx;

            if(sx < 0 || sx >= width) continue;

            tile[dy * PT_PAT_W + dx] = pixels[(size_t)sy * (size_t)width + (size_t)sx] & 15;
        }
    }
}