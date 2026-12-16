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
 * @file font_tests.cpp
 * @brief Unit tests for the console's glyphs of the double-byte code pages, in DOS64's DBCSFONT.SYS.
 */

#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

#include <gtest/gtest.h>

#include <nls/font.h>

namespace
{
const std::vector<uint32_t> &font_file()
{
    // In 32-bit words, so that it is aligned as nls_font_find asks.
    static const std::vector<uint32_t> file = []
    {
        std::ifstream         in(DOS64_DBCS_FONT, std::ios::binary);
        std::vector<uint8_t>  bytes(std::istreambuf_iterator<char>(in), {});
        std::vector<uint32_t> words((bytes.size() + 3) / 4);

        std::memcpy(words.data(), bytes.data(), bytes.size());

        return words;
    }();

    return file;
}

size_t font_size() { return font_file().size() * 4; }

bool blank(const uint8_t *glyph, size_t size)
{
    for(size_t i = 0; i < size; i++)
        if(glyph[i]) return false;

    return true;
}
}  // namespace

TEST(DbcsFont, CodePages)
{
    for(uint16_t codepage : {932, 936, 949, 950})
    {
        nls_font font{};

        ASSERT_TRUE(nls_font_find(font_file().data(), font_size(), codepage, &font)) << codepage;
        EXPECT_EQ(font.codepage, codepage);
        EXPECT_GT(font.count, 7000U) << codepage;

        for(uint32_t i = 1; i < font.count; i++) ASSERT_LT(font.characters[i - 1], font.characters[i]);
    }

    nls_font font{};

    EXPECT_FALSE(nls_font_find(font_file().data(), font_size(), 437, &font));
    EXPECT_FALSE(nls_font_find(font_file().data(), 15, 932, &font));
}

TEST(DbcsFont, Glyphs)
{
    nls_font japanese{}, korean{}, chinese{};

    ASSERT_TRUE(nls_font_find(font_file().data(), font_size(), 932, &japanese));
    ASSERT_TRUE(nls_font_find(font_file().data(), font_size(), 949, &korean));
    ASSERT_TRUE(nls_font_find(font_file().data(), font_size(), 936, &chinese));

    // 日, 가 and 中 have glyphs; ASCII and characters no code page has do not.
    const uint8_t *sun = nls_font_wide(&japanese, 0x65E5);

    ASSERT_NE(sun, nullptr);
    EXPECT_FALSE(blank(sun, NLS_FONT_WIDE_SIZE));
    ASSERT_NE(nls_font_wide(&korean, 0xAC00), nullptr);
    ASSERT_NE(nls_font_wide(&chinese, 0x4E2D), nullptr);
    EXPECT_EQ(nls_font_wide(&japanese, 'A'), nullptr);
    EXPECT_EQ(nls_font_wide(&japanese, 0xAC00), nullptr);
    EXPECT_EQ(nls_font_wide(&japanese, 0x1F600), nullptr);

    // Japanese forms differ from the Chinese ones Unifont has by default.
    EXPECT_NE(std::memcmp(sun, nls_font_wide(&chinese, 0x65E5), NLS_FONT_WIDE_SIZE), 0);

    // Code page 932's half-width katakana are narrow glyphs of its single bytes; lead bytes are blank.
    EXPECT_FALSE(blank(japanese.narrow + (0xB1 - 0x80) * 16, 16));
    EXPECT_TRUE(blank(japanese.narrow + (0x81 - 0x80) * 16, 16));

    // Narrow glyphs of pairs are centred: Greek alpha has nothing in the outer 4 columns.
    const uint8_t *alpha = nls_font_wide(&japanese, 0x03B1);

    ASSERT_NE(alpha, nullptr);

    for(int line = 0; line < 16; line++)
    {
        EXPECT_EQ(alpha[line * 2] & 0xF0, 0);
        EXPECT_EQ(alpha[line * 2 + 1] & 0x0F, 0);
    }
}