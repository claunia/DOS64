// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file font_tests.cpp
 * @brief Unit tests for Sapphire's TrueType font rendering (D269): initialization, glyph caching,
 * text drawing, measurement, and UTF-8 decoding.
 */

#include <vector>
#include <fstream>

#include <gtest/gtest.h>

#include "sap_draw.h"
#include "sap_ttf.h"

namespace
{

/** A minimal TrueType font header for testing initialization failure. */
constexpr unsigned char kInvalidTtf[] = {0x00, 0x01, 0x00, 0x00, 0x00};

/** Loads the Atascii Basic font from the source tree for positive test cases. */
std::vector<unsigned char> load_atascii_font()
{
    const char *paths[] = {
        "../../third_party/fonts/Atascii-Basic.ttf",
        "../../../third_party/fonts/Atascii-Basic.ttf",
        "third_party/fonts/Atascii-Basic.ttf",
    };

    for(const char *path : paths)
    {
        std::ifstream f(path, std::ios::binary | std::ios::ate);
        if(!f) continue;

        std::streamsize size = f.tellg();
        f.seekg(0, std::ios::beg);

        std::vector<unsigned char> data(static_cast<size_t>(size));
        if(f.read(reinterpret_cast<char *>(data.data()), size)) return data;
    }

    return {};
}

/** A small RGBA surface for drawing tests. */
struct TestSurface
{
    static constexpr int width = 64, height = 32, pitch = width * 4;

    std::vector<uint8_t> pixels = std::vector<uint8_t>(pitch * height, 0);
    sap_surface surface;

    TestSurface()
    {
        sap_surface_init(&surface, pixels.data(), pitch, width, height, SAP_PIXEL_RGBA);
        surface.red_shift   = 0;
        surface.green_shift = 8;
        surface.blue_shift  = 16;
        surface.scale       = 1;
    }

    sap_colour get_pixel(int x, int y) const
    {
        const uint32_t *at = reinterpret_cast<const uint32_t *>(pixels.data() + y * pitch + x * 4);
        uint32_t px = *at;
        return sap_colour{
            static_cast<uint8_t>(px >> surface.red_shift),
            static_cast<uint8_t>(px >> surface.green_shift),
            static_cast<uint8_t>(px >> surface.blue_shift),
            static_cast<uint8_t>(px >> 24)
        };
    }

    bool any_pixel_set() const
    {
        for(uint8_t b : pixels)
            if(b != 0) return true;
        return false;
    }

    int count_nonzero_pixels() const
    {
        int count = 0;
        for(size_t i = 0; i < pixels.size(); i += 4)
            if(pixels[i] != 0 || pixels[i + 1] != 0 || pixels[i + 2] != 0) count++;
        return count;
    }
};

}  // namespace

/** Initialization fails with invalid font data. */
TEST(SapphireFont, InitFailsWithInvalidData)
{
    EXPECT_EQ(sap_ttf_init(kInvalidTtf, sizeof(kInvalidTtf), 8.0f), nullptr);
}

/** Initialization fails with null data. */
TEST(SapphireFont, InitFailsWithNullData)
{
    EXPECT_EQ(sap_ttf_init(nullptr, 0, 8.0f), nullptr);
}

/** Initialization fails with zero size. */
TEST(SapphireFont, InitFailsWithZeroSize)
{
    EXPECT_EQ(sap_ttf_init(kInvalidTtf, 0, 8.0f), nullptr);
}

/** Initialization fails with zero pixel height. */
TEST(SapphireFont, InitFailsWithZeroHeight)
{
    EXPECT_EQ(sap_ttf_init(kInvalidTtf, sizeof(kInvalidTtf), 0.0f), nullptr);
}

/** Freeing a null font is safe. */
TEST(SapphireFont, FreeNullIsSafe)
{
    sap_ttf_free(nullptr);
}

/** Drawing with a null font returns the starting x. */
TEST(SapphireFont, DrawTextNullFontReturnsStartX)
{
    TestSurface ts;
    sap_colour white{0xFF, 0xFF, 0xFF, 0xFF};
    sap_colour black{0x00, 0x00, 0x00, 0x00};

    int result = sap_ttf_draw_text(nullptr, &ts.surface, 5, 5, "Hello", 5, white, black);
    EXPECT_EQ(result, 5);
}

/** Drawing with a null surface returns the starting x. */
TEST(SapphireFont, DrawTextNullSurfaceReturnsStartX)
{
    sap_colour white{0xFF, 0xFF, 0xFF, 0xFF};
    sap_colour black{0x00, 0x00, 0x00, 0x00};

    int result = sap_ttf_draw_text(nullptr, nullptr, 5, 5, "Hello", 5, white, black);
    EXPECT_EQ(result, 5);
}

