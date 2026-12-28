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
 * @file gemfonts_tests.cpp
 * @brief Tests of gemfonts, the converter of GEM's bitmap fonts to Sapphire's .SBF format (D269),
 * run as a subprocess on the real fonts of third_party/gem-fonts, with each output loaded back
 * through sap_bitmap_font_load() and checked glyph by glyph against the fonts' known bitmaps.
 */

#define _DEFAULT_SOURCE 1  /* For mkdtemp. */

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "sap_draw.h"

#ifndef GEMFONTS_PATH
#define GEMFONTS_PATH "gemfonts"
#endif

#ifndef GEM_FONTS_DIR
#define GEM_FONTS_DIR "third_party/gem-fonts"
#endif

namespace
{

/* ----- Helpers. */

/** A temporary directory for a test's files. */
class TempDir
{
public:
    TempDir()
    {
        char tmpl[] = "/tmp/gemfonts_test_XXXXXX";
        if(mkdtemp(tmpl)) path_ = tmpl;
    }

    ~TempDir()
    {
        if(!path_.empty())
        {
            std::string cmd = "rm -rf " + path_;
            std::system(cmd.c_str());
        }
    }

    std::string file(const std::string &name) const { return path_ + "/" + name; }

    const std::string &path() const { return path_; }

private:
    std::string path_;
};

/** Runs gemfonts on @p input, writing @p output. Returns the exit code. */
int run_gemfonts(const std::string &input, const std::string &output)
{
    std::string cmd = "\"" GEMFONTS_PATH "\" \"" + input + "\" \"" + output + "\" 2>/dev/null";
    return std::system(cmd.c_str());
}

/** Reads a whole file. Returns an empty vector when unreadable. */
std::vector<uint8_t> read_file(const std::string &path)
{
    std::ifstream f(path, std::ios::binary);
    if(!f) return {};
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

/** An .SBF file loaded through the real loader; the bytes stay alive while the font is used. */
struct LoadedFont
{
    std::vector<uint8_t> bytes;
    sap_bitmap_font      font;

    bool load(const std::string &path)
    {
        bytes = read_file(path);
        if(bytes.empty()) return false;
        memset(&font, 0, sizeof(font));
        return sap_bitmap_font_load(&font, bytes.data(), bytes.size());
    }
};

/** The bit column of character @p code in the font's atlas. */
int glyph_column(const sap_bitmap_font &font, int code)
{
    int col = 0;
    for(int c = font.first; c < code; c++) col += font.widths[c - font.first];
    return col;
}

/** One pixel of a character's glyph: true when set. */
bool glyph_pixel(const sap_bitmap_font &font, int code, int row, int col)
{
    int c = glyph_column(font, code) + col;
    return (font.glyphs[(size_t)row * font.stride + (c >> 3)] >> (7 - (c & 7))) & 1;
}

/** The number of set pixels of a character's glyph. */
int glyph_ink(const sap_bitmap_font &font, int code)
{
    int w = font.widths[code - font.first], n = 0;
    for(int r = 0; r < font.height; r++)
        for(int c = 0; c < w; c++)
            n += glyph_pixel(font, code, r, c);
    return n;
}

/** Checks a character's glyph against its expected bitmap, one string of '.' and '#' a row. */
void expect_glyph(const sap_bitmap_font &font, int code, const std::vector<const char *> &rows)
{
    ASSERT_EQ((int)rows.size(), font.height);
    int w = font.widths[code - font.first];

    for(size_t r = 0; r < rows.size(); r++)
    {
        ASSERT_EQ((int)strlen(rows[r]), w) << "row " << r;
        for(int c = 0; c < w; c++)
            EXPECT_EQ(glyph_pixel(font, code, (int)r, c), rows[r][c] == '#')
                << "code " << code << " row " << r << " column " << c;
    }
}

/** A small RGBA surface, its pitch wider than it, filled with a colour that no drawing uses. */
struct RgbaSurface
{
    static constexpr int pitch = 64 * 4, width = 48, height = 24;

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
            for(int x = 0; x < width; x++)
            {
                sap_colour c = At(x, y);
                if(c.r == colour.r && c.g == colour.g && c.b == colour.b && c.a == colour.a) n++;
            }
        return n;
    }
};

std::string font_path(const char *name)
{
    return std::string(GEM_FONTS_DIR) + "/" + name;
}

} // namespace

