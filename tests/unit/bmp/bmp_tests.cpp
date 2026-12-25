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
 * @file bmp_tests.cpp
 * @brief Unit tests of the loader's BMP reading (boot/src/bmp.c), for the start-up logo.
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

extern "C"
{
#include "bmp.h"
}

namespace
{

void put16(std::vector<uint8_t> &v, size_t at, uint32_t value)
{
    v[at]     = static_cast<uint8_t>(value);
    v[at + 1] = static_cast<uint8_t>(value >> 8);
}

void put32(std::vector<uint8_t> &v, size_t at, uint32_t value)
{
    put16(v, at, value & 0xFFFF);
    put16(v, at + 2, value >> 16);
}

/** A BMP's headers, with @p header bytes of info header and @p colors palette entries, before its rows. */
std::vector<uint8_t> headers(int32_t width, int32_t height, uint32_t bits, uint32_t header = 40, uint32_t colors = 0,
                             uint32_t compression = 0)
{
    std::vector<uint8_t> v(14 + header + colors * 4, 0);

    v[0] = 'B';
    v[1] = 'M';
    put32(v, 10, static_cast<uint32_t>(v.size()));
    put32(v, 14, header);
    put32(v, 18, static_cast<uint32_t>(width));
    put32(v, 22, static_cast<uint32_t>(height));
    put16(v, 26, 1);
    put16(v, 28, bits);
    put32(v, 30, compression);
    put32(v, 46, colors);
    return v;
}

void add(std::vector<uint8_t> &v, std::initializer_list<uint8_t> bytes) { v.insert(v.end(), bytes); }

}  // namespace

TEST(Bmp, TwentyFourBitsBottomUp)
{
    auto v = headers(2, 2, 24);

    // The bottom row first: blue then green; then the top row: red then white; each padded to 8 bytes.
    add(v, {0xFF, 0, 0, 0, 0xFF, 0, 0, 0});
    add(v, {0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0, 0});

    uint32_t width, height, out[4];

    ASSERT_TRUE(bmp_size(v.data(), v.size(), &width, &height));
    EXPECT_EQ(width, 2u);
    EXPECT_EQ(height, 2u);
    ASSERT_TRUE(bmp_decode(v.data(), v.size(), out));
    EXPECT_EQ(out[0], 0xFF0000u);
    EXPECT_EQ(out[1], 0xFFFFFFu);
    EXPECT_EQ(out[2], 0x0000FFu);
    EXPECT_EQ(out[3], 0x00FF00u);
}

TEST(Bmp, PalettesOfEightFourAndOneBits)
{
    auto v = headers(3, 1, 8, 40, 2);

    put32(v, 54, 0x00112233);
    put32(v, 58, 0x00445566);
    add(v, {1, 0, 7, 0});  // Index 7 is past the palette: black.

    uint32_t out[8];

    ASSERT_TRUE(bmp_decode(v.data(), v.size(), out));
    EXPECT_EQ(out[0], 0x445566u);
    EXPECT_EQ(out[1], 0x112233u);
    EXPECT_EQ(out[2], 0u);

    auto four = headers(3, 1, 4, 40, 16);

    put32(four, 54 + 4 * 0xA, 0x00ABCDEF);
    add(four, {0x0A, 0xA0, 0, 0});
    ASSERT_TRUE(bmp_decode(four.data(), four.size(), out));
    EXPECT_EQ(out[0], 0u);
    EXPECT_EQ(out[1], 0xABCDEFu);
    EXPECT_EQ(out[2], 0xABCDEFu);

    // A palette count of 0 is all of them: two for 1 bit.
    auto one = headers(8, 1, 1, 40, 2);

    put32(one, 46, 0);
    put32(one, 58, 0x00FFFFFF);
    add(one, {0x81, 0, 0, 0});
    ASSERT_TRUE(bmp_decode(one.data(), one.size(), out));
    EXPECT_EQ(out[0], 0xFFFFFFu);
    EXPECT_EQ(out[1], 0u);
    EXPECT_EQ(out[7], 0xFFFFFFu);
}