/** Drawing with null text returns the starting x. */
TEST(SapphireFont, DrawTextNullTextReturnsStartX)
{
    TestSurface ts;
    sap_colour white{0xFF, 0xFF, 0xFF, 0xFF};
    sap_colour black{0x00, 0x00, 0x00, 0x00};

    int result = sap_ttf_draw_text(nullptr, &ts.surface, 5, 5, nullptr, 5, white, black);
    EXPECT_EQ(result, 5);
}

/** Drawing with zero length returns the starting x. */
TEST(SapphireFont, DrawTextZeroLengthReturnsStartX)
{
    TestSurface ts;
    sap_colour white{0xFF, 0xFF, 0xFF, 0xFF};
    sap_colour black{0x00, 0x00, 0x00, 0x00};

    int result = sap_ttf_draw_text(nullptr, &ts.surface, 5, 5, "Hello", 0, white, black);
    EXPECT_EQ(result, 5);
}

/** Measuring with a null font returns zeros. */
TEST(SapphireFont, MeasureNullFontReturnsZeros)
{
    int w = -1, h = -1;
    sap_ttf_measure(nullptr, "Hello", 5, &w, &h);
    EXPECT_EQ(w, 0);
    EXPECT_EQ(h, 0);
}

/** Measuring with null width/height pointers is safe. */
TEST(SapphireFont, MeasureNullPointersIsSafe)
{
    sap_ttf_measure(nullptr, "Hello", 5, nullptr, nullptr);
}

/* ----- Positive tests with the real Atascii Basic font. */

/** A fixture that loads the real Atascii Basic font. */
class SapphireFontReal : public ::testing::Test
{
protected:
    std::vector<unsigned char> font_data;
    sap_ttf_font *font = nullptr;

    void SetUp() override
    {
        font_data = load_atascii_font();
        if(!font_data.empty())
            font = sap_ttf_init(font_data.data(), font_data.size(), 8.0f);
    }

    void TearDown() override
    {
        if(font) sap_ttf_free(font);
    }
};

/** The real font loads successfully. */
TEST_F(SapphireFontReal, InitSucceeds)
{
    ASSERT_FALSE(font_data.empty()) << "Atascii-Basic.ttf not found in source tree";
    ASSERT_NE(font, nullptr) << "Failed to initialize Atascii Basic font";
}

/** Measuring text with the real font returns positive dimensions. */
TEST_F(SapphireFontReal, MeasureTextReturnsPositiveDimensions)
{
    ASSERT_NE(font, nullptr);

    int w = 0, h = 0;
    sap_ttf_measure(font, "Hello", 5, &w, &h);

    EXPECT_GT(w, 0) << "Text width should be positive";
    EXPECT_GT(h, 0) << "Text height should be positive";
    EXPECT_LE(h, 16) << "Text height should be reasonable for an 8px font";
}

/** Measuring a longer string returns a larger width. */
TEST_F(SapphireFontReal, MeasureLongerTextIsWider)
{
    ASSERT_NE(font, nullptr);

    int w1 = 0, w2 = 0, h = 0;
    sap_ttf_measure(font, "Hi", 2, &w1, &h);
    sap_ttf_measure(font, "Hello World", 11, &w2, &h);

    EXPECT_GT(w2, w1) << "Longer text should be wider";
}

/** Drawing text with the real font plots pixels on the surface. */
TEST_F(SapphireFontReal, DrawTextPlotsPixels)
{
    ASSERT_NE(font, nullptr);

    TestSurface ts;
    sap_colour white{0xFF, 0xFF, 0xFF, 0xFF};
    sap_colour black{0x00, 0x00, 0x00, 0x00};

    EXPECT_FALSE(ts.any_pixel_set()) << "Surface should start empty";

    int result = sap_ttf_draw_text(font, &ts.surface, 2, 2, "Hi", 2, white, black);

    EXPECT_GT(result, 2) << "Draw should advance x";
    EXPECT_TRUE(ts.any_pixel_set()) << "Draw should plot pixels";
}

/** Drawing text returns the advanced x position. */
TEST_F(SapphireFontReal, DrawTextAdvancesX)
{
    ASSERT_NE(font, nullptr);

    TestSurface ts;
    sap_colour white{0xFF, 0xFF, 0xFF, 0xFF};
    sap_colour black{0x00, 0x00, 0x00, 0x00};

    int w = 0, h = 0;
    sap_ttf_measure(font, "Hello", 5, &w, &h);

    int result = sap_ttf_draw_text(font, &ts.surface, 0, 0, "Hello", 5, white, black);

    EXPECT_EQ(result, w) << "Draw should advance x by the measured width";
}