/* ----- The conversions, checked through the real loader. */

TEST(Gemfonts, ConvertsSwiss10Uncompressed)
{
    TempDir dir;
    std::string out = dir.file("swiss10.sbf");

    ASSERT_EQ(run_gemfonts(font_path("AA0100GV.VGA"), out), 0);

    LoadedFont f;
    ASSERT_TRUE(f.load(out));
    EXPECT_EQ(f.font.first, 32);
    EXPECT_EQ(f.font.last, 225);
    EXPECT_EQ(f.font.height, 16);
    EXPECT_EQ(f.font.baseline, 12);
    EXPECT_EQ(f.font.widths['A' - 32], 8);

    /* GEM Swiss 10pt's 'A', as the font carries it. */
    expect_glyph(f.font, 'A', {
        "........",
        "........",
        "........",
        "........",
        "...##...",
        "...##...",
        "..####..",
        "..#..#..",
        "..#..#..",
        ".######.",
        ".#....#.",
        ".#....#.",
        "#......#",
        "........",
        "........",
        "........",
    });
}

TEST(Gemfonts, ConvertsSwiss14Compressed)
{
    TempDir dir;
    std::string out = dir.file("swiss14.sbf");

    ASSERT_EQ(run_gemfonts(font_path("AA0140GV.VGA"), out), 0);

    LoadedFont f;
    ASSERT_TRUE(f.load(out));
    EXPECT_EQ(f.font.first, 32);
    EXPECT_EQ(f.font.last, 225);
    EXPECT_EQ(f.font.height, 21);
    EXPECT_EQ(f.font.baseline, 16);
    EXPECT_EQ(f.font.widths['A' - 32], 11);

    /* The face name, read from the file's header. */
    std::vector<uint8_t> bytes = read_file(out);
    ASSERT_GT(bytes.size(), 32u + 194 + 1);
    uint16_t name_len = (uint16_t)(bytes[24] | (bytes[25] << 8));
    EXPECT_EQ(name_len, 9); /* "Swiss 14" and its NUL. */
    std::string name((const char *)&bytes[32 + 194]);
    EXPECT_EQ(name, std::string("Swiss 14"));

    expect_glyph(f.font, 'A', {
        "...........",
        "...........",
        "...........",
        "...........",
        "....###....",
        "....###....",
        "....#.#....",
        "...##.##...",
        "...##.##...",
        "...#...#...",
        "..##...##..",
        "..##...##..",
        "..#######..",
        ".##.....##.",
        ".##.....##.",
        ".#.......#.",
        "##.......##",
        "...........",
        "...........",
        "...........",
        "...........",
    });
}

TEST(Gemfonts, ConvertsDutch14Compressed)
{
    TempDir dir;
    std::string out = dir.file("dutch14.sbf");

    ASSERT_EQ(run_gemfonts(font_path("AI0140GV.VGA"), out), 0);

    LoadedFont f;
    ASSERT_TRUE(f.load(out));
    EXPECT_EQ(f.font.height, 21);
    EXPECT_EQ(f.font.baseline, 16);
    EXPECT_EQ(f.font.widths['A' - 32], 14);

    /* GEM Dutch 14pt's 'A', with the apex as the source font carries it. */
    expect_glyph(f.font, 'A', {
        "..............",
        "..............",
        "..............",
        "..............",
        ".......#......",
        "......##......",
        ".......#......",
        ".....#.##.....",
        "........#.....",
        "....#...##....",
        ".........#....",
        "...########...",
        "...#.....##...",
        "..#.......##..",
        "..#.......##..",
        ".##.......###.",
        "####.....#####",
        "..............",
        "..............",
        "..............",
        "..............",
    });
}

