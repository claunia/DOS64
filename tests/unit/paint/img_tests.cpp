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

/* ----- Windows bitmaps (D484). */

/** The sixteen inks as RGB triples, as main.c's gem_palette has them. */
const pt_rgb test_pal[16] = {
    {0xFF, 0xFF, 0xFF}, {0xFF, 0x00, 0x00}, {0x00, 0xFF, 0x00}, {0xFF, 0xFF, 0x00},
    {0x00, 0x00, 0xFF}, {0xFF, 0x00, 0xFF}, {0x00, 0xFF, 0xFF}, {0xA8, 0xA8, 0xA8},
    {0x57, 0x57, 0x57}, {0xA8, 0x00, 0x00}, {0x00, 0xA8, 0x00}, {0xA8, 0xA8, 0x00},
    {0x00, 0x00, 0xA8}, {0xA8, 0x00, 0xA8}, {0x00, 0xA8, 0xA8}, {0x00, 0x00, 0x00},
};

/** Appends a little-endian 16/32-bit word, as the bitmap's fields are. */
void put16le(std::vector<uint8_t> &v, unsigned w)
{
    v.push_back((uint8_t)(w & 0xFF));
    v.push_back((uint8_t)((w >> 8) & 0xFF));
}

void put32le(std::vector<uint8_t> &v, uint32_t w)
{
    for(int i = 0; i < 4; i++)
        v.push_back((uint8_t)((w >> (8 * i)) & 0xFF));
}

/** A bitmap's file and info headers for @p w by @p h (h negative = top-down), the pixel data at
 *  @p data_off. */
std::vector<uint8_t> bmp_header(int w, int h, unsigned bpp = 24, uint32_t comp = 0, uint32_t colors = 0,
                                uint32_t data_off = 54)
{
    std::vector<uint8_t> v;

    v.push_back('B');
    v.push_back('M');
    put32le(v, 0); /* file size, patched by the caller when it matters */
    put32le(v, 0); /* reserved */
    put32le(v, data_off);
    put32le(v, 40); /* info header size */
    put32le(v, (uint32_t)w);
    put32le(v, (uint32_t)h);
    put16le(v, 1); /* planes */
    put16le(v, bpp);
    put32le(v, comp);
    put32le(v, 0); /* image size */
    put32le(v, 2835);
    put32le(v, 2835);
    put32le(v, colors);
    put32le(v, 0);

    return v;
}

/** Appends one palette entry as a B, G, R, 0 quad, as indexed bitmaps hold them. */
void put_pal(std::vector<uint8_t> &v, unsigned r, unsigned g, unsigned b)
{
    v.push_back((uint8_t)b);
    v.push_back((uint8_t)g);
    v.push_back((uint8_t)r);
    v.push_back(0);
}

TEST(BmpRoundTrip, TwentyFourBit)
{
    const int w = 3, h = 2;
    pt_image  img = {w, h, 4, 165, 165, nullptr};
    uint8_t   pixels[w * h] = {0, 1, 15, 2, 7, 8};

    img.pixels = pixels;

    uint8_t *out = nullptr;
    size_t   size = 0;

    ASSERT_EQ(pt_bmp_encode(&img, &out, &size, test_pal), 0);
    EXPECT_EQ(size, 54 + 12 * 2); /* rows of 9 bytes padded to 12 */

    pt_image back;

    ASSERT_EQ(pt_bmp_decode(out, size, &back, test_pal), 0);
    EXPECT_EQ(back.width, w);
    EXPECT_EQ(back.height, h);
    EXPECT_EQ(back.planes, 4);
    EXPECT_EQ(back.pixel_w, 165);
    EXPECT_EQ(memcmp(back.pixels, pixels, sizeof pixels), 0);

    pt_img_free(&back);
    free(out);
}