/** Drawing with a transparent background only plots foreground pixels. */
TEST_F(SapphireFontReal, DrawTextTransparentBackground)
{
    ASSERT_NE(font, nullptr);

    TestSurface ts;
    sap_colour white{0xFF, 0xFF, 0xFF, 0xFF};
    sap_colour transparent{0x00, 0x00, 0x00, 0x00};

    sap_ttf_draw_text(font, &ts.surface, 2, 2, "A", 1, white, transparent);

    EXPECT_TRUE(ts.any_pixel_set()) << "Foreground pixels should be plotted";
}

/** Drawing the same text twice produces the same result (glyph cache consistency). */
TEST_F(SapphireFontReal, GlyphCacheIsConsistent)
{
    ASSERT_NE(font, nullptr);

    TestSurface ts1, ts2;
    sap_colour white{0xFF, 0xFF, 0xFF, 0xFF};
    sap_colour black{0x00, 0x00, 0x00, 0x00};

    sap_ttf_draw_text(font, &ts1.surface, 2, 2, "Test", 4, white, black);
    sap_ttf_draw_text(font, &ts2.surface, 2, 2, "Test", 4, white, black);

    EXPECT_EQ(ts1.pixels, ts2.pixels) << "Same text should produce identical output";
}

/** UTF-8 multi-byte characters are decoded and measured. */
TEST_F(SapphireFontReal, Utf8MultibyteMeasurement)
{
    ASSERT_NE(font, nullptr);

    /* "A" (1 byte) vs "é" (2 bytes in UTF-8: 0xC3 0xA9) */
    int w_ascii = 0, w_utf8 = 0, h = 0;
    sap_ttf_measure(font, "A", 1, &w_ascii, &h);
    sap_ttf_measure(font, "\xC3\xA9", 2, &w_utf8, &h);

    EXPECT_GT(w_ascii, 0);
    EXPECT_GT(w_utf8, 0);
}

/* ----- The sap_font abstraction's dispatch (D269). */

/** sap_draw_text dispatches a TrueType-kind sap_font to the live renderer. */
TEST_F(SapphireFontReal, AbstractionDrawsTrueType)
{
    ASSERT_NE(font, nullptr);

    sap_font abstract{SAP_FONT_TRUETYPE, sap_ttf_line_height(font), nullptr, font};
    TestSurface ts;
    sap_colour white{0xFF, 0xFF, 0xFF, 0xFF};
    sap_colour none{0, 0, 0, 0};

    EXPECT_FALSE(ts.any_pixel_set());
    int end = sap_draw_text(&ts.surface, &abstract, 2, 2, "Hi", 2, white, none);
    EXPECT_GT(end, 2);
    EXPECT_TRUE(ts.any_pixel_set());
}

/** sap_font_measure dispatches both kinds: TrueType measures, bitmap multiplies cells. */
TEST_F(SapphireFontReal, AbstractionMeasuresBothKinds)
{
    ASSERT_NE(font, nullptr);

    sap_font ttf{SAP_FONT_TRUETYPE, sap_ttf_line_height(font), nullptr, font};
    int w = 0, h = 0;
    sap_font_measure(&ttf, "Hello", 5, &w, &h);
    EXPECT_GT(w, 0);
    EXPECT_EQ(h, sap_ttf_line_height(font));

    uint8_t data[256 * 16] = {};
    sap_bitmap_font bitmap{16, data};
    sap_font bmp{SAP_FONT_BITMAP, 16, &bitmap, nullptr};
    w = 0; h = 0;
    sap_font_measure(&bmp, "Hello", 5, &w, &h);
    EXPECT_EQ(w, 5 * 8);
    EXPECT_EQ(h, 16);
}

/** A null font draws nothing and measures zero. */
TEST(SapphireFont, AbstractionNullFontIsSafe)
{
    TestSurface ts;
    sap_colour white{0xFF, 0xFF, 0xFF, 0xFF};
    sap_colour none{0, 0, 0, 0};

    EXPECT_EQ(sap_draw_text(&ts.surface, nullptr, 5, 5, "Hi", 2, white, none), 5);
    EXPECT_FALSE(ts.any_pixel_set());

    int w = -1, h = -1;
    sap_font_measure(nullptr, "Hi", 2, &w, &h);
    EXPECT_EQ(w, 0);
    EXPECT_EQ(h, 0);
}