TEST(Gemfonts, ConvertsMultiSectionFileMerged)
{
    TempDir dir;
    std::string out = dir.file("swiss48.sbf");

    /* AA0480GV.VGA carries two sections, characters 32-131 and 132-225; they merge into one font. */
    ASSERT_EQ(run_gemfonts(font_path("AA0480GV.VGA"), out), 0);

    LoadedFont f;
    ASSERT_TRUE(f.load(out));
    EXPECT_EQ(f.font.first, 32);
    EXPECT_EQ(f.font.last, 225);
    EXPECT_EQ(f.font.height, 72);
    EXPECT_EQ(f.font.baseline, 57);
    EXPECT_EQ(f.font.widths['A' - 32], 39);

    /* A character of the second section is there. */
    EXPECT_GT(f.font.widths[200 - 32], 0);
    EXPECT_GT(glyph_ink(f.font, 200), 0);

    /* The 48pt 'A': its apex and its ink. */
    EXPECT_EQ(glyph_ink(f.font, 'A'), 569);
    for(int c = 16; c <= 22; c++) EXPECT_TRUE(glyph_pixel(f.font, 'A', 15, c)) << "apex column " << c;
    EXPECT_FALSE(glyph_pixel(f.font, 'A', 15, 15));
    EXPECT_TRUE(glyph_pixel(f.font, 'A', 57, 0));   /* The baseline row's left foot. */
    EXPECT_TRUE(glyph_pixel(f.font, 'A', 57, 38)); /* And its right foot. */
}

TEST(Gemfonts, DoublesAFontPixelByPixel)
{
    TempDir     dir;
    std::string once = dir.file("swiss36.sbf"), twice = dir.file("swiss72.sbf");

    /* 72 points are 36 at twice the size (D464). */
    ASSERT_EQ(run_gemfonts(font_path("AA0360GV.VGA"), once), 0);

    std::string cmd = "\"" GEMFONTS_PATH "\" --double \"" + font_path("AA0360GV.VGA") + "\" \"" + twice + "\" 2>/dev/null";
    ASSERT_EQ(std::system(cmd.c_str()), 0);

    LoadedFont a, b;
    ASSERT_TRUE(a.load(once));
    ASSERT_TRUE(b.load(twice)) << "the doubled file is one the loader takes";

    EXPECT_EQ(b.font.first, a.font.first);
    EXPECT_EQ(b.font.last, a.font.last);
    EXPECT_EQ(b.font.height, 2 * a.font.height);
    EXPECT_EQ(b.font.baseline, 2 * a.font.baseline);

    for(int code = a.font.first; code <= a.font.last; code++)
        ASSERT_EQ(b.font.widths[code - b.font.first], 2 * a.font.widths[code - a.font.first]) << code;

    /* Every pixel of a few letters is a block of two by two. */
    for(int code : {(int)'A', (int)'g', (int)'W', 200})
    {
        EXPECT_EQ(glyph_ink(b.font, code), 4 * glyph_ink(a.font, code)) << code;

        for(int row = 0; row < a.font.height; row++)
            for(int col = 0; col < a.font.widths[code - a.font.first]; col++)
            {
                bool set = glyph_pixel(a.font, code, row, col);

                ASSERT_EQ(glyph_pixel(b.font, code, 2 * row, 2 * col), set) << code << " " << row << " " << col;
                ASSERT_EQ(glyph_pixel(b.font, code, 2 * row + 1, 2 * col + 1), set) << code << " " << row << " " << col;
            }
    }

    /* The option is before the files, and nothing else is one. */
    cmd = "\"" GEMFONTS_PATH "\" --twice \"" + font_path("AA0360GV.VGA") + "\" \"" + twice + "\" 2>/dev/null";
    EXPECT_NE(std::system(cmd.c_str()), 0);
}

