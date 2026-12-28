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
 * @file img_tests.cpp
 * @brief Tests for the .IMG codec (D465): every record kind against hand-built streams, the format
 *        errors, the encoder's exact bytes and the round-trip. All streams are synthetic, built here;
 *        no picture of the original's is embedded.
 */

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <gtest/gtest.h>

#include "../../../apps/paint/img.h"

namespace
{

/** Appends a big-endian 16-bit word, as the header's fields are. */
void put16(std::vector<uint8_t> &v, unsigned w)
{
    v.push_back((uint8_t)(w >> 8));
    v.push_back((uint8_t)(w & 0xFF));
}

/** A header for a picture of @p w by @p h pixels, @p planes planes, pattern size 2, square pixels. */
std::vector<uint8_t> header(unsigned w, unsigned h, unsigned planes, unsigned pw = 100, unsigned ph = 100)
{
    std::vector<uint8_t> v;

    put16(v, 1);      /* version */
    put16(v, 8);      /* the header's size in words */
    put16(v, planes);
    put16(v, 2);      /* the pattern size */
    put16(v, pw);
    put16(v, ph);
    put16(v, w);
    put16(v, h);
    return v;
}

TEST(ImgDecode, RunsMono)
{
    /* One mono line of 16 pixels (two row bytes): a run of one 0x00 byte, a run of one 0xFF byte. */
    std::vector<uint8_t> d = header(16, 1, 1);

    d.push_back(0x01);
    d.push_back(0x81);

    pt_image img;

    ASSERT_EQ(pt_img_decode(d.data(), d.size(), &img), 0);
    EXPECT_EQ(img.width, 16);
    EXPECT_EQ(img.height, 1);
    EXPECT_EQ(img.planes, 1);

    for(int x = 0; x < 8; x++) EXPECT_EQ(img.pixels[x], 0) << "x=" << x;
    for(int x = 8; x < 16; x++) EXPECT_EQ(img.pixels[x], 15) << "x=" << x;

    pt_img_free(&img);
}

TEST(ImgDecode, LiteralRecord)
{
    /* A literal of two bytes, 0xF0 0x0F: four black, four white, four white, four black. */
    std::vector<uint8_t> d = header(16, 1, 1);

    d.push_back(0x80);
    d.push_back(0x02);
    d.push_back(0xF0);
    d.push_back(0x0F);

    pt_image img;

    ASSERT_EQ(pt_img_decode(d.data(), d.size(), &img), 0);

    const uint8_t want[16] = {15, 15, 15, 15, 0, 0, 0, 0, 0, 0, 0, 0, 15, 15, 15, 15};

    EXPECT_EQ(memcmp(img.pixels, want, sizeof(want)), 0);
    pt_img_free(&img);
}

TEST(ImgDecode, PatternRecord)
{
    /* A pattern of two bytes repeated twice over a 32-pixel (four-byte) row. */
    std::vector<uint8_t> d = header(32, 1, 1);

    d.push_back(0x00);
    d.push_back(0x02);
    d.push_back(0xAA);
    d.push_back(0xBB);

    pt_image img;

    ASSERT_EQ(pt_img_decode(d.data(), d.size(), &img), 0);

    /* 0xAA is 10101010, 0xBB is 10111011, each bit a pixel, a set bit black. */
    const uint8_t want[32] = {15, 0, 15, 0, 15, 0, 15, 0, 15, 0, 15, 15, 15, 0, 15, 15,
                              15, 0, 15, 0, 15, 0, 15, 0, 15, 0, 15, 15, 15, 0, 15, 15};

    EXPECT_EQ(memcmp(img.pixels, want, sizeof(want)), 0);
    pt_img_free(&img);
}

TEST(ImgDecode, ScanlineRun)
{
    /* A scanline run of three over one mono line of eight black pixels: three black lines. */
    std::vector<uint8_t> d = header(8, 3, 1);

    d.push_back(0x00);
    d.push_back(0x00);
    d.push_back(0xFF);
    d.push_back(0x03);
    d.push_back(0x81); /* the line: a run of one 0xFF byte */

    pt_image img;

    ASSERT_EQ(pt_img_decode(d.data(), d.size(), &img), 0);
    EXPECT_EQ(img.height, 3);

    for(int i = 0; i < 24; i++) EXPECT_EQ(img.pixels[i], 15) << "i=" << i;

    pt_img_free(&img);
}

TEST(ImgDecode, FourPlaneColourIndex)
{
    /* Four planes over one eight-pixel line: red and blue set, green and intensity clear, so every
     * pixel is index 1 + 4 = 5. */
    std::vector<uint8_t> d = header(8, 1, 4);

    d.push_back(0x81); /* red: 0xFF */
    d.push_back(0x01); /* green: 0x00 */
    d.push_back(0x81); /* blue: 0xFF */
    d.push_back(0x01); /* intensity: 0x00 */

    pt_image img;

    ASSERT_EQ(pt_img_decode(d.data(), d.size(), &img), 0);
    EXPECT_EQ(img.planes, 4);

    for(int i = 0; i < 8; i++) EXPECT_EQ(img.pixels[i], 5) << "i=" << i;

    pt_img_free(&img);
}

TEST(ImgDecode, InterleavedLines)
{
    /* Two lines of a four-plane picture: the rows interleave per line, not per plane. */
    std::vector<uint8_t> d = header(8, 2, 4);

    for(int line = 0; line < 2; line++)
        for(int p = 0; p < 4; p++)
            d.push_back(p == line ? 0x81 : 0x01); /* line 0: only red; line 1: only green */

    pt_image img;

    ASSERT_EQ(pt_img_decode(d.data(), d.size(), &img), 0);

    for(int x = 0; x < 8; x++)
    {
        EXPECT_EQ(img.pixels[x], 1) << "line 0 x=" << x;
        EXPECT_EQ(img.pixels[8 + x], 2) << "line 1 x=" << x;
    }

    pt_img_free(&img);
}

TEST(ImgDecode, RejectsBadFiles)
{
    pt_image img;

    /* A truncated header. */
    std::vector<uint8_t> small = header(8, 1, 1);

    small.resize(10);
    EXPECT_EQ(pt_img_decode(small.data(), small.size(), &img), -1);

    /* A plane count the format does not have. */
    std::vector<uint8_t> badplanes = header(8, 1, 2);

    badplanes.push_back(0x81);
    badplanes.push_back(0x81);
    EXPECT_EQ(pt_img_decode(badplanes.data(), badplanes.size(), &img), -1);

    /* A record that runs past its row. */
    std::vector<uint8_t> overflow = header(8, 1, 1);

    overflow.push_back(0x02); /* a run of two bytes over a one-byte row */
    EXPECT_EQ(pt_img_decode(overflow.data(), overflow.size(), &img), -1);

    /* A truncated literal. */
    std::vector<uint8_t> triliteral = header(8, 1, 1);

    triliteral.push_back(0x80);
    triliteral.push_back(0x05);
    triliteral.push_back(0xAA);
    EXPECT_EQ(pt_img_decode(triliteral.data(), triliteral.size(), &img), -1);

    /* Fewer lines than the header promises. */
    std::vector<uint8_t> shortfile = header(8, 2, 1);

    shortfile.push_back(0x81);
    EXPECT_EQ(pt_img_decode(shortfile.data(), shortfile.size(), &img), -1);

    /* Trailing bytes after the last line. */
    std::vector<uint8_t> trailing = header(8, 1, 1);

    trailing.push_back(0x81);
    trailing.push_back(0x81);
    EXPECT_EQ(pt_img_decode(trailing.data(), trailing.size(), &img), -1);

    /* A scanline run in the middle of a line. */
    std::vector<uint8_t> midline = header(8, 2, 4);

    midline.push_back(0x81); /* the first plane's row of line 0 */
    midline.push_back(0x00);
    midline.push_back(0x00);
    midline.push_back(0xFF);
    midline.push_back(0x02);
    EXPECT_EQ(pt_img_decode(midline.data(), midline.size(), &img), -1);
}

TEST(ImgEncode, GoldenBytesMono)
{
    /* Eight black pixels, mono: the header and one run record. */
    pt_image img = {8, 1, 1, 100, 100, nullptr};
    uint8_t  pixels[8];

    memset(pixels, 15, sizeof(pixels));
    img.pixels = pixels;

    uint8_t *out = nullptr;
    size_t   size = 0;

    ASSERT_EQ(pt_img_encode(&img, &out, &size), 0);
    ASSERT_NE(out, nullptr);

    std::vector<uint8_t> want = header(8, 1, 1);

    want.push_back(0x81);

    ASSERT_EQ(size, want.size());
    EXPECT_EQ(memcmp(out, want.data(), size), 0);
    free(out);
}

TEST(ImgEncode, GoldenBytesFourPlane)
{
    /* Eight pixels of index 5 (red and blue set): four one-byte rows, two runs of 0xFF, two of 0x00. */
    pt_image img = {8, 1, 4, 100, 100, nullptr};
    uint8_t  pixels[8];

    memset(pixels, 5, sizeof(pixels));
    img.pixels = pixels;

    uint8_t *out = nullptr;
    size_t   size = 0;

    ASSERT_EQ(pt_img_encode(&img, &out, &size), 0);

    std::vector<uint8_t> want = header(8, 1, 4);

    want.push_back(0x81); /* red */
    want.push_back(0x01); /* green */
    want.push_back(0x81); /* blue */
    want.push_back(0x01); /* intensity */

    ASSERT_EQ(size, want.size());
    EXPECT_EQ(memcmp(out, want.data(), size), 0);
    free(out);
}

TEST(ImgEncode, GoldenBytesLiteral)
{
    /* A row of alternating bits, 0x55, which is neither 0x00 nor 0xFF: one literal record. */
    pt_image img = {8, 1, 1, 100, 100, nullptr};
    uint8_t  pixels[8] = {0, 15, 0, 15, 0, 15, 0, 15}; /* bit 7 first: 01010101 */

    img.pixels = pixels;

    uint8_t *out = nullptr;
    size_t   size = 0;

    ASSERT_EQ(pt_img_encode(&img, &out, &size), 0);

    std::vector<uint8_t> want = header(8, 1, 1);

    want.push_back(0x80);
    want.push_back(0x01);
    want.push_back(0x55);

    ASSERT_EQ(size, want.size());
    EXPECT_EQ(memcmp(out, want.data(), size), 0);
    free(out);
}

TEST(ImgRoundTrip, FourPlaneOddWidth)
{
    /* 37 by 23 pixels: the width spills over a byte boundary, so the last byte's padding bits are
     * exercised. */
    const int   w = 37, h = 23;
    pt_image    img = {w, h, 4, 419, 508, nullptr};
    std::vector<uint8_t> pixels(w * h);

    for(int y = 0; y < h; y++)
        for(int x = 0; x < w; x++)
            pixels[(size_t)y * w + x] = (uint8_t)((x * 7 + y * 13) & 15);

    img.pixels = pixels.data();

    uint8_t *out = nullptr;
    size_t   size = 0;

    ASSERT_EQ(pt_img_encode(&img, &out, &size), 0);

    pt_image back;

    ASSERT_EQ(pt_img_decode(out, size, &back), 0);
    EXPECT_EQ(back.width, w);
    EXPECT_EQ(back.height, h);
    EXPECT_EQ(back.planes, 4);
    EXPECT_EQ(back.pixel_w, 419);
    EXPECT_EQ(back.pixel_h, 508);
    EXPECT_EQ(memcmp(back.pixels, pixels.data(), pixels.size()), 0);

    pt_img_free(&back);
    free(out);
}

TEST(ImgRoundTrip, MonoWithRuns)
{
    /* A mono picture with long runs of both inks and single pixels between. */
    const int   w = 53, h = 17;
    pt_image    img = {w, h, 1, 165, 200, nullptr};
    std::vector<uint8_t> pixels(w * h);

    for(int y = 0; y < h; y++)
        for(int x = 0; x < w; x++)
            pixels[(size_t)y * w + x] = (x / 9 + y) % 3 == 0 ? 15 : 0;

    img.pixels = pixels.data();

    uint8_t *out = nullptr;
    size_t   size = 0;

    ASSERT_EQ(pt_img_encode(&img, &out, &size), 0);

    pt_image back;

    ASSERT_EQ(pt_img_decode(out, size, &back), 0);
    EXPECT_EQ(back.planes, 1);
    EXPECT_EQ(back.pixel_w, 165);
    EXPECT_EQ(back.pixel_h, 200);
    EXPECT_EQ(memcmp(back.pixels, pixels.data(), pixels.size()), 0);

    pt_img_free(&back);
    free(out);
}

} // namespace