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
 * @file pat_tests.cpp
 * @brief Tests for the .PAT codec (D467): the format's plane and bit layout, the default set's
 *        solids and dithers, and round-trips, all derived from the format as documented in pat.h.
 *        The byte-compatibility with GEM Paint's own COLOR.PAT was proven against the original's
 *        file during development; no bytes of it are embedded here.
 */

#include <cstdint>
#include <cstring>

#include <gtest/gtest.h>

#include "../../../apps/paint/pat.h"

namespace
{

/* The colour index of a pattern's pixel, from the set. */
int px(const pt_pat_set &set, int p, int x, int y)
{
    return set[p][y * PT_PAT_W + x] & 15;
}

} // namespace

TEST(PatTests, DecodeRejectsWrongSizes)
{
    pt_pat_set  set;
    uint8_t     data[PT_PAT_BYTES] = {0};

    EXPECT_EQ(pt_pat_decode(data, PT_PAT_BYTES - 1, set), -1);
    EXPECT_EQ(pt_pat_decode(data, PT_PAT_BYTES + 1, set), -1);
    EXPECT_EQ(pt_pat_decode(data, 0, set), -1);
    EXPECT_EQ(pt_pat_decode(nullptr, PT_PAT_BYTES, set), -1);
    EXPECT_EQ(pt_pat_decode(data, PT_PAT_BYTES, set), 0);
}

TEST(PatTests, EncodeDecodeRoundTrip)
{
    pt_pat_set set, back;
    uint8_t    data[PT_PAT_BYTES];

    for(int p = 0; p < PT_PAT_COUNT; p++)
        for(int i = 0; i < PT_PAT_W * PT_PAT_H; i++)
            set[p][i] = (uint8_t)((p * 7 + i * 13 + (i / PT_PAT_W) * 3) & 15);

    pt_pat_encode(set, data);
    ASSERT_EQ(pt_pat_decode(data, PT_PAT_BYTES, back), 0);
    EXPECT_EQ(memcmp(set, back, sizeof set), 0);
}

TEST(PatTests, PlaneQLaysBitQOfTheIndex)
{
    /* A pattern whose pixels are all index 5 (bits 0 and 2): planes 0 and 2 are all ones,
     * planes 1 and 3 all zeros. */
    pt_pat_set set;
    uint8_t    data[PT_PAT_BYTES];

    memset(set, 0, sizeof set);
    memset(set[3], 5, PT_PAT_W * PT_PAT_H);
    pt_pat_encode(set, data);

    for(int q = 0; q < 4; q++)
    {
        uint8_t want = (q == 0 || q == 2) ? 0xFF : 0x00;

        for(int i = 0; i < 32; i++)
            EXPECT_EQ(data[3 * 128 + q * 32 + i], want) << "plane " << q << " byte " << i;
    }
}

TEST(PatTests, RowWordIsBigEndianWithLeftmostPixelInBit15)
{
    /* One pixel set at x = 0 in plane 0 of pattern 0's row 0: the word is 0x8000. */
    pt_pat_set set;
    uint8_t    data[PT_PAT_BYTES];

    memset(set, 0, sizeof set);
    set[0][0] = 1;
    pt_pat_encode(set, data);

    EXPECT_EQ(data[0], 0x80);
    EXPECT_EQ(data[1], 0x00);

    /* And at x = 15: 0x0001. */
    memset(set, 0, sizeof set);
    set[0][15] = 1;
    pt_pat_encode(set, data);

    EXPECT_EQ(data[0], 0x00);
    EXPECT_EQ(data[1], 0x01);
}

TEST(PatTests, DefaultsAreEightSolidsThenThirteenDithers)
{
    pt_pat_set set;

    pt_pat_defaults(set);

    const int solids[8] = {15, 2, 6, 5, 3, 4, 1, 8};

    for(int p = 0; p < 8; p++)
        for(int y = 0; y < PT_PAT_H; y++)
            for(int x = 0; x < PT_PAT_W; x++)
                EXPECT_EQ(px(set, p, x, y), solids[p]) << "solid " << p;

    /* Each dither checkerboards its two indices, the first where x+y is even. */
    const int dithers[13][2] = {
        {1, 0}, {4, 1}, {4, 3}, {5, 3}, {6, 5}, {2, 6}, {7, 2},
        {3, 1}, {2, 3}, {4, 2}, {5, 0}, {3, 6}, {1, 7}
    };

    for(int p = 0; p < 13; p++)
        for(int y = 0; y < PT_PAT_H; y++)
            for(int x = 0; x < PT_PAT_W; x++)
                EXPECT_EQ(px(set, 8 + p, x, y), ((x + y) & 1) ? dithers[p][1] : dithers[p][0])
                    << "dither " << p << " at " << x << "," << y;
}

TEST(PatTests, DefaultsEncodeToTheFormatsOwnBytes)
{
    /* Spot checks derived from the format, not from any file: the first solid (index 15) fills
     * all four planes with 0xFF; the second (index 2, bit 1) fills only plane 1; the first
     * dither (1 where x+y is even, 0 where odd) sets plane 0's even columns on even rows. */
    pt_pat_set set;
    uint8_t    data[PT_PAT_BYTES];

    pt_pat_defaults(set);
    pt_pat_encode(set, data);

    for(int i = 0; i < 128; i++)
        EXPECT_EQ(data[i], 0xFF) << "pattern 0 byte " << i;

    for(int q = 0; q < 4; q++)
        for(int i = 0; i < 32; i++)
            EXPECT_EQ(data[128 + q * 32 + i], q == 1 ? 0xFF : 0x00) << "pattern 1 plane " << q;

    /* Pattern 8, plane 0: row 0 has the even columns set (0xAA 0xAA), row 1 the odd (0x55 0x55). */
    EXPECT_EQ(data[8 * 128 + 0], 0xAA);
    EXPECT_EQ(data[8 * 128 + 1], 0xAA);
    EXPECT_EQ(data[8 * 128 + 2], 0x55);
    EXPECT_EQ(data[8 * 128 + 3], 0x55);

    /* Its other planes are empty: both indices are below 2. */
    for(int q = 1; q < 4; q++)
        for(int i = 0; i < 32; i++)
            EXPECT_EQ(data[8 * 128 + q * 32 + i], 0x00);
}