TEST(Gemfonts, ConvertsPSFSystemFont)
{
    TempDir dir;
    std::string out = dir.file("standard.sbf");

    ASSERT_EQ(run_gemfonts(font_path("STANDARD.PSF"), out), 0);

    LoadedFont f;
    ASSERT_TRUE(f.load(out));
    EXPECT_EQ(f.font.first, 0);
    EXPECT_EQ(f.font.last, 255);
    EXPECT_EQ(f.font.height, 16);
    EXPECT_EQ(f.font.baseline, 12);

    for(int c = 0; c < 256; c++) EXPECT_EQ(f.font.widths[c], 8) << "code " << c;

    expect_glyph(f.font, 'A', {
        "........",
        "...##...",
        "...##...",
        "..####..",
        "..#..#..",
        ".##..##.",
        ".##..##.",
        ".##..##.",
        ".######.",
        ".######.",
        ".##..##.",
        ".##..##.",
        ".##..##.",
        ".##..##.",
        "........",
        "........",
    });
}

TEST(Gemfonts, RefusesCorruptInput)
{
    TempDir dir;

    /* A truncated GDOS file, cut inside its compressed raster. */
    {
        std::vector<uint8_t> whole = read_file(font_path("AA0140GV.VGA"));
        ASSERT_GT(whole.size(), 2000u);
        whole.resize(2000);
        std::ofstream f(dir.file("truncated.vga"), std::ios::binary);
        f.write((const char *)whole.data(), (std::streamsize)whole.size());
        f.close();
        EXPECT_NE(run_gemfonts(dir.file("truncated.vga"), dir.file("o1.sbf")), 0);
    }

    /* A truncated multi-section file, cut before its second section. */
    {
        std::vector<uint8_t> whole = read_file(font_path("AA0480GV.VGA"));
        ASSERT_GT(whole.size(), 2000u);
        whole.resize(2000);
        std::ofstream f(dir.file("truncated2.vga"), std::ios::binary);
        f.write((const char *)whole.data(), (std::streamsize)whole.size());
        f.close();
        EXPECT_NE(run_gemfonts(dir.file("truncated2.vga"), dir.file("o2.sbf")), 0);
    }

    /* Garbage, and a truncated PSF font. */
    {
        std::ofstream f(dir.file("garbage.bin"), std::ios::binary);
        f << "this is not a font at all";
        f.close();
        EXPECT_NE(run_gemfonts(dir.file("garbage.bin"), dir.file("o3.sbf")), 0);
    }
    {
        std::vector<uint8_t> whole = read_file(font_path("STANDARD.PSF"));
        ASSERT_GT(whole.size(), 100u);
        whole.resize(100);
        std::ofstream f(dir.file("truncated.psf"), std::ios::binary);
        f.write((const char *)whole.data(), (std::streamsize)whole.size());
        f.close();
        EXPECT_NE(run_gemfonts(dir.file("truncated.psf"), dir.file("o4.sbf")), 0);
    }

    /* A missing input file, and no arguments at all. */
    EXPECT_NE(run_gemfonts(dir.file("missing.vga"), dir.file("o5.sbf")), 0);
    EXPECT_NE(std::system("\"" GEMFONTS_PATH "\" 2>/dev/null"), 0);
}

TEST(Gemfonts, DrawsAConvertedFont)
{
    TempDir dir;
    std::string out = dir.file("swiss10.sbf");

    ASSERT_EQ(run_gemfonts(font_path("AA0100GV.VGA"), out), 0);

    LoadedFont f;
    ASSERT_TRUE(f.load(out));

    sap_font font{SAP_FONT_BITMAP, f.font.height, &f.font, nullptr};
    RgbaSurface t;
    sap_colour  none = {0, 0, 0, 0};

    /* 'A' advances its 8 pixels and inks its 24 pixels. */
    EXPECT_EQ(sap_draw_text(&t.s, &font, 0, 0, "A", 1, SAP_RED, none), 8);
    EXPECT_EQ(t.Count(SAP_RED), 24);

    int w = -1, h = -1;
    sap_font_measure(&font, "AA", 2, &w, &h);
    EXPECT_EQ(w, 16);
    EXPECT_EQ(h, 16);
}
