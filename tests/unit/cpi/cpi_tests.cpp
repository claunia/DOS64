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
 * @file cpi_tests.cpp
 * @brief Unit tests for lib/cpi.
 *
 * The tests read the FreeDOS EGA.CPI in third_party/cpidos, and damaged copies of it.
 */

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

#include <gtest/gtest.h>

#include <cpi/cpi.h>

namespace
{

std::vector<uint8_t> ega()
{
    std::ifstream file(DOS64_SOURCE_DIR "/third_party/cpidos/decompressed/EGA.CPI", std::ios::binary);

    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

}  // namespace

TEST(Cpi, ListsTheCodePages)
{
    auto     f = ega();
    uint16_t pages[8];
    uint32_t count;

    ASSERT_FALSE(f.empty());
    ASSERT_EQ(cpi_list_codepages(f.data(), f.size(), pages, 8, &count), CPI_OK);
    ASSERT_EQ(count, 6u);
    EXPECT_EQ(std::vector<uint16_t>(pages, pages + 6), (std::vector<uint16_t>{437, 850, 852, 853, 857, 858}));
}

TEST(Cpi, ListingCountsBeyondTheBuffer)
{
    auto     f = ega();
    uint16_t pages[2];
    uint32_t count;

    ASSERT_EQ(cpi_list_codepages(f.data(), f.size(), pages, 2, &count), CPI_OK);
    EXPECT_EQ(count, 6u);
    EXPECT_EQ(pages[1], 850);
}

TEST(Cpi, FindsEveryFontOfCodePage437)
{
    auto f = ega();

    for(uint8_t height : {16, 14, 8})
    {
        cpi_font font;

        ASSERT_EQ(cpi_find_font(f.data(), f.size(), 437, height, &font), CPI_OK) << (int)height;
        EXPECT_EQ(font.codepage, 437);
        EXPECT_EQ(font.width, 8);
        EXPECT_EQ(font.height, height);
        EXPECT_EQ(font.count, 256);
        EXPECT_EQ(font.bytes_per_glyph, height);
    }
}

TEST(Cpi, GlyphsLookRight)
{
    auto     f = ega();
    cpi_font font;

    ASSERT_EQ(cpi_find_font(f.data(), f.size(), 437, 16, &font), CPI_OK);

    const uint8_t *space = font.glyphs + ' ' * font.bytes_per_glyph;
    const uint8_t *block = font.glyphs + 0xDB * font.bytes_per_glyph;  // Full block
    const uint8_t *a     = font.glyphs + 'A' * font.bytes_per_glyph;
    int            lit   = 0;

    for(int row = 0; row < 16; row++)
    {
        EXPECT_EQ(space[row], 0);
        EXPECT_EQ(block[row], 0xFF);

        for(int bit = 0; bit < 8; bit++) lit += (a[row] >> bit) & 1;
    }

    EXPECT_GT(lit, 15);
}

TEST(Cpi, OtherCodePagesDiffer)
{
    auto     f = ega();
    cpi_font cp437, cp850;

    ASSERT_EQ(cpi_find_font(f.data(), f.size(), 437, 16, &cp437), CPI_OK);
    ASSERT_EQ(cpi_find_font(f.data(), f.size(), 850, 16, &cp850), CPI_OK);
    EXPECT_NE(cp437.glyphs, cp850.glyphs);
    EXPECT_NE(0, std::memcmp(cp437.glyphs + 0x9B * 16, cp850.glyphs + 0x9B * 16, 16)) << "cent sign versus o slash";
}

TEST(Cpi, ReportsWhatIsMissing)
{
    auto     f = ega();
    cpi_font font;

    EXPECT_EQ(cpi_find_font(f.data(), f.size(), 866, 16, &font), CPI_NOT_FOUND);
    EXPECT_EQ(cpi_find_font(f.data(), f.size(), 437, 12, &font), CPI_NOT_FOUND);
}

TEST(Cpi, RejectsOtherFiles)
{
    cpi_font             font;
    std::vector<uint8_t> junk(64, 0);
    std::vector<uint8_t> drfont(64, 0);

    drfont[0] = 0x7F;
    std::memcpy(&drfont[1], "DRFONT ", 7);

    EXPECT_EQ(cpi_find_font(junk.data(), junk.size(), 437, 16, &font), CPI_NOT_CPI);
    EXPECT_EQ(cpi_find_font(drfont.data(), drfont.size(), 437, 16, &font), CPI_UNSUPPORTED);
    EXPECT_EQ(cpi_find_font(junk.data(), 10, 437, 16, &font), CPI_TRUNCATED);
}

TEST(Cpi, SurvivesTruncation)
{
    auto f = ega();

    // Every prefix must fail cleanly or, past the first code page's fonts, still find code page 437.
    for(size_t size = 0; size < f.size(); size += 97)
    {
        cpi_font   font;
        uint16_t   pages[8];
        uint32_t   count;
        cpi_status status = cpi_find_font(f.data(), size, 437, 16, &font);

        EXPECT_TRUE(status == CPI_TRUNCATED || status == CPI_OK || status == CPI_NOT_CPI) << size;
        cpi_list_codepages(f.data(), size, pages, 8, &count);
    }
}

TEST(Cpi, SurvivesCorruptOffsets)
{
    auto     f = ega();
    cpi_font font;

    // Point the second code page entry back at the first: a loop must not hang or read outside the file.
    uint32_t info   = f[19] | f[20] << 8 | f[21] << 16 | f[22] << 24;
    size_t   first  = info + 2;
    uint32_t looped = (uint32_t)first;

    std::memcpy(&f[first + 2], &looped, 4);
    EXPECT_EQ(cpi_find_font(f.data(), f.size(), 858, 16, &font), CPI_TRUNCATED);

    auto g = ega();

    g[first + 24] = 0xFF;  // First code page information header far outside the file
    g[first + 25] = 0xFF;
    g[first + 26] = 0xFF;
    EXPECT_EQ(cpi_find_font(g.data(), g.size(), 437, 16, &font), CPI_TRUNCATED);
}