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
 * @file fonts_tests.cpp
 * @brief The host's fonts (fonts.c, D463): fonts of uploaded cells and of font files, bitmap and TrueType, where
 *        a font file is looked for, and a text rasterized into a buffer.
 */

#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

extern "C"
{
#include "fonts.h"
}

namespace
{
void put_u16(std::vector<uint8_t> &out, unsigned v)
{
    out.push_back((uint8_t)(v & 0xFF));
    out.push_back((uint8_t)(v >> 8));
}

/** A .SBF file: 'A' 3 pixels wide, the left column of both rows and the top row; 'B' 2 wide, the top row only;
 *  in a cell 2 rows high. */
std::vector<uint8_t> make_sbf()
{
    std::vector<uint8_t> out;
    const char           name[] = "Test";

    out.insert(out.end(), {'S', 'B', 'F', '1'});
    put_u16(out, 1);            /* version */
    put_u16(out, 0);            /* flags */
    put_u16(out, 'A');          /* first */
    put_u16(out, 'B');          /* last */
    put_u16(out, 2);            /* cell_height */
    put_u16(out, 2);            /* baseline */
    put_u16(out, 2);            /* ascent */
    put_u16(out, 0);            /* descent */
    put_u16(out, 3);            /* max_width */
    put_u16(out, 1);            /* atlas_stride */
    put_u16(out, sizeof(name)); /* name_len */
    put_u16(out, 0);            /* reserved */
    put_u16(out, 2);            /* atlas_size, low */
    put_u16(out, 0);            /* atlas_size, high */
    out.push_back(3);
    out.push_back(2);
    out.insert(out.end(), name, name + sizeof(name));
    out.push_back(0xF8);        /* row 0: 'A' 111, 'B' 11 */
    out.push_back(0x80);        /* row 1: 'A' 100, 'B' 00 */
    return out;
}

/** The bytes in a buffer from malloc(), as the host reads a file, for the font to take over. */
uint8_t *owned(const std::vector<uint8_t> &bytes)
{
    uint8_t *data = (uint8_t *)malloc(bytes.size());

    memcpy(data, bytes.data(), bytes.size());
    return data;
}

std::vector<uint8_t> read_font(const char *name)
{
    std::ifstream in(std::string(DOS64_SOURCE_DIR "/third_party/fonts/") + name, std::ios::binary);

    return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
}  // namespace

TEST(HostFonts, UploadedCellsAreCopied)
{
    std::vector<uint8_t> cells(256 * 8, 0);
    cells['A' * 8] = 0x81;

    host_font *f = host_font_cells(8, cells.data());
    ASSERT_NE(f, nullptr);
    EXPECT_EQ((void *)f, (void *)&f->font) << "the handle is the font's address";
    EXPECT_EQ(f->font.kind, SAP_FONT_BITMAP);
    EXPECT_EQ(f->font.height, 8);
    EXPECT_EQ(f->bitmap.widths, nullptr);

    cells['A' * 8] = 0;

    uint8_t ink[8 * 8];
    ASSERT_TRUE(host_text_render(&f->font, "A", 1, nullptr, ink, 8, 8));
    EXPECT_EQ(ink[0], 0xFF);
    EXPECT_EQ(ink[1], 0);
    EXPECT_EQ(ink[7], 0xFF);
    EXPECT_EQ(ink[8], 0);

    host_font_destroy(f);

    EXPECT_EQ(host_font_cells(0, cells.data()), nullptr);
    EXPECT_EQ(host_font_cells(65, cells.data()), nullptr);
    EXPECT_EQ(host_font_cells(8, nullptr), nullptr);
}

TEST(HostFonts, ABitmapFontFileHasItsOwnSize)
{
    std::vector<uint8_t> file = make_sbf();

    host_font *f = host_font_from_file(owned(file), file.size(), 40, 8.0f);
    ASSERT_NE(f, nullptr);
    EXPECT_EQ(f->font.kind, SAP_FONT_BITMAP);
    EXPECT_EQ(f->font.height, 2) << "the em asked for is a TrueType font's";
    EXPECT_EQ(f->ttf, nullptr);
    ASSERT_NE(f->bitmap.widths, nullptr);

    /* Proportional: "AB" is 3 and 2 pixels. */
    int w = 0, h = 0;
    sap_font_measure(&f->font, "AB", 2, &w, &h);
    EXPECT_EQ(w, 5);
    EXPECT_EQ(h, 2);

    uint8_t ink[6 * 3];
    memset(ink, 0x77, sizeof(ink));
    ASSERT_TRUE(host_text_render(&f->font, "AB", 2, nullptr, ink, 6, 3));

    const uint8_t expected[6 * 3] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0,
                                     0xFF, 0,    0,    0,    0,    0,
                                     0,    0,    0,    0,    0,    0};
    EXPECT_EQ(memcmp(ink, expected, sizeof(ink)), 0);