TEST(BmpEncode, GoldenBytes)
{
    /* A 2 by 1 picture, red then white: one bottom-up row of 6 bytes padded to 8. */
    pt_image img = {2, 1, 4, 165, 165, nullptr};
    uint8_t  pixels[2] = {1, 0};

    img.pixels = pixels;

    uint8_t *out = nullptr;
    size_t   size = 0;

    ASSERT_EQ(pt_bmp_encode(&img, &out, &size, test_pal), 0);
    ASSERT_EQ(size, 62u);

    std::vector<uint8_t> want = bmp_header(2, 1);

    /* Patch the file size (bytes 2..5) and the image size (bytes 34..37). */
    want[2] = 62;
    want[3] = 0;
    want[4] = 0;
    want[5] = 0;
    want[34] = 8;
    want[35] = 0;
    want[36] = 0;
    want[37] = 0;
    /* The row: red as B, G, R, then white, then two padding bytes. */
    want.push_back(0x00);
    want.push_back(0x00);
    want.push_back(0xFF);
    want.push_back(0xFF);
    want.push_back(0xFF);
    want.push_back(0xFF);
    want.push_back(0x00);
    want.push_back(0x00);

    EXPECT_EQ(memcmp(out, want.data(), want.size()), 0);

    free(out);
}

TEST(BmpDecode, EightBitPalette)
{
    /* A 2 by 1 8-bit bitmap whose palette holds white and red; the pixels are 1, 0. */
    std::vector<uint8_t> v = bmp_header(2, 1, 8, 0, 2, 62);

    put_pal(v, 0xFF, 0xFF, 0xFF); /* entry 0: white */
    put_pal(v, 0xFF, 0x00, 0x00); /* entry 1: red */
    v.push_back(1);
    v.push_back(0);
    v.push_back(0);
    v.push_back(0); /* row padding to 4 bytes */

    pt_image img;

    ASSERT_EQ(pt_bmp_decode(v.data(), v.size(), &img, test_pal), 0);
    EXPECT_EQ(img.width, 2);
    EXPECT_EQ(img.height, 1);
    EXPECT_EQ(img.pixels[0], 1); /* red is ink 1 */
    EXPECT_EQ(img.pixels[1], 0); /* white is ink 0 */

    pt_img_free(&img);
}

TEST(BmpDecode, OneBit)
{
    /* An 8 by 1 mono bitmap, white and black in its palette, bits 10110100. */
    std::vector<uint8_t> v = bmp_header(8, 1, 1, 0, 2, 62);

    put_pal(v, 0xFF, 0xFF, 0xFF);
    put_pal(v, 0x00, 0x00, 0x00);
    v.push_back(0xB4); /* 10110100 */
    v.push_back(0);
    v.push_back(0);
    v.push_back(0);

    pt_image img;

    ASSERT_EQ(pt_bmp_decode(v.data(), v.size(), &img, test_pal), 0);

    const uint8_t want[8] = {15, 0, 15, 15, 0, 15, 0, 0}; /* set bit is black, ink 15 */

    EXPECT_EQ(memcmp(img.pixels, want, 8), 0);

    pt_img_free(&img);
}

TEST(BmpDecode, FourBit)
{
    /* A 2 by 1 4-bit bitmap, white and blue in its palette, nibbles 1 then 0. */
    std::vector<uint8_t> v = bmp_header(2, 1, 4, 0, 2, 62);

    put_pal(v, 0xFF, 0xFF, 0xFF);
    put_pal(v, 0x00, 0x00, 0xFF);
    v.push_back(0x10);
    v.push_back(0);
    v.push_back(0);
    v.push_back(0);

    pt_image img;

    ASSERT_EQ(pt_bmp_decode(v.data(), v.size(), &img, test_pal), 0);
    EXPECT_EQ(img.pixels[0], 4); /* blue is ink 4 */
    EXPECT_EQ(img.pixels[1], 0);

    pt_img_free(&img);
}

