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

#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "sap_draw.h"
#include "sap_ttf.h"
#include "sap_gpos.h"

namespace
{

/** A minimal TrueType font header for testing initialization failure. */
constexpr unsigned char kInvalidTtf[] = {0x00, 0x01, 0x00, 0x00, 0x00};

/** Loads a font from third_party/fonts in the source tree for positive test cases. */
std::vector<unsigned char> load_font(const char *name)
{
    const std::string path = std::string(DOS64_SOURCE_DIR "/third_party/fonts/") + name;

    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if(!f) return {};

    std::streamsize size = f.tellg();
    f.seekg(0, std::ios::beg);

    std::vector<unsigned char> data(static_cast<size_t>(size));
    if(f.read(reinterpret_cast<char *>(data.data()), size)) return data;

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
        font_data = load_font("Atascii-Basic.ttf");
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

/* ----- Grey edges (D269): the glyph's coverage blends the foreground and the background. */

/** A fixture with the Arimo outline font at 16 pixels, whose rasterized glyphs have partial
 *  coverage pixels (Atascii Basic is a pixel font and hardly antialiases at 8). */
class SapphireFontGrey : public ::testing::Test
{
protected:
    std::vector<unsigned char> font_data;
    sap_ttf_font              *font = nullptr;

    void SetUp() override
    {
        font_data = load_font("Arimo-Regular.ttf");
        if(!font_data.empty())
            font = sap_ttf_init(font_data.data(), font_data.size(), 16.0f);
    }

    void TearDown() override
    {
        if(font) sap_ttf_free(font);
    }

    /** The number of pixels whose red channel lies strictly between @p lo and @p hi. */
    static int count_between(const TestSurface &ts, int lo, int hi)
    {
        int n = 0;
        for(int y = 0; y < TestSurface::height; y++)
            for(int x = 0; x < TestSurface::width; x++)
            {
                int r = ts.get_pixel(x, y).r;
                if(r > lo && r < hi) n++;
            }
        return n;
    }
};

TEST_F(SapphireFontGrey, EdgesBlendForegroundAndBackground)
{
    ASSERT_NE(font, nullptr);

    TestSurface ts;
    sap_colour  white{0xFF, 0xFF, 0xFF, 0xFF};
    sap_colour  black{0x00, 0x00, 0x00, 0xFF};

    sap_ttf_draw_text(font, &ts.surface, 2, 2, "A", 1, white, black);

    /* Some pixels are fully foreground, some fully background... */
    EXPECT_GT(ts.count_nonzero_pixels(), 0);
    /* ...and the edges are grey: strictly between the two. */
    EXPECT_GT(count_between(ts, 0x00, 0xFF), 0) << "no grey edge pixels between black and white";
}

TEST_F(SapphireFontGrey, TransparentBackgroundBlendsOverWhatIsThere)
{
    ASSERT_NE(font, nullptr);

    TestSurface ts;
    /* Fill the surface with blue first. */
    for(auto &px : ts.pixels)
        px = 0;
    for(size_t i = 0; i < ts.pixels.size(); i += 4)
    {
        ts.pixels[i + 0] = 0x00;
        ts.pixels[i + 1] = 0x00;
        ts.pixels[i + 2] = 0xAA;
        ts.pixels[i + 3] = 0xFF;
    }

    sap_colour white{0xFF, 0xFF, 0xFF, 0xFF};
    sap_colour none{0, 0, 0, 0};

    sap_ttf_draw_text(font, &ts.surface, 2, 2, "A", 1, white, none);

    /* Near-fully covered pixels are nearly white; the edges blend white over the blue, so their
     *  red channel is partial and their blue channel lies above the background's 0xAA. */
    bool found_core = false, found_edge = false;
    for(int y = 0; y < TestSurface::height; y++)
        for(int x = 0; x < TestSurface::width; x++)
        {
            sap_colour c = ts.get_pixel(x, y);
            if(c.r >= 0xE0 && c.g >= 0xE0 && c.b >= 0xE0) found_core = true;
            if(c.r > 0x00 && c.r < 0xFF && c.b > 0xAA && c.b < 0xFF) found_edge = true;
        }

    EXPECT_TRUE(found_core) << "no near-fully covered pixel";
    EXPECT_TRUE(found_edge) << "no grey edge pixel blended over the blue";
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

/* ----- The font table checker (D269): a corrupt font is refused before FreeType reads it. */

/** Big-endian writers for building and corrupting test fonts. */
static void put16be(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }

static void put32be(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/**
 * A minimal but structurally valid TrueType font built around an arbitrary glyf table: seven tables
 * (cmap, glyf, head, hhea, hmtx, loca, maxp), one glyph and one format-4 cmap subtable on platform 3,
 * encoding 1. The default glyph is empty.
 */
class MinimalTtf
{
public:
    /* The table data offsets, computed by the build. */
    size_t cmap, glyf, head, hhea, hmtx, loca, maxp;

    /** Directory record i is at 12 + i*16: tag, checksum, offset at +8, length at +12. */
    static constexpr size_t record(size_t i) { return 12 + i * 16; }

    std::vector<uint8_t> data;

    explicit MinimalTtf(std::vector<uint8_t> glyph_bytes = {})
    {
        /* Short loca entries count in twos, so the glyf table is padded to an even size. */
        if(glyph_bytes.size() & 1) glyph_bytes.push_back(0);

        data.assign(12 + 7 * 16, 0);  /* the offset table and the directory */

        cmap = append(36);
        glyf = append(glyph_bytes.size());
        head = append(54);
        hhea = append(36);
        hmtx = append(4);
        loca = append(4);
        maxp = append(32);

        uint8_t *d = data.data();

        put32be(d + 0, 0x00010000); /* sfnt version */
        put16be(d + 4, 7);          /* numTables */
        put16be(d + 6, 64);         /* searchRange */
        put16be(d + 8, 2);          /* entrySelector */
        put16be(d + 10, 48);        /* rangeShift */

        directory(d, 0, "cmap", cmap, 36);
        directory(d, 1, "glyf", glyf, glyph_bytes.size());
        directory(d, 2, "head", head, 54);
        directory(d, 3, "hhea", hhea, 36);
        directory(d, 4, "hmtx", hmtx, 4);
        directory(d, 5, "loca", loca, 4);
        directory(d, 6, "maxp", maxp, 32);

        build_cmap(d + cmap);
        if(!glyph_bytes.empty()) memcpy(d + glyf, glyph_bytes.data(), glyph_bytes.size());
        build_head(d + head);
        build_hhea(d + hhea);
        build_hmtx(d + hmtx);
        build_loca(d + loca, (uint16_t)(glyph_bytes.size() / 2));
        build_maxp(d + maxp);
    }

private:
    /** Appends a zeroed, 4-aligned table of @p size bytes and returns its offset. */
    size_t append(size_t size)
    {
        while(data.size() & 3) data.push_back(0);
        size_t off = data.size();
        data.resize(off + size, 0);
        return off;
    }

    static void directory(uint8_t *d, size_t i, const char tag[4], size_t off, size_t len)
    {
        memcpy(d + record(i), tag, 4);
        put32be(d + record(i) + 8, (uint32_t)off);
        put32be(d + record(i) + 12, (uint32_t)len);
    }

    static void build_cmap(uint8_t *c)
    {
        put16be(c + 0, 0);  /* version */
        put16be(c + 2, 1);  /* numTables */
        put16be(c + 4, 3);  /* platformID: Windows */
        put16be(c + 6, 1);  /* encodingID: Unicode BMP */
        put32be(c + 8, 12); /* subtable offset */

        /* A format 4 subtable with the single last segment. */
        put16be(c + 12, 4);     /* format */
        put16be(c + 14, 24);    /* length */
        put16be(c + 16, 0);     /* language */
        put16be(c + 18, 2);     /* segCountX2 */
        put16be(c + 20, 2);     /* searchRange */
        put16be(c + 22, 0);     /* entrySelector */
        put16be(c + 24, 0);     /* rangeShift */
        put16be(c + 26, 0xFFFF); /* endCount[0] */
        put16be(c + 28, 0);     /* reservedPad */
        put16be(c + 30, 0xFFFF); /* startCount[0] */
        put16be(c + 32, 1);     /* idDelta[0] */
        put16be(c + 34, 0);     /* idRangeOffset[0] */
    }

    static void build_head(uint8_t *h)
    {
        put32be(h + 0, 0x00010000);  /* version */
        put32be(h + 12, 0x5F0F3CF5); /* magic */
        put16be(h + 18, 1000);       /* unitsPerEm */
        put16be(h + 48, 2);          /* fontDirectionHint */
        put16be(h + 50, 0);          /* indexToLocFormat: short */
    }

    static void build_hhea(uint8_t *h)
    {
        put32be(h + 0, 0x00010000); /* version */
        put16be(h + 4, 800);        /* ascender */
        put16be(h + 6, (uint16_t)-200); /* descender */
        put16be(h + 34, 1);         /* numberOfHMetrics */
    }

    static void build_hmtx(uint8_t *m)
    {
        put16be(m + 0, 500); /* advanceWidth */
        put16be(m + 2, 0);   /* leftSideBearing */
    }

    static void build_loca(uint8_t *l, uint16_t glyph_end)
    {
        put16be(l + 0, 0);          /* glyph 0 starts at glyf 0 */
        put16be(l + 2, glyph_end);  /* and ends at the glyf table's size (short entries count in 2s) */
    }

    static void build_maxp(uint8_t *m)
    {
        put32be(m + 0, 0x00010000); /* version 1.0 */
        put16be(m + 4, 1);          /* numGlyphs */
    }
};

TEST(SapphireTtfCheck, AcceptsMinimalFont)
{
    MinimalTtf t;
    EXPECT_TRUE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, AcceptsRealFonts)
{
    for(const char *name : {"Atascii-Basic.ttf", "Arimo-Regular.ttf", "Tinos-Regular.ttf"})
    {
        std::vector<unsigned char> f = load_font(name);
        ASSERT_FALSE(f.empty()) << name;
        EXPECT_TRUE(sap_ttf_check(f.data(), f.size())) << name;
    }
}

TEST(SapphireTtfCheck, RejectsNullAndTiny)
{
    MinimalTtf t;
    EXPECT_FALSE(sap_ttf_check(nullptr, 0));
    EXPECT_FALSE(sap_ttf_check(t.data.data(), 0));
    EXPECT_FALSE(sap_ttf_check(t.data.data(), 11));
}

TEST(SapphireTtfCheck, RejectsBadSfntVersion)
{
    MinimalTtf t;
    put32be(t.data.data() + 0, 0xDEADBEEF);
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsZeroTables)
{
    MinimalTtf t;
    put16be(t.data.data() + 4, 0);
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsTruncatedDirectory)
{
    MinimalTtf t;
    EXPECT_FALSE(sap_ttf_check(t.data.data(), 100));
}

TEST(SapphireTtfCheck, RejectsTablePastTheEnd)
{
    MinimalTtf t;
    put32be(t.data.data() + MinimalTtf::record(0) + 8, 300); /* cmap at 300, 36 bytes: past the end */
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsTableInsideTheDirectory)
{
    MinimalTtf t;
    put32be(t.data.data() + MinimalTtf::record(0) + 8, 13);
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsMissingHead)
{
    MinimalTtf t;
    memcpy(t.data.data() + MinimalTtf::record(2), "xead", 4);
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsMissingOutlines)
{
    MinimalTtf t;
    memcpy(t.data.data() + MinimalTtf::record(1), "XLyf", 4); /* no glyf */
    memcpy(t.data.data() + MinimalTtf::record(5), "Xoca", 4); /* no loca, no CFF either */
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsBadHeadMagic)
{
    MinimalTtf t;
    put32be(t.data.data() + t.head + 12, 0);
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsBadUnitsPerEm)
{
    for(uint16_t v : {0, 8, 20000})
    {
        MinimalTtf t;
        put16be(t.data.data() + t.head + 18, v);
        EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size())) << v;
    }
}

TEST(SapphireTtfCheck, RejectsBadLocFormat)
{
    MinimalTtf t;
    put16be(t.data.data() + t.head + 50, 2);
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsShortHead)
{
    MinimalTtf t;
    put32be(t.data.data() + MinimalTtf::record(2) + 12, 40);
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsBadMaxpVersion)
{
    MinimalTtf t;
    put32be(t.data.data() + t.maxp, 0x00020000);
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsZeroGlyphs)
{
    MinimalTtf t;
    put16be(t.data.data() + t.maxp + 4, 0);
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsShortMaxp)
{
    MinimalTtf t;
    put32be(t.data.data() + MinimalTtf::record(6) + 12, 16);
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsBadHMetrics)
{
    for(uint16_t v : {0, 2}) /* 0, or more than the font's one glyph */
    {
        MinimalTtf t;
        put16be(t.data.data() + t.hhea + 34, v);
        EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size())) << v;
    }
}