    host_font_destroy(f);
}

TEST(HostFonts, ATrueTypeFontFileIsLoadedAtTheEmAskedFor)
{
    std::vector<uint8_t> file = read_font("Arimo-Regular.ttf");
    ASSERT_FALSE(file.empty());

    host_font *small = host_font_from_file(owned(file), file.size(), 12, 8.0f);
    host_font *large = host_font_from_file(owned(file), file.size(), 48, 8.0f);
    host_font *usual = host_font_from_file(owned(file), file.size(), 0, 12.0f);
    host_font *huge  = host_font_from_file(owned(file), file.size(), 100000, 8.0f);
    ASSERT_NE(small, nullptr);
    ASSERT_NE(large, nullptr);
    ASSERT_NE(usual, nullptr);
    ASSERT_NE(huge, nullptr);

    EXPECT_EQ(small->font.kind, SAP_FONT_TRUETYPE);
    EXPECT_NE(small->ttf, nullptr);
    EXPECT_GT(large->font.height, 3 * small->font.height);
    EXPECT_EQ(usual->font.height, small->font.height) << "0 is the default em";
    EXPECT_LT(huge->font.height, 2 * HOST_FONT_EM_MAX) << "the em is brought into the range";

    /* The ink of a letter: some of it whole, and antialiased at its edges at this size. */
    int w = 0, h = 0;
    sap_font_measure(&large->font, "O", 1, &w, &h);
    ASSERT_GT(w, 8);
    ASSERT_GT(h, 8);

    std::vector<uint8_t> ink((size_t)w * h, 0x77);
    ASSERT_TRUE(host_text_render(&large->font, "O", 1, nullptr, ink.data(), w, h));

    int none = 0, whole = 0, part = 0;

    for(uint8_t v : ink) (v == 0 ? none : v == 0xFF ? whole : part)++;

    EXPECT_GT(none, 0);
    EXPECT_GT(whole, 0);
    EXPECT_GT(part, 0);

    host_font_destroy(small);
    host_font_destroy(large);
    host_font_destroy(usual);
    host_font_destroy(huge);
}

TEST(HostFonts, WhatIsNoFontIsRefusedAndItsBytesFreed)
{
    std::vector<uint8_t> junk(4096, 0x5A);

    EXPECT_EQ(host_font_from_file(owned(junk), junk.size(), 12, 8.0f), nullptr);
    EXPECT_EQ(host_font_from_file(nullptr, 10, 12, 8.0f), nullptr);

    /* A bitmap font file cut short is no TrueType font either. */
    std::vector<uint8_t> file = make_sbf();
    file.resize(file.size() - 1);
    EXPECT_EQ(host_font_from_file(owned(file), file.size(), 12, 8.0f), nullptr);

    host_font_destroy(nullptr);
}