TEST(BmpDecode, TopDown)
{
    /* A 2 by 1 24-bit bitmap with a negative height: the file's first row is the top row. */
    std::vector<uint8_t> v = bmp_header(2, -1);

    /* Magenta then cyan, each as B, G, R. */
    v.push_back(0xFF);
    v.push_back(0x00);
    v.push_back(0xFF);
    v.push_back(0xFF);
    v.push_back(0xFF);
    v.push_back(0x00);
    v.push_back(0);
    v.push_back(0);

    pt_image img;

    ASSERT_EQ(pt_bmp_decode(v.data(), v.size(), &img, test_pal), 0);
    EXPECT_EQ(img.pixels[0], 5); /* magenta is ink 5 */
    EXPECT_EQ(img.pixels[1], 6); /* cyan is ink 6 */

    pt_img_free(&img);
}

TEST(BmpDecode, NearestInk)
{
    /* Colours off the sixteen inks map to the nearest one. */
    std::vector<uint8_t> v = bmp_header(2, 1);

    v.push_back(10);  /* B */
    v.push_back(10);  /* G */
    v.push_back(250); /* R: near red */
    v.push_back(10);
    v.push_back(250);
    v.push_back(10); /* near green */
    v.push_back(0);
    v.push_back(0);

    pt_image img;

    ASSERT_EQ(pt_bmp_decode(v.data(), v.size(), &img, test_pal), 0);
    EXPECT_EQ(img.pixels[0], 1);
    EXPECT_EQ(img.pixels[1], 2);

    pt_img_free(&img);
}

TEST(BmpDecode, RejectsBadFiles)
{
    pt_image img;

    std::vector<uint8_t> v = bmp_header(2, 1);

    v.push_back(0);
    v.push_back(0);
    v.push_back(0);
    v.push_back(0);
    v.push_back(0);
    v.push_back(0);
    v.push_back(0);
    v.push_back(0);

    EXPECT_EQ(pt_bmp_decode(v.data(), 10, &img, test_pal), -1); /* truncated header */

    std::vector<uint8_t> bad = v;

    bad[0] = 'X';
    EXPECT_EQ(pt_bmp_decode(bad.data(), bad.size(), &img, test_pal), -1); /* bad magic */

    bad = bmp_header(2, 1, 16); /* 16 bits per pixel is not read */
    bad.resize(54 + 8, 0);
    EXPECT_EQ(pt_bmp_decode(bad.data(), bad.size(), &img, test_pal), -1);

    bad = bmp_header(2, 1, 8, 1); /* RLE compression is not read */
    put_pal(bad, 0xFF, 0xFF, 0xFF);
    bad.resize(62 + 4, 0);
    EXPECT_EQ(pt_bmp_decode(bad.data(), bad.size(), &img, test_pal), -1);

    bad = bmp_header(0, 1); /* no width */
    bad.resize(54 + 8, 0);
    EXPECT_EQ(pt_bmp_decode(bad.data(), bad.size(), &img, test_pal), -1);

    bad = bmp_header(2, 1); /* pixel data past the end of the file */
    bad.resize(54, 0);
    EXPECT_EQ(pt_bmp_decode(bad.data(), bad.size(), &img, test_pal), -1);
}

} // namespace

/* A picture wider than 4096 pixels, as New Picture makes one, is saved and read back. */
TEST(ImgEncode, AWidePictureRoundTrips)
{
    pt_image img = {};

    img.width  = 5000;
    img.height = 2;
    img.planes = 4;
    img.pixels = (uint8_t *)calloc((size_t)img.width * img.height, 1);
    ASSERT_NE(img.pixels, nullptr);
    img.pixels[4999] = 15;

    uint8_t *data = nullptr;
    size_t   size = 0;

    ASSERT_EQ(pt_img_encode(&img, &data, &size), 0);

    pt_image back = {};

    ASSERT_EQ(pt_img_decode(data, size, &back), 0);
    EXPECT_EQ(back.width, 5000);
    EXPECT_EQ(back.pixels[4999], 15);

    free(data);
    pt_img_free(&back);
    free(img.pixels);
}