TEST(Bmp, ThirtyTwoBitsWithAlphaTopDown)
{
    // A V5 header (124 bytes), its masks in the usual places, the rows top first.
    auto v = headers(2, -1, 32, 124, 0, 3);

    put32(v, 54, 0x00FF0000);
    put32(v, 58, 0x0000FF00);
    put32(v, 62, 0x000000FF);
    put32(v, 66, 0xFF000000);
    add(v, {0x00, 0x00, 0xFF, 0xFF, 0x00, 0xC8, 0x00, 0x80});

    uint32_t out[2];

    ASSERT_TRUE(bmp_decode(v.data(), v.size(), out));
    EXPECT_EQ(out[0], 0xFF0000u);
    EXPECT_EQ(out[1], static_cast<uint32_t>(0xC8 * 0x80 / 255) << 8);

    // Without an alpha mask, 32 bits are opaque.
    auto plain = headers(1, 1, 32);

    add(plain, {0x10, 0x20, 0x30, 0x00});
    ASSERT_TRUE(bmp_decode(plain.data(), plain.size(), out));
    EXPECT_EQ(out[0], 0x302010u);
}

TEST(Bmp, Refused)
{
    uint32_t width, height;
    auto     v = headers(2, 2, 24);

    add(v, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    ASSERT_TRUE(bmp_size(v.data(), v.size(), &width, &height));

    // Rows cut short.
    EXPECT_FALSE(bmp_size(v.data(), v.size() - 1, &width, &height));

    // Not a BMP.
    auto other = v;

    other[0] = 'P';
    EXPECT_FALSE(bmp_size(other.data(), other.size(), &width, &height));

    // Compressed (RLE8), 16 bits, too wide, no width.
    auto rle = headers(2, 2, 8, 40, 2, 1);

    rle.resize(rle.size() + 8);
    EXPECT_FALSE(bmp_size(rle.data(), rle.size(), &width, &height));

    auto sixteen = headers(1, 1, 16);

    sixteen.resize(sixteen.size() + 4);
    EXPECT_FALSE(bmp_size(sixteen.data(), sixteen.size(), &width, &height));

    auto wide = headers(BMP_MAX_SIDE + 1, 1, 24);

    EXPECT_FALSE(bmp_size(wide.data(), wide.size(), &width, &height));

    auto none = headers(0, 1, 24);

    EXPECT_FALSE(bmp_size(none.data(), none.size(), &width, &height));
}

TEST(Bmp, Fit)
{
    uint32_t w, h;

    // DOS64's logo on 1280x800: it fits in 853x400 as it is.
    bmp_fit(600, 265, 1280 * 2 / 3, 800 / 2, &w, &h);
    EXPECT_EQ(w, 600u);
    EXPECT_EQ(h, 265u);

    // On 640x480: too wide for 426, its height kept in proportion.
    bmp_fit(600, 265, 640 * 2 / 3, 480 / 2, &w, &h);
    EXPECT_EQ(w, 426u);
    EXPECT_EQ(h, 188u);

    // Too tall: the height first, then the width in proportion.
    bmp_fit(100, 1000, 500, 250, &w, &h);
    EXPECT_EQ(w, 25u);
    EXPECT_EQ(h, 250u);

    // Far wider than the room is tall: no rows left.
    bmp_fit(4096, 1, 100, 100, &w, &h);
    EXPECT_EQ(w, 100u);
    EXPECT_EQ(h, 0u);
}

TEST(Bmp, Shrink)
{
    // 4x2 to 2x1: each pixel the average of the 2x2 it covers.
    const uint32_t in[8] = {0x000000, 0x404040, 0xFF0000, 0xFF0000, 0x808080, 0xC0C0C0, 0x0000FF, 0x0000FF};
    uint32_t       out[2];

    bmp_shrink(in, 4, 2, out, 2, 1);
    EXPECT_EQ(out[0], 0x606060u);
    EXPECT_EQ(out[1], 0x7F007Fu);

    // The same size: unchanged.
    uint32_t same[8];

    bmp_shrink(in, 4, 2, same, 4, 2);

    for(int i = 0; i < 8; i++) EXPECT_EQ(same[i], in[i]);

    // 3 to 2 across: the pixels each one covers, at least one.
    const uint32_t row[3] = {0x0000FF, 0x00FF00, 0xFF0000};
    uint32_t       two[2];

    bmp_shrink(row, 3, 1, two, 2, 1);
    EXPECT_EQ(two[0], 0x0000FFu);
    EXPECT_EQ(two[1], 0x7F7F00u);
}