TEST(HostFonts, ABareFileNameIsOneOfSapphiresFonts)
{
    char path[64];

    EXPECT_TRUE(host_font_path("C:\\DOS64\\SAPPHIRE", "SWISS10.SBF", path, sizeof(path)));
    EXPECT_STREQ(path, "C:\\DOS64\\SAPPHIRE\\FONTS\\SWISS10.SBF");

    EXPECT_TRUE(host_font_path("C:\\", "SWISS10.SBF", path, sizeof(path)));
    EXPECT_STREQ(path, "C:\\FONTS\\SWISS10.SBF");

    /* A directory or a drive: the path as it is. */
    EXPECT_TRUE(host_font_path("C:\\DOS64\\SAPPHIRE", "D:\\MY\\FONT.TTF", path, sizeof(path)));
    EXPECT_STREQ(path, "D:\\MY\\FONT.TTF");
    EXPECT_TRUE(host_font_path("C:\\DOS64\\SAPPHIRE", "MY\\FONT.TTF", path, sizeof(path)));
    EXPECT_STREQ(path, "MY\\FONT.TTF");
    EXPECT_TRUE(host_font_path("C:\\DOS64\\SAPPHIRE", "A:FONT.TTF", path, sizeof(path)));
    EXPECT_STREQ(path, "A:FONT.TTF");

    /* No Sapphire directory known: the name as it is. */
    EXPECT_TRUE(host_font_path(nullptr, "FONT.TTF", path, sizeof(path)));
    EXPECT_STREQ(path, "FONT.TTF");

    EXPECT_FALSE(host_font_path("C:\\DOS64\\SAPPHIRE", nullptr, path, sizeof(path)));
    EXPECT_FALSE(host_font_path("C:\\DOS64\\SAPPHIRE", "", path, sizeof(path)));
    EXPECT_FALSE(host_font_path("C:\\DOS64\\SAPPHIRE", "SWISS10.SBF", path, 20));
    EXPECT_STREQ(path, "") << "what does not fit is no path";
}

TEST(HostTextRender, TakesTheAttributesAndCutsWhatDoesNotFit)
{
    std::vector<uint8_t> file = make_sbf();
    host_font           *f    = host_font_from_file(owned(file), file.size(), 0, 8.0f);
    ASSERT_NE(f, nullptr);

    /* Right aligned in a box of 8 pixels: "A" ends at the box's right edge. */
    sap_text_attr right = {};
    right.alignment = SAP_TEXT_ALIGN_RIGHT;
    right.box_width = 8;

    uint8_t ink[8 * 2];
    ASSERT_TRUE(host_text_render(&f->font, "A", 1, &right, ink, 8, 2));
    EXPECT_EQ(ink[4], 0);
    EXPECT_EQ(ink[5], 0xFF);
    EXPECT_EQ(ink[7], 0xFF);
    EXPECT_EQ(ink[8 + 5], 0xFF);
    EXPECT_EQ(ink[8 + 6], 0);

    /* A buffer smaller than the text holds the part that fits. */
    uint8_t small[2 * 1] = {0x77, 0x77};
    ASSERT_TRUE(host_text_render(&f->font, "AB", 2, nullptr, small, 2, 1));
    EXPECT_EQ(small[0], 0xFF);
    EXPECT_EQ(small[1], 0xFF);

    /* No text: no ink. */
    ASSERT_TRUE(host_text_render(&f->font, nullptr, 0, nullptr, small, 2, 1));
    EXPECT_EQ(small[0], 0);
    EXPECT_EQ(small[1], 0);

    /* No buffer, no size: nothing done. */
    small[0] = 0x77;
    EXPECT_FALSE(host_text_render(&f->font, "A", 1, nullptr, nullptr, 2, 1));
    EXPECT_FALSE(host_text_render(&f->font, "A", 1, nullptr, small, 0, 1));
    EXPECT_FALSE(host_text_render(&f->font, "A", 1, nullptr, small, 2, 100000));
    EXPECT_FALSE(host_text_render(nullptr, "A", 1, nullptr, small, 2, 1));
    EXPECT_EQ(small[0], 0x77);

    host_font_destroy(f);
}

TEST(HostFontNames, TheFamilyAndStyleAreReadFromTheNameTable)
{
    char family[HOST_FONT_NAME_SIZE], style[HOST_FONT_NAME_SIZE];

    std::vector<uint8_t> regular = read_font("Arimo-Regular.ttf");
    ASSERT_FALSE(regular.empty());
    ASSERT_TRUE(host_font_names(regular.data(), regular.size(), family, sizeof(family), style, sizeof(style)));
    EXPECT_STREQ(family, "Arimo");
    EXPECT_STREQ(style, "Regular");

    std::vector<uint8_t> bold_italic = read_font("Arimo-BoldItalic.ttf");
    ASSERT_FALSE(bold_italic.empty());
    ASSERT_TRUE(host_font_names(bold_italic.data(), bold_italic.size(), family, sizeof(family), style, sizeof(style)));
    EXPECT_STREQ(family, "Arimo");
    EXPECT_STREQ(style, "Bold Italic");
}

