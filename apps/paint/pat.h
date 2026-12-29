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
 * @file pat.h
 * @brief The .PAT pattern format of GEM Paint 2.01, read and written byte-compatible with it (D467).
 *
 * A .PAT file holds twenty-one 16x16 patterns of four-bit pixels in 2688 bytes: pattern p starts at
 * p*128, and inside it the four bit planes follow one another, plane q at q*32, each plane sixteen
 * rows of two bytes with row r at r*2. A row's two bytes are one big-endian word whose bit
 * (0x8000 >> x) is the pixel x, and plane q carries bit q of the GEM VDI colour index, so a pixel's
 * index is the sum of 1<<q over the planes that have its bit set. The format was verified against
 * GEM Paint 2.01's own COLOR.PAT: its eight solid patterns are the indices 15, 2, 6, 5, 3, 4, 1
 * and 8, each filling all four planes or none, and its thirteen half dithers checkerboard two
 * indices with the second of each pair where x+y is even.
 *
 * This file is pure logic: no Sapphire calls, so the host's unit tests exercise it directly.
 */

#ifndef PAINT_PAT_H
#define PAINT_PAT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** The number of patterns a .PAT file holds, as GEM Paint's panel shows. */
#define PT_PAT_COUNT 21

    /** A pattern's side in pixels. */
#define PT_PAT_W 16
#define PT_PAT_H 16

    /** The size of a .PAT file in bytes. */
#define PT_PAT_BYTES (PT_PAT_COUNT * 4 * 32)

    /** A set of patterns: PT_PAT_COUNT tiles of 16x16 GEM VDI colour indices, row by row. */
    typedef uint8_t pt_pat_set[PT_PAT_COUNT][PT_PAT_W * PT_PAT_H];

    /** Decodes a .PAT file's bytes into @p out. Returns 0 on success, -1 when the size is not
     *  exactly PT_PAT_BYTES. */
    int pt_pat_decode(const uint8_t *data, size_t size, pt_pat_set out);

    /** Encodes @p set as a .PAT file's bytes into @p out, which must hold PT_PAT_BYTES. */
    void pt_pat_encode(const pt_pat_set set, uint8_t *out);

    /** Generates GEM Paint's built-in default set procedurally: the eight solids and the thirteen
     *  half dithers of its COLOR.PAT, byte for byte. */
    void pt_pat_defaults(pt_pat_set out);

    /** Copies the 16x16 block at (@p x, @p y) of a picture into one pattern tile, as GEM Paint
     *  2.01's Make Pattern does (D477): a fixed 16x16 grab at the selection's top-left corner with
     *  no scaling — the selection's size is never read — and the parts of the block outside the
     *  picture clipped, as the VDI clips the blit, so those pixels of the tile keep their old
     *  content. @p pixels holds @p width * @p height colour indices, row by row. */
    void pt_pat_grab(uint8_t *tile, const uint8_t *pixels, int width, int height, int x, int y);

#ifdef __cplusplus
}
#endif

#endif