TEST(SapphireTtfCheck, RejectsShortHmtx)
{
    MinimalTtf t;
    put32be(t.data.data() + MinimalTtf::record(4) + 12, 2);
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsShortLoca)
{
    MinimalTtf t;
    put32be(t.data.data() + MinimalTtf::record(5) + 12, 2);
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsLocaPastGlyf)
{
    MinimalTtf t;
    put16be(t.data.data() + t.loca + 2, 100); /* glyph 0 ends at glyf 200, past its 10 bytes */
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsLocaNotMonotonic)
{
    MinimalTtf t;
    put16be(t.data.data() + t.loca, 6); /* glyph 0 starts at 12, after its end at 10 */
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsBadCmapVersion)
{
    MinimalTtf t;
    put16be(t.data.data() + t.cmap, 1);
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsZeroCmapTables)
{
    MinimalTtf t;
    put16be(t.data.data() + t.cmap + 2, 0);
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsCmapSubtablePastTheEnd)
{
    MinimalTtf t;
    put32be(t.data.data() + t.cmap + 8, 1000);
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsSubtableLengthPastTheEnd)
{
    MinimalTtf t;
    put16be(t.data.data() + t.cmap + 14, 1000); /* the format 4 subtable's length */
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsOddSegCount)
{
    MinimalTtf t;
    put16be(t.data.data() + t.cmap + 18, 3); /* segCountX2 must be even */
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsNoUsableSubtable)
{
    MinimalTtf t;
    put16be(t.data.data() + t.cmap + 12, 99); /* a format the TrueType driver does not read */
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, InitRefusesACorruptFont)
{
    std::vector<unsigned char> f = load_font("Atascii-Basic.ttf");
    ASSERT_FALSE(f.empty());

    /* Truncated: the directory points past the end of the data. */
    EXPECT_EQ(sap_ttf_init(f.data(), f.size() / 2, 8.0f), nullptr);

    /* A bad sfnt version. */
    std::vector<unsigned char> bad = f;
    bad[0] = 0xFF;
    EXPECT_EQ(sap_ttf_init(bad.data(), bad.size(), 8.0f), nullptr);
}

/* ----- The glyph-level checks: a glyph's own data must be sound for the TrueType driver to walk. */

/** A simple glyph: one contour of three on-curve points with two-byte coordinates, no instructions. */
static std::vector<uint8_t> simple_glyph()
{
    std::vector<uint8_t> g(10 + 2 + 2 + 3 + 6 + 6, 0);  /* header, endpoint, ins, flags, x, y */

    put16be(g.data() + 0, 1);   /* numberOfContours */
    put16be(g.data() + 10, 2);  /* endPtsOfContours[0]: three points */
    put16be(g.data() + 12, 0);  /* instructionLength */
    g[14] = 0x01;
    g[15] = 0x01;               /* flags: on-curve, two-byte x and y */
    g[16] = 0x01;
    /* The x and y coordinates stay zero. */
    return g;
}

/** A composite glyph: one component with xy arguments in bytes, no scale, no further components. */
static std::vector<uint8_t> composite_glyph(uint16_t flags, uint16_t component)
{
    std::vector<uint8_t> g(10 + 4 + 2, 0);

    put16be(g.data() + 0, 0xFFFF);  /* numberOfContours -1: composite */
    put16be(g.data() + 10, flags);
    put16be(g.data() + 12, component);
    /* The two argument bytes stay zero. */
    return g;
}