TEST(HostFontNames, ANameCutShortKeepsWholeCharacters)
{
    char family[8], style[8];

    std::vector<uint8_t> regular = read_font("Arimo-Regular.ttf");
    ASSERT_TRUE(host_font_names(regular.data(), regular.size(), family, 4, style, sizeof(style)));
    EXPECT_STREQ(family, "Ari");
    EXPECT_EQ(std::strlen(family), 3u);
}

TEST(HostFontNames, AFileWithoutANameTableIsNamedByNothing)
{
    char family[HOST_FONT_NAME_SIZE], style[HOST_FONT_NAME_SIZE];

    std::vector<uint8_t> file = read_font("Arimo-Regular.ttf");

    /* A table directory that runs past the file, and no 'name' table in it. */
    std::vector<uint8_t> truncated(file.begin(), file.begin() + 40);
    EXPECT_FALSE(host_font_names(truncated.data(), truncated.size(), family, sizeof(family), style, sizeof(style)));
    EXPECT_STREQ(family, "");

    std::vector<uint8_t> noise(4096, 0x5A);
    EXPECT_FALSE(host_font_names(noise.data(), noise.size(), family, sizeof(family), style, sizeof(style)));
    EXPECT_STREQ(family, "");

    EXPECT_FALSE(host_font_names(nullptr, 0, family, sizeof(family), style, sizeof(style)));
}
TEST(HostFontFiles, OnlyTrueTypeAndOpenTypeFilesAreFonts)
{
    EXPECT_TRUE(host_font_is_file("ARIMO.TTF"));
    EXPECT_TRUE(host_font_is_file("Arimo-Regular.ttf"));
    EXPECT_TRUE(host_font_is_file("SOME.OtF"));
    EXPECT_FALSE(host_font_is_file("SWISS10.SBF"));
    EXPECT_FALSE(host_font_is_file("README.TXT"));
    EXPECT_FALSE(host_font_is_file("TTF"));
    EXPECT_FALSE(host_font_is_file("ARIMO.TTF.BAK"));
    EXPECT_FALSE(host_font_is_file(nullptr));
}

TEST(HostFontFiles, AFontIsDescribedByTheNamesItGivesItself)
{
    std::vector<uint8_t> file = read_font("Arimo-BoldItalic.ttf");
    ASSERT_FALSE(file.empty());

    host_font_info info = {};
    ASSERT_TRUE(host_font_describe(file.data(), file.size(), "ARIMOBI.TTF", &info));
    EXPECT_STREQ(info.family, "Arimo");
    EXPECT_STREQ(info.style, "Bold Italic");
    EXPECT_STREQ(info.file, "ARIMOBI.TTF");
}

TEST(HostFontFiles, AFontNamingNoFamilyIsListedByItsFileName)
{
    std::vector<uint8_t> file = read_font("Arimo-Regular.ttf");
    ASSERT_FALSE(file.empty());

    /* Renames the 'name' table's tag, so the font has no names; its glyphs are as they were. */
    uint16_t tables = (uint16_t)(file[4] << 8 | file[5]);

    for(uint16_t i = 0; i < tables; i++)
    {
        uint8_t *entry = file.data() + 12 + 16 * i;

        if(std::memcmp(entry, "name", 4) == 0) std::memcpy(entry, "nAMe", 4);
    }

    host_font_info info = {};
    ASSERT_TRUE(host_font_describe(file.data(), file.size(), "ARIMO-Regular.TTF", &info));
    EXPECT_STREQ(info.family, "ARIMO-Regular");
    EXPECT_STREQ(info.style, "Regular");
}

TEST(HostFontFiles, BytesThatAreNoFontAreNotDescribed)
{
    host_font_info info = {};

    std::vector<uint8_t> noise(256, 0x33);
    EXPECT_FALSE(host_font_describe(noise.data(), noise.size(), "NOISE.TTF", &info));

    std::vector<uint8_t> file = read_font("Arimo-Regular.ttf");
    ASSERT_FALSE(file.empty());
    EXPECT_FALSE(host_font_describe(file.data(), 100, "CUT.TTF", &info));
    EXPECT_FALSE(host_font_describe(nullptr, 0, "NONE.TTF", &info));
    EXPECT_STREQ(info.family, "");
}
