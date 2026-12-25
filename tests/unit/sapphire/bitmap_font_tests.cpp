// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file bitmap_font_tests.cpp
 * @brief Unit tests for Sapphire's proportional bitmap fonts (D269): the .SBF file loader's validation and
 * the drawing and measuring of proportional text.
 */

#include <cstring>
#include <vector>

#include <gtest/gtest.h>

#include "sap_draw.h"

/** Compares two colours, for GoogleTest. Static: draw_tests.cpp defines the same operator for its own file. */
static bool operator==(const sap_colour &a, const sap_colour &b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

namespace
{

/** Appends a little-endian word to @p out. */
void put_u16(std::vector<uint8_t> &out, uint16_t v)
{
    out.push_back((uint8_t)(v & 0xFF));
    out.push_back((uint8_t)(v >> 8));
}

/** Appends a little-endian double word to @p out. */
void put_u32(std::vector<uint8_t> &out, uint32_t v)
{
    out.push_back((uint8_t)(v & 0xFF));
    out.push_back((uint8_t)((v >> 8) & 0xFF));
    out.push_back((uint8_t)((v >> 16) & 0xFF));
    out.push_back((uint8_t)(v >> 24));
}

/** A .SBF file in memory: two characters, 'A' 3 pixels wide and 'B' 2, in a cell 2 rows high, the atlas one
 *  byte a row. 'A' is the left column of both rows plus the top middle pixel; 'B' is the top row only. */
std::vector<uint8_t> make_sbf()
{
    std::vector<uint8_t> out;
    const char          name[] = "Test";

    out.insert(out.end(), {'S', 'B', 'F', '1'});
    put_u16(out, 1);      /* version */
    put_u16(out, 0);      /* flags */
    put_u16(out, 'A');    /* first */
    put_u16(out, 'B');    /* last */
    put_u16(out, 2);      /* cell_height */
    put_u16(out, 2);      /* baseline */
    put_u16(out, 2);      /* ascent */
    put_u16(out, 0);      /* descent */
    put_u16(out, 3);      /* max_width */
    put_u16(out, 1);      /* atlas_stride */
    put_u16(out, sizeof(name)); /* name_len */
    put_u16(out, 0);      /* reserved */
    put_u32(out, 2);      /* atlas_size: 1 byte a row, 2 rows */
    out.push_back(3);     /* widths: 'A' */
    out.push_back(2);     /* widths: 'B' */
    out.insert(out.end(), name, name + sizeof(name));
    out.push_back(0xF8);  /* atlas row 0: 'A' columns 0-2 set (111), 'B' columns 3-4 set (11) */
    out.push_back(0x80);  /* atlas row 1: 'A' column 0 set, 'B' clear */
    return out;
}

/** A small RGBA surface, its pitch wider than it, filled with a colour that no drawing uses. */
struct RgbaSurface
{
    static constexpr int pitch = 24 * 4, width = 16, height = 12;

    std::vector<uint8_t> pixels = std::vector<uint8_t>(pitch * height, 0x55);
    sap_surface          s;

    RgbaSurface() { sap_surface_init(&s, pixels.data(), pitch, width, height, SAP_PIXEL_RGBA); }

    sap_colour At(int x, int y) const
    {
        const uint8_t *p = &pixels[(size_t)y * pitch + (size_t)x * 4];
        return {p[0], p[1], p[2], p[3]};
    }

    int Count(sap_colour colour) const
    {
        int n = 0;

        for(int y = 0; y < height; y++)
            for(int x = 0; x < width; x++) n += At(x, y) == colour;

        return n;
    }
};

} // namespace

TEST(SapphireBitmapFont, LoadsAValidFile)
{
    std::vector<uint8_t> file = make_sbf();
    sap_bitmap_font      font;
    memset(&font, 0xAA, sizeof(font));

    ASSERT_TRUE(sap_bitmap_font_load(&font, file.data(), file.size()));
    EXPECT_EQ(font.height, 2);
    EXPECT_EQ(font.first, 'A');
    EXPECT_EQ(font.last, 'B');
    EXPECT_EQ(font.stride, 1);
    EXPECT_EQ(font.baseline, 2);
    ASSERT_NE(font.widths, nullptr);
    EXPECT_EQ(font.widths[0], 3);
    EXPECT_EQ(font.widths[1], 2);
    ASSERT_NE(font.glyphs, nullptr);
    EXPECT_EQ(font.glyphs[0], 0xF8);
    EXPECT_EQ(font.glyphs[1], 0x80);
    /* The font points into the file's bytes, copying nothing. */
    EXPECT_EQ(font.widths, file.data() + 32);
    EXPECT_EQ(font.glyphs, file.data() + 32 + 2 + 5);
}

TEST(SapphireBitmapFont, RefusesBadFilesWithoutTouchingTheFont)
{
    std::vector<uint8_t> good = make_sbf();
    sap_bitmap_font      font;

    auto refused = [&](std::vector<uint8_t> file) {
        memset(&font, 0xAA, sizeof(font));
        sap_bitmap_font before = font;
        EXPECT_FALSE(sap_bitmap_font_load(&font, file.data(), file.size()));
        EXPECT_EQ(memcmp(&font, &before, sizeof(font)), 0);
    };

    refused({});                                    /* Empty. */
    refused(std::vector<uint8_t>(31, 0));           /* Shorter than the header. */

    std::vector<uint8_t> bad = good;
    bad[0] = 'X';                                   /* Bad magic. */
    refused(bad);

    bad = good;
    bad[4] = 2;                                     /* Bad version. */
    refused(bad);

    bad = good;
    bad[6] = 1;                                     /* Nonzero flags. */
    refused(bad);

    bad = good;
    bad[8] = 'C';                                   /* first after last. */
    bad[9] = 0;
    refused(bad);

    bad = good;
    bad[10] = 0;                                    /* last beyond a byte. */
    bad[11] = 1;
    refused(bad);

    bad = good;
    bad[12] = 0;                                    /* Zero cell height. */
    bad[13] = 0;
    refused(bad);

    bad = good;
    bad[14] = 3;                                    /* Baseline below the cell. */
    refused(bad);

    bad = good;
    bad[24] = 0;                                    /* Empty name. */
    bad[25] = 0;
    refused(bad);

    bad = good;
    bad[32 + 2 + 4] = 'X';                          /* Name not NUL-terminated. */
    refused(bad);

    bad = good;
    bad[28] = 3;                                    /* Atlas size not stride * height. */
    refused(bad);

    bad = good;
    bad.resize(bad.size() - 1);                     /* Truncated atlas. */
    refused(bad);

    bad = good;
    bad[32] = 9;                                    /* Widths overflow the atlas's columns. */
    refused(bad);

    bad = good;
    bad[20] = 2;                                    /* max_width not the widths' maximum. */
    refused(bad);

    /* NULL arguments are refused too. */
    memset(&font, 0xAA, sizeof(font));
    EXPECT_FALSE(sap_bitmap_font_load(nullptr, good.data(), good.size()));
    EXPECT_FALSE(sap_bitmap_font_load(&font, nullptr, good.size()));
}

TEST(SapphireBitmapFont, DrawsProportionalText)
{
    std::vector<uint8_t> file = make_sbf();
    sap_bitmap_font      bitmap;
    sap_font             font{SAP_FONT_BITMAP, 2, &bitmap, nullptr};
    RgbaSurface          t;
    sap_colour           unset = {0x55, 0x55, 0x55, 0x55};
    sap_colour           none  = {0, 0, 0, 0};

    ASSERT_TRUE(sap_bitmap_font_load(&bitmap, file.data(), file.size()));

    /* "AB": 'A' advances 3 pixels, 'B' 2; the pen ends at 5. */
    EXPECT_EQ(sap_draw_text(&t.s, &font, 0, 0, "AB", 2, SAP_RED, none), 5);
    EXPECT_EQ(t.Count(SAP_RED), 6);               /* 'A': 3 + 1 pixels, 'B': 2. */
    EXPECT_EQ(t.At(0, 0), SAP_RED);                /* 'A' top left. */
    EXPECT_EQ(t.At(1, 0), SAP_RED);                /* 'A' top middle. */
    EXPECT_EQ(t.At(2, 0), SAP_RED);                /* 'A' top right. */
    EXPECT_EQ(t.At(0, 1), SAP_RED);                /* 'A' bottom left. */
    EXPECT_EQ(t.At(1, 1), unset);                  /* 'A' bottom middle: clear, transparent background. */
    EXPECT_EQ(t.At(3, 0), SAP_RED);                /* 'B' top left, right after 'A's 3 pixels. */
    EXPECT_EQ(t.At(4, 0), SAP_RED);                /* 'B' top right. */
    EXPECT_EQ(t.At(3, 1), unset);                  /* 'B' bottom row is clear. */
    EXPECT_EQ(t.At(5, 0), unset);                  /* Past the pen. */

    /* Characters outside the font's range are skipped, adding nothing. */
    RgbaSurface u;
    EXPECT_EQ(sap_draw_text(&u.s, &font, 0, 0, "aA", 2, SAP_RED, none), 3);
    EXPECT_EQ(u.Count(SAP_RED), 4);

    /* An opaque background fills the cells' clear pixels. */
    RgbaSurface v;
    sap_draw_text(&v.s, &font, 0, 0, "B", 1, SAP_RED, SAP_WHITE);
    EXPECT_EQ(v.Count(SAP_RED), 2);
    EXPECT_EQ(v.Count(SAP_WHITE), 2);              /* 'B's bottom row, 2 pixels. */
}

TEST(SapphireBitmapFont, MeasuresProportionalText)
{
    std::vector<uint8_t> file = make_sbf();
    sap_bitmap_font      bitmap;
    sap_font             font{SAP_FONT_BITMAP, 2, &bitmap, nullptr};
    int                  w = -1, h = -1;

    ASSERT_TRUE(sap_bitmap_font_load(&bitmap, file.data(), file.size()));

    sap_font_measure(&font, "AB", 2, &w, &h);
    EXPECT_EQ(w, 5);
    EXPECT_EQ(h, 2);

    sap_font_measure(&font, "aAbB", 4, &w, &h);   /* Out-of-range characters count nothing. */
    EXPECT_EQ(w, 5);
    EXPECT_EQ(h, 2);

    sap_font_measure(&font, "", 0, &w, &h);
    EXPECT_EQ(w, 0);
}

TEST(SapphireBitmapFont, FixedCellsStillDraw)
{
    /* A font without widths keeps the fixed 8-pixel cell path. */
    std::vector<uint8_t> glyphs(256 * 2, 0);
    glyphs['A' * 2]     = 0x80;
    glyphs['A' * 2 + 1] = 0x80;
    sap_bitmap_font bitmap{2, glyphs.data()};
    sap_font        font{SAP_FONT_BITMAP, 2, &bitmap, nullptr};
    RgbaSurface     t;
    sap_colour      none = {0, 0, 0, 0};

    EXPECT_EQ(sap_draw_text(&t.s, &font, 0, 0, "AA", 2, SAP_RED, none), 16);
    EXPECT_EQ(t.Count(SAP_RED), 4);

    int w = -1, h = -1;
    sap_font_measure(&font, "AA", 2, &w, &h);
    EXPECT_EQ(w, 16);
    EXPECT_EQ(h, 2);
}