TEST(SapphireTtfCheck, AcceptsSimpleGlyph)
{
    MinimalTtf t(simple_glyph());
    EXPECT_TRUE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsTruncatedGlyphHeader)
{
    MinimalTtf t(std::vector<uint8_t>(5, 0));  /* shorter than the ten-byte header */
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsEndpointsNotIncreasing)
{
    std::vector<uint8_t> g(10 + 4 + 2, 0);
    put16be(g.data() + 0, 2);   /* two contours */
    put16be(g.data() + 10, 5);  /* first endpoint */
    put16be(g.data() + 12, 3);  /* second, before the first */

    MinimalTtf t(g);
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsInstructionsPastGlyph)
{
    std::vector<uint8_t> g(10 + 2 + 2, 0);
    put16be(g.data() + 0, 1);
    put16be(g.data() + 10, 2);
    put16be(g.data() + 12, 0xFFFF);  /* instructionLength past the glyph */

    MinimalTtf t(g);
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsFlagsPastGlyph)
{
    std::vector<uint8_t> g(10 + 2 + 2 + 3, 0);
    put16be(g.data() + 0, 1);
    put16be(g.data() + 10, 100);  /* 101 points, but only three flag bytes */

    MinimalTtf t(g);
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

/* A collection's table offsets count from the start of the file, not from its font's offset table. */
TEST(SapphireTtfCheck, AcceptsACollection)
{
    MinimalTtf           t;
    std::vector<uint8_t> ttc(16, 0);

    memcpy(ttc.data(), "ttcf", 4);
    put32be(ttc.data() + 4, 0x00010000);
    put32be(ttc.data() + 8, 1);   /* numFonts */
    put32be(ttc.data() + 12, 16); /* the font's offset table follows the header */
    ttc.insert(ttc.end(), t.data.begin(), t.data.end());

    for(size_t i = 0; i < 7; i++)
    {
        uint8_t *rec = ttc.data() + 16 + MinimalTtf::record(i);
        uint32_t off = (uint32_t)rec[8] << 24 | (uint32_t)rec[9] << 16 | (uint32_t)rec[10] << 8 | rec[11];
        put32be(rec + 8, off + 16);
    }

    EXPECT_TRUE(sap_ttf_check(ttc.data(), ttc.size()));
}

TEST(SapphireTtfCheck, RejectsReservedFlagBits)
{
    std::vector<uint8_t> g(10 + 2 + 2 + 1, 0);
    put16be(g.data() + 0, 1);
    put16be(g.data() + 10, 0);  /* one point */
    g[14] = 0x81;               /* the reserved bit set */

    MinimalTtf t(g);
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

/* OVERLAP_SIMPLE, bit 6 of a simple glyph's first flag, is a valid flag: fonts cut from variable ones carry it. */
TEST(SapphireTtfCheck, AcceptsTheOverlapSimpleFlag)
{
    std::vector<uint8_t> g = simple_glyph();
    g[14] = 0x41;

    MinimalTtf t(g);
    EXPECT_TRUE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsCoordinatesPastGlyph)
{
    std::vector<uint8_t> g(10 + 2 + 2 + 1, 0);
    put16be(g.data() + 0, 1);
    put16be(g.data() + 10, 0);  /* one point */
    g[14] = 0x01;               /* on-curve, two-byte x and y: four coordinate bytes, none present */

    MinimalTtf t(g);
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsCompositeCycle)
{
    MinimalTtf t(composite_glyph(0x0002, 0));  /* xy arguments in bytes; the component is the glyph itself */
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsCompositeBadComponent)
{
    MinimalTtf t(composite_glyph(0x0002, 7));  /* the font has one glyph */
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsCompositePointMatched)
{
    MinimalTtf t(composite_glyph(0x0000, 0));  /* the arguments are not xy values */
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsCompositeTruncated)
{
    std::vector<uint8_t> g(12, 0);
    put16be(g.data() + 0, 0xFFFF);  /* composite, but only two of the four component header bytes */

    MinimalTtf t(g);
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

/* ----- The format 4 cmap subtable's own consistency. */

TEST(SapphireTtfCheck, RejectsBadSearchRange)
{
    MinimalTtf t;
    put16be(t.data.data() + t.cmap + 12 + 8, 4);  /* searchRange: one segment needs 2 */
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsBadEntrySelector)
{
    MinimalTtf t;
    put16be(t.data.data() + t.cmap + 12 + 10, 5);  /* entrySelector: one segment needs 0 */
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsBadRangeShift)
{
    MinimalTtf t;
    put16be(t.data.data() + t.cmap + 12 + 12, 2);  /* rangeShift must be segCountX2 - searchRange = 0 */
    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

TEST(SapphireTtfCheck, RejectsGlyphIdArrayPastSubtable)
{
    MinimalTtf t;
    uint8_t *d = t.data.data();

    /* The single segment maps 'A'..'Z' through a glyphIdArray far past the subtable. */
    put16be(d + t.cmap + 12 + 14, 0x005A);  /* endCount[0] */
    put16be(d + t.cmap + 12 + 18, 0x0041);  /* startCount[0] */
    put16be(d + t.cmap + 12 + 22, 0xFF00);  /* idRangeOffset[0] */

    EXPECT_FALSE(sap_ttf_check(t.data.data(), t.data.size()));
}

/* ----- GPOS kerning (D269). */

/** Builds a minimal GPOS table whose single 'kern' feature has one PairPos format 1 subtable:
 *  the pair (1,2) adjusts the advance by -100, the pair (2,1) by 50. */
static std::vector<uint8_t> build_gpos_format1()
{
    std::vector<uint8_t> d(76, 0);
    uint8_t             *p = d.data();

    put16be(p + 0, 1);   /* major version */
    put16be(p + 4, 10);  /* scriptListOffset (not modelled) */
    put16be(p + 6, 12);  /* featureListOffset */
    put16be(p + 8, 26);  /* lookupListOffset */

    put16be(p + 12, 1);  /* featureCount */
    memcpy(p + 14, "kern", 4);
    put16be(p + 18, 8);  /* the feature table at 12 + 8 = 20 */

    put16be(p + 22, 1);  /* lookupIndexCount */
    put16be(p + 24, 0);  /* lookupListIndices[0] */

    put16be(p + 26, 1);  /* lookupCount */
    put16be(p + 28, 4);  /* the lookup at 26 + 4 = 30 */

    put16be(p + 30, 2);  /* lookupType: pair positioning */
    put16be(p + 34, 1);  /* subTableCount */
    put16be(p + 36, 8);  /* the subtable at 30 + 8 = 38 */

    put16be(p + 38, 1);  /* posFormat 1 */
    put16be(p + 40, 30); /* the coverage at 38 + 30 = 68 */
    put16be(p + 42, 4);  /* valueFormat1: xAdvance */
    put16be(p + 46, 2);  /* pairSetCount */
    put16be(p + 48, 18); /* pairSet0 at 38 + 18 = 56 */
    put16be(p + 50, 24); /* pairSet1 at 38 + 24 = 62 */

    put16be(p + 56, 1);              /* pairValueCount */
    put16be(p + 58, 2);              /* secondGlyph */
    put16be(p + 60, (uint16_t)-100); /* xAdvance */

    put16be(p + 62, 1);
    put16be(p + 64, 1);
    put16be(p + 66, 50);

    put16be(p + 68, 1);  /* coverage format 1 */
    put16be(p + 70, 2);  /* glyphCount */
    put16be(p + 72, 1);
    put16be(p + 74, 2);

    return d;
}

/** Builds a minimal GPOS table whose 'kern' feature has one PairPos format 2 subtable: glyphs 1
 *  and 2 are class 1 on both sides, and the class pair (1,1) adjusts the advance by -80; the subtable
 *  covers the first glyphs @p covered. */
static std::vector<uint8_t> build_gpos_format2(std::vector<uint16_t> covered = {1, 2})
{
    std::vector<uint8_t> d(96 + 4 + 2 * covered.size(), 0);
    uint8_t             *p = d.data();

    put16be(p + 0, 1);
    put16be(p + 4, 10);
    put16be(p + 6, 12);
    put16be(p + 8, 26);

    put16be(p + 12, 1);
    memcpy(p + 14, "kern", 4);
    put16be(p + 18, 8);

    put16be(p + 22, 1);
    put16be(p + 24, 0);

    put16be(p + 26, 1);
    put16be(p + 28, 4);

    put16be(p + 30, 2);
    put16be(p + 34, 1);
    put16be(p + 36, 8);

    put16be(p + 38, 2);  /* posFormat 2 */
    put16be(p + 40, 58); /* the coverage at 38 + 58 = 96 */
    put16be(p + 42, 4);  /* valueFormat1: xAdvance */
    put16be(p + 46, 38); /* classDef1 at 38 + 38 = 76 */
    put16be(p + 48, 48); /* classDef2 at 38 + 48 = 86 */
    put16be(p + 50, 2);  /* class1Count */
    put16be(p + 52, 2);  /* class2Count */

    /* The class matrix at 54: four value records of two bytes; only (class 1, class 1) kerns. */
    put16be(p + 60, (uint16_t)-80);

    put16be(p + 76, 1);  /* classDef1 format 1 */
    put16be(p + 78, 1);  /* startGlyph */
    put16be(p + 80, 2);  /* glyphCount */
    put16be(p + 82, 1);  /* class of glyph 1 */
    put16be(p + 84, 1);  /* class of glyph 2 */

    put16be(p + 86, 2);  /* classDef2 format 2 */
    put16be(p + 88, 1);  /* rangeCount */
    put16be(p + 90, 1);  /* range first */
    put16be(p + 92, 2);  /* range last */
    put16be(p + 94, 1);  /* range class */

    put16be(p + 96, 1);  /* coverage format 1 */
    put16be(p + 98, (uint16_t)covered.size());
    for(size_t i = 0; i < covered.size(); i++) put16be(p + 100 + 2 * i, covered[i]);

    return d;
}

/** Builds a GPOS table whose 'kern' lookup has two subtables: a PairPos format 1 one, where the pair (1,2) adjusts
 *  the advance by -100, and after it a format 2 one covering glyphs 1 and 2, both class 1 on both sides, where the
 *  class pair (1,1) adjusts it by -80. */
static std::vector<uint8_t> build_gpos_two_subtables()
{
    std::vector<uint8_t> d(116, 0);
    uint8_t             *p = d.data();

    put16be(p + 0, 1);
    put16be(p + 4, 10);
    put16be(p + 6, 12);
    put16be(p + 8, 26);

    put16be(p + 12, 1);
    memcpy(p + 14, "kern", 4);
    put16be(p + 18, 8);
    put16be(p + 22, 1);
    put16be(p + 24, 0);

    put16be(p + 26, 1);
    put16be(p + 28, 4);  /* the lookup at 30 */
    put16be(p + 30, 2);
    put16be(p + 34, 2);  /* subTableCount */
    put16be(p + 36, 10); /* format 1 at 40 */
    put16be(p + 38, 34); /* format 2 at 64 */

    put16be(p + 40, 1);
    put16be(p + 42, 18); /* the coverage at 58 */
    put16be(p + 44, 4);
    put16be(p + 48, 1);
    put16be(p + 50, 12); /* the pair set at 52 */
    put16be(p + 52, 1);
    put16be(p + 54, 2);
    put16be(p + 56, (uint16_t)-100);
    put16be(p + 58, 1);
    put16be(p + 60, 1);
    put16be(p + 62, 1);  /* covers glyph 1 */

    put16be(p + 64, 2);
    put16be(p + 66, 44); /* the coverage at 108 */
    put16be(p + 68, 4);
    put16be(p + 72, 24); /* classDef1 at 88 */
    put16be(p + 74, 34); /* classDef2 at 98 */
    put16be(p + 76, 2);
    put16be(p + 78, 2);
    put16be(p + 86, (uint16_t)-80);

    for(int cd = 88; cd <= 98; cd += 10)
    {
        put16be(p + cd, 2);
        put16be(p + cd + 2, 1);
        put16be(p + cd + 4, 1);
        put16be(p + cd + 6, 2);
        put16be(p + cd + 8, 1);
    }

    put16be(p + 108, 1);
    put16be(p + 110, 2);
    put16be(p + 112, 1);
    put16be(p + 114, 2);

    return d;
}

TEST(SapphireGpos, ParsesFormat1Pairs)
{
    std::vector<uint8_t> d = build_gpos_format1();
    sap_gpos            *g = sap_gpos_parse(d.data(), d.size());
    ASSERT_NE(g, nullptr);

    EXPECT_EQ(sap_gpos_kern(g, 1, 2), -100);
    EXPECT_EQ(sap_gpos_kern(g, 2, 1), 50);
    EXPECT_EQ(sap_gpos_kern(g, 1, 1), 0);
    EXPECT_EQ(sap_gpos_kern(g, 3, 4), 0);

    sap_gpos_free(g);
}

TEST(SapphireGpos, ParsesFormat2Classes)
{
    std::vector<uint8_t> d = build_gpos_format2();
    sap_gpos            *g = sap_gpos_parse(d.data(), d.size());
    ASSERT_NE(g, nullptr);

    EXPECT_EQ(sap_gpos_kern(g, 1, 2), -80);
    EXPECT_EQ(sap_gpos_kern(g, 2, 1), -80);
    EXPECT_EQ(sap_gpos_kern(g, 5, 5), 0);  /* glyph 5 is in no class: class 0, which does not kern */

    sap_gpos_free(g);
}

/* A class subtable kerns only the first glyphs its coverage holds, though the others are in class 0. */
TEST(SapphireGpos, ClassKerningKeepsToItsCoverage)
{
    std::vector<uint8_t> d = build_gpos_format2({1});
    sap_gpos            *g = sap_gpos_parse(d.data(), d.size());
    ASSERT_NE(g, nullptr);

    EXPECT_EQ(sap_gpos_kern(g, 1, 2), -80);
    EXPECT_EQ(sap_gpos_kern(g, 2, 1), 0);

    sap_gpos_free(g);
}

/* A lookup stops at the first subtable that matches: a pair of its own, or a first glyph its classes cover. */
TEST(SapphireGpos, ALookupAppliesItsFirstMatchingSubtableOnly)
{
    std::vector<uint8_t> d = build_gpos_two_subtables();
    sap_gpos            *g = sap_gpos_parse(d.data(), d.size());
    ASSERT_NE(g, nullptr);

    EXPECT_EQ(sap_gpos_kern(g, 1, 2), -100); /* The pair: the classes after it do not add. */
    EXPECT_EQ(sap_gpos_kern(g, 1, 1), -80);  /* Glyph 1 is covered, but not the pair: on to the classes. */
    EXPECT_EQ(sap_gpos_kern(g, 2, 1), -80);

    sap_gpos_free(g);
}

TEST(SapphireGpos, RefusesMalformedTables)
{
    std::vector<uint8_t> d = build_gpos_format1();

    EXPECT_EQ(sap_gpos_parse(nullptr, 0), nullptr);
    EXPECT_EQ(sap_gpos_parse(d.data(), 5), nullptr);
    EXPECT_EQ(sap_gpos_parse(d.data(), d.size() - 10), nullptr);  /* truncated: records past the end */

    std::vector<uint8_t> bad = d;
    put16be(bad.data() + 0, 2);  /* a version the parser does not read */
    EXPECT_EQ(sap_gpos_parse(bad.data(), bad.size()), nullptr);

    sap_gpos_free(nullptr);
}

/** A fixture with the Arimo outline font at 16 pixels, which carries GPOS kerning. */
class SapphireFontKern : public ::testing::Test
{
protected:
    std::vector<unsigned char> font_data;
    sap_ttf_font              *font = nullptr;

    void SetUp() override
    {
        font_data = load_font("Arimo-Regular.ttf");
        if(!font_data.empty())
            font = sap_ttf_init(font_data.data(), font_data.size(), 16.0f);
    }

    void TearDown() override
    {
        if(font) sap_ttf_free(font);
    }
};

TEST_F(SapphireFontKern, KernPairsTightenTheAdvance)
{
    ASSERT_NE(font, nullptr);

    int wA = 0, wV = 0, wAV = 0, h = 0;
    sap_ttf_measure(font, "A", 1, &wA, &h);
    sap_ttf_measure(font, "V", 1, &wV, &h);
    sap_ttf_measure(font, "AV", 2, &wAV, &h);

    EXPECT_LT(wAV, wA + wV) << "Arimo kerns A+V by -152 font units";
}

TEST_F(SapphireFontKern, UnkernedPairsKeepTheirAdvances)
{
    ASSERT_NE(font, nullptr);

    int wA = 0, wAA = 0, h = 0;
    sap_ttf_measure(font, "A", 1, &wA, &h);
    sap_ttf_measure(font, "AA", 2, &wAA, &h);

    EXPECT_EQ(wAA, 2 * wA) << "Arimo does not kern A+A";
}

TEST_F(SapphireFontKern, DrawAdvancesByTheMeasuredWidth)
{
    ASSERT_NE(font, nullptr);

    TestSurface ts;
    sap_colour  white{0xFF, 0xFF, 0xFF, 0xFF};
    sap_colour  none{0, 0, 0, 0};

    int w = 0, h = 0;
    sap_ttf_measure(font, "AV", 2, &w, &h);

    int end = sap_ttf_draw_text(font, &ts.surface, 0, 0, "AV", 2, white, none);
    EXPECT_EQ(end, w) << "the draw and the measure apply the same kerning";
}

TEST_F(SapphireFontKern, NoKerningWithoutGpos)
{
    /* Atascii Basic carries no GPOS table: pairs keep their plain advances. */
    std::vector<unsigned char> data = load_font("Atascii-Basic.ttf");
    ASSERT_FALSE(data.empty());

    sap_ttf_font *f = sap_ttf_init(data.data(), data.size(), 8.0f);
    ASSERT_NE(f, nullptr);

    int wA = 0, wV = 0, wAV = 0, h = 0;
    sap_ttf_measure(f, "A", 1, &wA, &h);
    sap_ttf_measure(f, "V", 1, &wV, &h);
    sap_ttf_measure(f, "AV", 2, &wAV, &h);

    EXPECT_EQ(wAV, wA + wV);

    sap_ttf_free(f);
}

/* ----- The text effects (D269) on an outline font. */

/** A fixture with the Arimo outline font at 16 pixels; the surface starts zeroed and the text is
 *  drawn in opaque white over a transparent background, so a pixel is ink exactly when its red
 *  channel is non-zero. */
class SapphireFontEffects : public ::testing::Test
{
protected:
    std::vector<unsigned char> font_data;
    sap_ttf_font              *font = nullptr;

    void SetUp() override
    {
        font_data = load_font("Arimo-Regular.ttf");
        if(!font_data.empty())
            font = sap_ttf_init(font_data.data(), font_data.size(), 16.0f);
    }

    void TearDown() override
    {
        if(font) sap_ttf_free(font);
    }

    static sap_colour white() { return sap_colour{0xFF, 0xFF, 0xFF, 0xFF}; }
    static sap_colour none()  { return sap_colour{0, 0, 0, 0}; }

    /** The number of ink pixels (red channel non-zero). */
    static int ink_count(const TestSurface &ts)
    {
        int n = 0;
        for(int y = 0; y < TestSurface::height; y++)
            for(int x = 0; x < TestSurface::width; x++)
                if(ts.get_pixel(x, y).r != 0) n++;
        return n;
    }

    /** The first row holding ink, or -1. */
    static int topmost_ink_row(const TestSurface &ts)
    {
        for(int y = 0; y < TestSurface::height; y++)
            for(int x = 0; x < TestSurface::width; x++)
                if(ts.get_pixel(x, y).r != 0) return y;
        return -1;
    }

    /** The leftmost ink pixel's x in @p row, or -1. */
    static int leftmost_ink_in_row(const TestSurface &ts, int row)
    {
        for(int x = 0; x < TestSurface::width; x++)
            if(ts.get_pixel(x, row).r != 0) return x;
        return -1;
    }
};

TEST_F(SapphireFontEffects, BoldWidensThePenAndThickensTheInk)
{
    ASSERT_NE(font, nullptr);

    TestSurface   plain, bold;
    sap_text_attr attr{SAP_TEXT_BOLD};

    int plain_end = sap_ttf_draw_text(font, &plain.surface, 2, 2, "A", 1, white(), none());
    int bold_end  = sap_ttf_draw_text_ex(font, &bold.surface, 2, 2, "A", 1, white(), none(), &attr);

    EXPECT_EQ(bold_end, plain_end + 1) << "bold adds one pixel of advance a character";
    EXPECT_GT(ink_count(bold), ink_count(plain)) << "every ink pixel is also plotted one to the right";
}

TEST_F(SapphireFontEffects, ItalicShiftsTheUpperRowsRight)
{
    ASSERT_NE(font, nullptr);

    TestSurface   plain, italic;
    sap_text_attr attr{SAP_TEXT_ITALIC};

    sap_ttf_draw_text(font, &plain.surface, 2, 2, "A", 1, white(), none());
    int end = sap_ttf_draw_text_ex(font, &italic.surface, 2, 2, "A", 1, white(), none(), &attr);

    int w = 0, h = 0;
    sap_ttf_measure(font, "A", 1, &w, &h);

    int plain_top  = topmost_ink_row(plain);
    int italic_top = topmost_ink_row(italic);
    ASSERT_GE(plain_top, 0);
    EXPECT_EQ(italic_top, plain_top) << "italic moves ink sideways, not up or down";
    EXPECT_EQ(end, 2 + w) << "italic does not change the advance";
    EXPECT_GT(leftmost_ink_in_row(italic, plain_top), leftmost_ink_in_row(plain, plain_top))
        << "the top row shifts right";
}

/* Italic slants the line, not each glyph: a hyphen, short and above the baseline, shifts as much as a tall glyph's
 * rows at its height do, not by its own bitmap's height. */
TEST_F(SapphireFontEffects, ItalicShiftsAShortGlyphByItsHeightInTheLine)
{
    ASSERT_NE(font, nullptr);

    TestSurface   plain, italic;
    sap_text_attr attr{SAP_TEXT_ITALIC};

    sap_ttf_draw_text(font, &plain.surface, 2, 2, "-", 1, white(), none());
    sap_ttf_draw_text_ex(font, &italic.surface, 2, 2, "-", 1, white(), none(), &attr);

    int row = topmost_ink_row(plain);
    ASSERT_GE(row, 0);
    EXPECT_GT(leftmost_ink_in_row(italic, row), leftmost_ink_in_row(plain, row));
}

TEST_F(SapphireFontEffects, LightThinsTheInk)
{
    ASSERT_NE(font, nullptr);

    TestSurface   plain, light;
    sap_text_attr attr{SAP_TEXT_LIGHT};

    sap_ttf_draw_text(font, &plain.surface, 2, 2, "A", 1, white(), none());
    sap_ttf_draw_text_ex(font, &light.surface, 2, 2, "A", 1, white(), none(), &attr);

    EXPECT_LT(ink_count(light), ink_count(plain)) << "only every other ink pixel is plotted";
    EXPECT_GT(ink_count(light), 0);
}

TEST_F(SapphireFontEffects, OutlinedHollowsTheInk)
{
    /* At 32 pixels the strokes are thick enough to have interior pixels, which the outline drops. */
    std::vector<unsigned char> data = load_font("Arimo-Regular.ttf");
    ASSERT_FALSE(data.empty());
    sap_ttf_font *big = sap_ttf_init(data.data(), data.size(), 32.0f);
    ASSERT_NE(big, nullptr);

    TestSurface   plain, outlined;
    sap_text_attr attr{SAP_TEXT_OUTLINED};

    sap_ttf_draw_text(big, &plain.surface, 2, 0, "A", 1, white(), none());
    sap_ttf_draw_text_ex(big, &outlined.surface, 2, 0, "A", 1, white(), none(), &attr);

    EXPECT_LT(ink_count(outlined), ink_count(plain)) << "the interior pixels are hollowed out";
    EXPECT_GT(ink_count(outlined), 0) << "the edges remain";

    sap_ttf_free(big);
}

TEST_F(SapphireFontEffects, UnderlinedDrawsALineUnderTheText)
{
    ASSERT_NE(font, nullptr);

    TestSurface   ts;
    sap_text_attr attr{SAP_TEXT_UNDERLINED};

    int w = 0, h = 0;
    sap_ttf_measure(font, "A", 1, &w, &h);

    int end = sap_ttf_draw_text_ex(font, &ts.surface, 2, 2, "A", 1, white(), none(), &attr);

    /* The line sits on the cell's last row (the height the measure returns), from the text's
     *  start to the pen's end. */
    int row = 2 + h - 1;
    EXPECT_EQ(end, 2 + w);
    for(int x = 2; x < 2 + w; x++)
        EXPECT_NE(ts.get_pixel(x, row).r, 0) << "gap in the underline at x=" << x;
    EXPECT_EQ(ts.get_pixel(2 + w, row).r, 0) << "the line stops at the pen's end";
}

TEST_F(SapphireFontEffects, MeasureExIncludesTheEffects)
{
    ASSERT_NE(font, nullptr);

    int w_plain = 0, h_plain = 0, w = 0, h = 0;
    sap_ttf_measure(font, "AA", 2, &w_plain, &h_plain);

    sap_text_attr bold{SAP_TEXT_BOLD};
    sap_ttf_measure_ex(font, "AA", 2, &w, &h, &bold);
    EXPECT_EQ(w, w_plain + 2) << "bold adds one pixel of advance a character";
    EXPECT_EQ(h, h_plain);

    sap_text_attr italic{SAP_TEXT_ITALIC};
    sap_ttf_measure_ex(font, "AA", 2, &w, &h, &italic);
    EXPECT_EQ(w, w_plain + (h_plain - 1) / 4) << "italic adds the top row's shear";

    sap_text_attr no_effects{0};
    sap_ttf_measure_ex(font, "AA", 2, &w, &h, &no_effects);
    EXPECT_EQ(w, w_plain) << "no effects measure as the plain call";

    sap_ttf_measure_ex(font, "AA", 2, &w, &h, nullptr);
    EXPECT_EQ(w, w_plain) << "a null attribute measures as the plain call";
}

/* ----- The right-angle rotations (D269) on an outline font. */

class SapphireFontRotation : public ::testing::Test
{
protected:
    std::vector<unsigned char> font_data;
    sap_ttf_font              *font = nullptr;

    void SetUp() override
    {
        font_data = load_font("Arimo-Regular.ttf");
        if(!font_data.empty())
            font = sap_ttf_init(font_data.data(), font_data.size(), 16.0f);
    }

    void TearDown() override
    {
        if(font) sap_ttf_free(font);
    }

    static sap_colour white() { return sap_colour{0xFF, 0xFF, 0xFF, 0xFF}; }
    static sap_colour none()  { return sap_colour{0, 0, 0, 0}; }

    static int ink_count(const TestSurface &ts)
    {
        int n = 0;
        for(int y = 0; y < TestSurface::height; y++)
            for(int x = 0; x < TestSurface::width; x++)
                if(ts.get_pixel(x, y).r != 0) n++;
        return n;
    }
};

TEST_F(SapphireFontRotation, MeasureExSwapsTheBlockDimensions)
{
    ASSERT_NE(font, nullptr);

    int w0 = 0, h0 = 0, w = 0, h = 0;
    sap_ttf_measure(font, "A", 1, &w0, &h0);

    sap_text_attr r90{0, SAP_TEXT_ROTATE_90};
    sap_ttf_measure_ex(font, "A", 1, &w, &h, &r90);
    EXPECT_EQ(w, h0) << "a quarter turn swaps the block's width and height";
    EXPECT_EQ(h, w0);

    sap_text_attr r180{0, SAP_TEXT_ROTATE_180};
    sap_ttf_measure_ex(font, "A", 1, &w, &h, &r180);
    EXPECT_EQ(w, w0);
    EXPECT_EQ(h, h0);

    sap_text_attr r270{0, SAP_TEXT_ROTATE_270};
    sap_ttf_measure_ex(font, "A", 1, &w, &h, &r270);
    EXPECT_EQ(w, h0);
    EXPECT_EQ(h, w0);
}

TEST_F(SapphireFontRotation, RotationPreservesTheInk)
{
    ASSERT_NE(font, nullptr);

    int w0 = 0, h0 = 0;
    sap_ttf_measure(font, "A", 1, &w0, &h0);

    TestSurface plain;
    sap_ttf_draw_text(font, &plain.surface, 2, 2, "A", 1, white(), none());
    int plain_ink = ink_count(plain);
    ASSERT_GT(plain_ink, 0);

    struct
    {
        unsigned rotation;
        int      bw, bh;  /* the rotated block's width and height */
    } cases[3] = {
        {SAP_TEXT_ROTATE_90, h0, w0},
        {SAP_TEXT_ROTATE_180, w0, h0},
        {SAP_TEXT_ROTATE_270, h0, w0},
    };

    for(const auto &c : cases)
    {
        TestSurface   ts;
        sap_text_attr attr{0, c.rotation};

        int end = sap_ttf_draw_text_ex(font, &ts.surface, 2, 2, "A", 1, white(), none(), &attr);

        EXPECT_EQ(ink_count(ts), plain_ink) << "rotation moves ink, it does not lose it";
        EXPECT_EQ(end, 2 + c.bw) << "the x past the rotated block's right edge";

        /* Every ink pixel lies inside the measured block. */
        for(int y = 0; y < TestSurface::height; y++)
            for(int x = 0; x < TestSurface::width; x++)
                if(ts.get_pixel(x, y).r != 0)
                {
                    EXPECT_GE(x, 2);
                    EXPECT_LT(x, 2 + c.bw);
                    EXPECT_GE(y, 2);
                    EXPECT_LT(y, 2 + c.bh);
                }
    }
}

TEST_F(SapphireFontRotation, Rotate180MirrorsThePlainDraw)
{
    ASSERT_NE(font, nullptr);

    int w0 = 0, h0 = 0;
    sap_ttf_measure(font, "A", 1, &w0, &h0);

    TestSurface plain, rotated;
    sap_ttf_draw_text(font, &plain.surface, 2, 2, "A", 1, white(), none());

    sap_text_attr attr{0, SAP_TEXT_ROTATE_180};
    sap_ttf_draw_text_ex(font, &rotated.surface, 2, 2, "A", 1, white(), none(), &attr);

    /* A half turn maps the block offset (dx, dy) to (a-1-dx, h-1-dy): the plain image mirrored
     *  both ways within the block, pixel for pixel, coverage included. */
    for(int y = 0; y < TestSurface::height; y++)
        for(int x = 0; x < TestSurface::width; x++)
        {
            sap_colour p = plain.get_pixel(x, y);

            if(p.r == 0) continue;

            int mx = 2 + (w0 - 1) - (x - 2);
            int my = 2 + (h0 - 1) - (y - 2);

            ASSERT_GE(mx, 0);
            ASSERT_LT(mx, TestSurface::width);
            ASSERT_GE(my, 0);
            ASSERT_LT(my, TestSurface::height);

            sap_colour r = rotated.get_pixel(mx, my);

            EXPECT_EQ(r.r, p.r) << "pixel (" << x << "," << y << ") mirrors to (" << mx << "," << my << ")";
            EXPECT_EQ(r.g, p.g);
            EXPECT_EQ(r.b, p.b);
        }
}

TEST_F(SapphireFontRotation, UnderlineTurnsWithTheText)
{
    ASSERT_NE(font, nullptr);

    int w0 = 0, h0 = 0;
    sap_ttf_measure(font, "A", 1, &w0, &h0);

    /* At 90 the underline runs down the block's left edge, as long as the text's advance; 'A' has
     *  no descender, so no glyph ink shares that column. */
    TestSurface   ts;
    sap_text_attr attr{SAP_TEXT_UNDERLINED, SAP_TEXT_ROTATE_90};

    int end = sap_ttf_draw_text_ex(font, &ts.surface, 2, 2, "A", 1, white(), none(), &attr);

    EXPECT_EQ(end, 2 + h0);
    EXPECT_NE(ts.get_pixel(2, 2).r, 0);
    EXPECT_NE(ts.get_pixel(2, 2 + w0 - 1).r, 0) << "the line runs down the left edge";
    EXPECT_EQ(ts.get_pixel(2, 2 + w0).r, 0) << "the line stops at the pen's end";
}

/* ----- The text alignment and justification (D269) on an outline font. */

class SapphireFontAlign : public ::testing::Test
{
protected:
    std::vector<unsigned char> font_data;
    sap_ttf_font              *font = nullptr;

    void SetUp() override
    {
        font_data = load_font("Arimo-Regular.ttf");
        if(!font_data.empty())
            font = sap_ttf_init(font_data.data(), font_data.size(), 16.0f);
    }

    void TearDown() override
    {
        if(font) sap_ttf_free(font);
    }

    static sap_colour white() { return sap_colour{0xFF, 0xFF, 0xFF, 0xFF}; }
    static sap_colour none()  { return sap_colour{0, 0, 0, 0}; }

    static int ink_count(const TestSurface &ts)
    {
        int n = 0;
        for(int y = 0; y < TestSurface::height; y++)
            for(int x = 0; x < TestSurface::width; x++)
                if(ts.get_pixel(x, y).r != 0) n++;
        return n;
    }

    static int leftmost_ink(const TestSurface &ts)
    {
        for(int x = 0; x < TestSurface::width; x++)
            for(int y = 0; y < TestSurface::height; y++)
                if(ts.get_pixel(x, y).r != 0) return x;
        return -1;
    }

    static int rightmost_ink(const TestSurface &ts)
    {
        for(int x = TestSurface::width - 1; x >= 0; x--)
            for(int y = 0; y < TestSurface::height; y++)
                if(ts.get_pixel(x, y).r != 0) return x;
        return -1;
    }
};

TEST_F(SapphireFontAlign, MeasureExReturnsTheBox)
{
    ASSERT_NE(font, nullptr);

    int w0 = 0, h0 = 0, w = 0, h = 0;
    sap_ttf_measure(font, "A", 1, &w0, &h0);

    sap_text_attr center{0, 0, SAP_TEXT_ALIGN_CENTER, 40};
    sap_ttf_measure_ex(font, "A", 1, &w, &h, &center);
    EXPECT_EQ(w, 40) << "a box makes the block the box";
    EXPECT_EQ(h, h0);

    sap_text_attr rotated{0, SAP_TEXT_ROTATE_90, SAP_TEXT_ALIGN_CENTER, 40};
    sap_ttf_measure_ex(font, "A", 1, &w, &h, &rotated);
    EXPECT_EQ(w, h0) << "a quarter turn swaps the box's dimensions";
    EXPECT_EQ(h, 40);
}

TEST_F(SapphireFontAlign, CenterShiftsTheInkByTheOffset)
{
    ASSERT_NE(font, nullptr);

    int w0 = 0, h0 = 0;
    sap_ttf_measure(font, "A", 1, &w0, &h0);

    TestSurface plain, centered;
    sap_ttf_draw_text(font, &plain.surface, 2, 2, "A", 1, white(), none());

    sap_text_attr attr{0, 0, SAP_TEXT_ALIGN_CENTER, 40};
    sap_ttf_draw_text_ex(font, &centered.surface, 2, 2, "A", 1, white(), none(), &attr);

    int offset = (40 - w0) / 2;

    EXPECT_EQ(ink_count(centered), ink_count(plain)) << "aligning moves ink, it does not lose it";
    EXPECT_EQ(leftmost_ink(centered), leftmost_ink(plain) + offset);
    EXPECT_EQ(rightmost_ink(centered), rightmost_ink(plain) + offset);
}

TEST_F(SapphireFontAlign, RightShiftsTheInkToTheBoxEdge)
{
    ASSERT_NE(font, nullptr);

    int w0 = 0, h0 = 0;
    sap_ttf_measure(font, "A", 1, &w0, &h0);

    TestSurface plain, righted;
    sap_ttf_draw_text(font, &plain.surface, 2, 2, "A", 1, white(), none());

    sap_text_attr attr{0, 0, SAP_TEXT_ALIGN_RIGHT, 40};
    sap_ttf_draw_text_ex(font, &righted.surface, 2, 2, "A", 1, white(), none(), &attr);

    int offset = 40 - w0;

    EXPECT_EQ(ink_count(righted), ink_count(plain));
    EXPECT_EQ(leftmost_ink(righted), leftmost_ink(plain) + offset);
    EXPECT_EQ(rightmost_ink(righted), rightmost_ink(plain) + offset);
}

TEST_F(SapphireFontAlign, JustifySpreadsTheCharacters)
{
    ASSERT_NE(font, nullptr);

    int w0 = 0, h0 = 0;
    sap_ttf_measure(font, "AA", 2, &w0, &h0);

    TestSurface plain, justified;
    sap_ttf_draw_text(font, &plain.surface, 2, 2, "AA", 2, white(), none());

    sap_text_attr attr{0, 0, SAP_TEXT_JUSTIFY, w0 + 10};
    int end = sap_ttf_draw_text_ex(font, &justified.surface, 2, 2, "AA", 2, white(), none(), &attr);

    EXPECT_EQ(ink_count(justified), ink_count(plain));
    EXPECT_EQ(leftmost_ink(justified), leftmost_ink(plain)) << "the first character stays";
    EXPECT_EQ(rightmost_ink(justified), rightmost_ink(plain) + 10) << "the one gap takes the extra 10";
    EXPECT_EQ(end, 2 + w0 + 10) << "the pen ends at the box's right edge";
}

TEST_F(SapphireFontAlign, JustifyWithOneCharacterKeepsTheTextAtTheLeft)
{
    ASSERT_NE(font, nullptr);

    TestSurface plain, justified;
    sap_ttf_draw_text(font, &plain.surface, 2, 2, "A", 1, white(), none());

    sap_text_attr attr{0, 0, SAP_TEXT_JUSTIFY, 40};
    sap_ttf_draw_text_ex(font, &justified.surface, 2, 2, "A", 1, white(), none(), &attr);

    EXPECT_EQ(ink_count(justified), ink_count(plain));
    EXPECT_EQ(leftmost_ink(justified), leftmost_ink(plain)) << "one character has no gaps to spread over";
}

TEST_F(SapphireFontAlign, UnderlineSpansTheAlignedText)
{
    ASSERT_NE(font, nullptr);

    int w0 = 0, h0 = 0;
    sap_ttf_measure(font, "A", 1, &w0, &h0);

    TestSurface   ts;
    sap_text_attr attr{SAP_TEXT_UNDERLINED, 0, SAP_TEXT_ALIGN_RIGHT, 40};

    sap_ttf_draw_text_ex(font, &ts.surface, 2, 2, "A", 1, white(), none(), &attr);

    int offset = 40 - w0;
    int row    = 2 + h0 - 1;

    EXPECT_NE(ts.get_pixel(2 + offset, row).r, 0) << "the line starts at the text's start";
    EXPECT_NE(ts.get_pixel(2 + offset + w0 - 1, row).r, 0) << "the line spans the text's advance";
    EXPECT_EQ(ts.get_pixel(2 + offset + w0, row).r, 0) << "the line stops at the pen's end";
    EXPECT_EQ(ts.get_pixel(2 + offset - 1, row).r, 0);
}

/* ----- The text encodings (D269) on an outline font. */

class SapphireFontEncoding : public ::testing::Test
{
protected:
    std::vector<unsigned char> font_data;
    sap_ttf_font              *font = nullptr;

    void SetUp() override
    {
        font_data = load_font("Arimo-Regular.ttf");
        if(!font_data.empty())
            font = sap_ttf_init(font_data.data(), font_data.size(), 16.0f);
    }

    void TearDown() override
    {
        if(font) sap_ttf_free(font);
    }

    static sap_colour white() { return sap_colour{0xFF, 0xFF, 0xFF, 0xFF}; }
    static sap_colour none()  { return sap_colour{0, 0, 0, 0}; }

    static int ink_count(const TestSurface &ts)
    {
        int n = 0;
        for(int y = 0; y < TestSurface::height; y++)
            for(int x = 0; x < TestSurface::width; x++)
                if(ts.get_pixel(x, y).r != 0) n++;
        return n;
    }
};

TEST_F(SapphireFontEncoding, CodePageByteDrawsAsItsUnicodeCharacter)
{
    ASSERT_NE(font, nullptr);

    /* CP437's byte 0x82 is é (U+00E9): the code-page encoding draws what UTF-8 draws, pixel for pixel. */
    TestSurface   coded, utf8;
    sap_text_attr attr{0, 0, 0, 0, SAP_TEXT_ENCODING_CODEPAGE, 437};

    sap_ttf_draw_text_ex(font, &coded.surface, 2, 2, "\x82", 1, white(), none(), &attr);
    sap_ttf_draw_text(font, &utf8.surface, 2, 2, "\xC3\xA9", 2, white(), none());

    ASSERT_GT(ink_count(coded), 0);
    EXPECT_EQ(ink_count(coded), ink_count(utf8));

    for(int y = 0; y < TestSurface::height; y++)
        for(int x = 0; x < TestSurface::width; x++)
        {
            sap_colour a = coded.get_pixel(x, y);
            sap_colour b = utf8.get_pixel(x, y);

            EXPECT_EQ(a.r, b.r) << "pixel (" << x << "," << y << ")";
            EXPECT_EQ(a.g, b.g);
            EXPECT_EQ(a.b, b.b);
        }
}

TEST_F(SapphireFontEncoding, MeasureCodePageMatchesUtf8)
{
    ASSERT_NE(font, nullptr);

    int           w_cp = 0, h_cp = 0, w_utf = 0, h_utf = 0;
    sap_text_attr attr{0, 0, 0, 0, SAP_TEXT_ENCODING_CODEPAGE, 437};

    sap_ttf_measure_ex(font, "\x82", 1, &w_cp, &h_cp, &attr);
    sap_ttf_measure(font, "\xC3\xA9", 2, &w_utf, &h_utf);

    EXPECT_EQ(w_cp, w_utf);
    EXPECT_EQ(h_cp, h_utf);
}

TEST_F(SapphireFontEncoding, AsciiDrawsTheSameInEveryEncoding)
{
    ASSERT_NE(font, nullptr);

    TestSurface   plain, coded, utf8;
    sap_text_attr cp{0, 0, 0, 0, SAP_TEXT_ENCODING_CODEPAGE, 437};
    sap_text_attr u8{0, 0, 0, 0, SAP_TEXT_ENCODING_UTF8, 437};

    sap_ttf_draw_text(font, &plain.surface, 2, 2, "A", 1, white(), none());
    sap_ttf_draw_text_ex(font, &coded.surface, 2, 2, "A", 1, white(), none(), &cp);
    sap_ttf_draw_text_ex(font, &utf8.surface, 2, 2, "A", 1, white(), none(), &u8);

    EXPECT_EQ(ink_count(coded), ink_count(plain));
    EXPECT_EQ(ink_count(utf8), ink_count(plain));
}

TEST_F(SapphireFontEncoding, DefaultKeepsUtf8)
{
    /* The default encoding is UTF-8 for the TrueType path, as it has always been. */
    ASSERT_NE(font, nullptr);

    int           w_default = 0, h_default = 0, w_utf8 = 0, h_utf8 = 0;
    sap_text_attr attr{0, 0, 0, 0, SAP_TEXT_ENCODING_UTF8, 437};

    sap_ttf_measure(font, "\xC3\xA9", 2, &w_default, &h_default);
    sap_ttf_measure_ex(font, "\xC3\xA9", 2, &w_utf8, &h_utf8, &attr);

    EXPECT_EQ(w_default, w_utf8);
    EXPECT_EQ(h_default, h_utf8);
}

/* ----- Codepoints outside the glyph cache's first 256 entries (D269): they rasterize through the
 *  scratch entry, never indexing outside the cache. Arimo covers the euro sign; the box-drawing
 *  character may fall back to the replacement glyph, which is fine — what must not happen is a
 *  read outside the cache. */

class SapphireFontHighCodepoints : public ::testing::Test
{
protected:
    std::vector<unsigned char> font_data;
    sap_ttf_font              *font = nullptr;

    void SetUp() override
    {
        font_data = load_font("Arimo-Regular.ttf");
        if(!font_data.empty())
            font = sap_ttf_init(font_data.data(), font_data.size(), 16.0f);
    }

    void TearDown() override
    {
        if(font) sap_ttf_free(font);
    }

    static sap_colour white() { return sap_colour{0xFF, 0xFF, 0xFF, 0xFF}; }
    static sap_colour none()  { return sap_colour{0, 0, 0, 0}; }

    static int ink_count(const TestSurface &ts)
    {
        int n = 0;
        for(int y = 0; y < TestSurface::height; y++)
            for(int x = 0; x < TestSurface::width; x++)
                if(ts.get_pixel(x, y).r != 0) n++;
        return n;
    }

    static bool same_pixels(const TestSurface &a, const TestSurface &b)
    {
        for(int y = 0; y < TestSurface::height; y++)
            for(int x = 0; x < TestSurface::width; x++)
            {
                sap_colour pa = a.get_pixel(x, y);
                sap_colour pb = b.get_pixel(x, y);
                if(pa.r != pb.r || pa.g != pb.g || pa.b != pb.b) return false;
            }
        return true;
    }
};

TEST_F(SapphireFontHighCodepoints, EuroSignDraws)
{
    ASSERT_NE(font, nullptr);

    TestSurface ts;
    sap_ttf_draw_text(font, &ts.surface, 2, 2, "\xE2\x82\xAC", 3, white(), none());  /* U+20AC */

    EXPECT_GT(ink_count(ts), 0) << "the euro sign, a codepoint far outside the cache's 256 entries";
}

TEST_F(SapphireFontHighCodepoints, BoxDrawingCharDoesNotCrash)
{
    ASSERT_NE(font, nullptr);

    /* U+2561, which CP437's byte 0xB5 maps to: outside the cache, and likely missing from the font,
     *  so it draws the replacement glyph — but it must not read outside the cache. */
    TestSurface ts;
    sap_ttf_draw_text(font, &ts.surface, 2, 2, "\xE2\x95\xA1", 3, white(), none());

    int w = 0, h = 0;
    sap_ttf_measure(font, "\xE2\x95\xA1", 3, &w, &h);
    EXPECT_GT(w, 0);
    EXPECT_GT(h, 0);
}

TEST_F(SapphireFontHighCodepoints, ScratchEntryIsRecomputedPerCall)
{
    ASSERT_NE(font, nullptr);

    /* Drawing other high codepoints in between must not change what the euro sign draws: the scratch
     *  entry is recomputed on every call, not served stale. */
    TestSurface first, middle, second;

    sap_ttf_draw_text(font, &first.surface, 2, 2, "\xE2\x82\xAC", 3, white(), none());
    sap_ttf_draw_text(font, &middle.surface, 2, 2, "\xE2\x95\xA1\xE4\xB8\xAD", 6, white(), none());  /* U+2561 U+4E2D */
    sap_ttf_draw_text(font, &second.surface, 2, 2, "\xE2\x82\xAC", 3, white(), none());

    EXPECT_GT(ink_count(first), 0);
    EXPECT_TRUE(same_pixels(first, second)) << "the euro sign draws the same after other high codepoints";
}

TEST_F(SapphireFontHighCodepoints, MixedStringDraws)
{
    ASSERT_NE(font, nullptr);

    /* ASCII and high codepoints together, in one string, in both orders. */
    TestSurface ts;
    sap_ttf_draw_text(font, &ts.surface, 2, 2, "A\xE2\x82\xAC" "B", 5, white(), none());

    EXPECT_GT(ink_count(ts), 0);

    int w = 0, h = 0;
    sap_ttf_measure(font, "A\xE2\x82\xAC" "B", 5, &w, &h);
    int w_plain = 0, h_plain = 0;
    sap_ttf_measure(font, "AB", 2, &w_plain, &h_plain);
    EXPECT_GT(w, w_plain) << "the euro sign adds its advance";
}
