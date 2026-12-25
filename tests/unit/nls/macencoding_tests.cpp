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
 * @file macencoding_tests.cpp
 * @brief Unit tests for lib/nls's Macintosh encodings, AFP 2's names, with the pairs of DOS64's DBCS.SYS.
 */

#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <nls/macencoding.h>

namespace
{
const std::vector<uint8_t> &dbcs_file()
{
    static const std::vector<uint8_t> file = []
    {
        std::ifstream in(DOS64_DBCS_SYS, std::ios::binary);

        return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {});
    }();

    return file;
}

/** The pairs of a double-byte code page, which the encodings nearest them share. */
const nls_dbcs *pairs(uint16_t codepage)
{
    static nls_dbcs found[4];
    static uint16_t numbers[4];

    for(unsigned i = 0; i < 4; i++)
        if(numbers[i] == codepage || numbers[i] == 0)
        {
            numbers[i] = codepage;
            EXPECT_TRUE(nls_dbcs_find(dbcs_file().data(), dbcs_file().size(), codepage, &found[i]));
            return &found[i];
        }
    return nullptr;
}

std::string FromUtf8(uint16_t codepage, const std::string &text)
{
    const nls_mac_encoding *encoding = nls_mac_encoding_for_codepage(codepage);
    char                    out[256];
    size_t length = nls_mac_from_utf8(encoding, encoding->codepage ? pairs(encoding->codepage) : nullptr, text.data(),
                                      text.size(), out, sizeof(out));

    return length == (size_t)-1 ? std::string("(failed)") : std::string(out, length);
}

std::string ToUtf8(uint16_t codepage, const std::string &text)
{
    const nls_mac_encoding *encoding = nls_mac_encoding_for_codepage(codepage);
    char                    out[256];
    size_t length = nls_mac_to_utf8(encoding, encoding->codepage ? pairs(encoding->codepage) : nullptr, text.data(),
                                    text.size(), out, sizeof(out));

    return length == (size_t)-1 ? std::string("(failed)") : std::string(out, length);
}

/** Both ways: @p utf8 is @p mac in the encoding nearest @p codepage. */
void Both(uint16_t codepage, const std::string &utf8, const std::string &mac)
{
    EXPECT_EQ(mac, FromUtf8(codepage, utf8)) << utf8;
    EXPECT_EQ(utf8, ToUtf8(codepage, mac)) << utf8;
}
}  // namespace

// The encoding nearest each code page, as the roadmap lists them.
TEST(MacEncoding, Nearest)
{
    EXPECT_EQ(0, nls_mac_encoding_for_codepage(437)->number);
    EXPECT_EQ(0, nls_mac_encoding_for_codepage(850)->number);
    EXPECT_EQ(29, nls_mac_encoding_for_codepage(852)->number);
    EXPECT_EQ(7, nls_mac_encoding_for_codepage(866)->number);
    EXPECT_EQ(6, nls_mac_encoding_for_codepage(737)->number);
    EXPECT_EQ(6, nls_mac_encoding_for_codepage(869)->number);
    EXPECT_EQ(35, nls_mac_encoding_for_codepage(857)->number);
    EXPECT_EQ(37, nls_mac_encoding_for_codepage(861)->number);
    EXPECT_EQ(5, nls_mac_encoding_for_codepage(862)->number);
    EXPECT_EQ(4, nls_mac_encoding_for_codepage(864)->number);
    EXPECT_EQ(1, nls_mac_encoding_for_codepage(932)->number);
    EXPECT_EQ(25, nls_mac_encoding_for_codepage(936)->number);
    EXPECT_EQ(3, nls_mac_encoding_for_codepage(949)->number);
    EXPECT_EQ(2, nls_mac_encoding_for_codepage(950)->number);
    EXPECT_EQ(nullptr, nls_mac_encoding_find(99));
    EXPECT_STREQ("Mac Central European", nls_mac_encoding_find(29)->name);
}

// The single-byte encodings.
TEST(MacEncoding, SingleByte)
{
    Both(850, "Caf\xC3\xA9 cr\xC3\xA8me", "Caf\x8E cr\x8Fme");
    Both(850, "Citt\xC3\xA0 gi\xC3\xA0 pi\xC3\xB9", "Citt\x88 gi\x88 pi\x9D");
    Both(850, "A\xC3\xB1o", "A\x96o");
    Both(866, "\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9", "\x90\xF3\xF1\xF1\xEA\xE8\xE9");
    Both(852, "\xC5\x81\xC3\xB3\x64\xC5\xBA", "\xFC\x97\x64\x90");
    Both(737, "\xCE\x95\xCE\xBB\xCE\xBB\xCE\xB7\xCE\xBD\xCE\xB9\xCE\xBA\xCE\xAC", "\xB6\xEC\xEC\xE8\xEE\xE9\xEB\xC0");
    // A character Mac Roman lacks, and an undefined byte.
    EXPECT_EQ("(failed)", FromUtf8(850, "\xD0\xA0"));
    EXPECT_EQ("(failed)", FromUtf8(850, "\xC3"));
}

// Mac Hebrew's right-to-left copies of ASCII's punctuation are undefined, so that names convert back to their bytes.
TEST(MacEncoding, OneByteForEachCharacter)
{
    const nls_mac_encoding *hebrew = nls_mac_encoding_find(5);
    uint32_t                character;

    ASSERT_EQ(1u, nls_mac_decode(hebrew, nullptr, "\xA0", 1, &character));
    EXPECT_EQ((uint32_t)NLS_REPLACEMENT_CHARACTER, character);
    ASSERT_EQ(1u, nls_mac_decode(hebrew, nullptr, " ", 1, &character));
    EXPECT_EQ((uint32_t)' ', character);
    Both(862, "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D", "\xF9\xEC\xE5\xED");
}

// Mac Japanese: Shift-JIS's pairs, with Apple's single bytes for the yen sign and the backslash.
TEST(MacEncoding, Japanese)
{
    Both(932, "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\xE3\x81\xAE\xE3\x83\x95\xE3\x82\xA1\xE3\x82\xA4\xE3\x83\xAB.txt",
         "\x93\xFA\x96\x7B\x8C\xEA\x82\xCC\x83\x74\x83\x40\x83\x43\x83\x8B.txt");
    Both(932, "\xC2\xA5", "\x5C");
    Both(932, "\\", "\x80");
    Both(932, "\xEF\xBD\xB1", "\xB1");  // HALFWIDTH KATAKANA LETTER A
    // Code page 932's NEC row 13 (a circled digit one) is not Mac Japanese's: Apple has it elsewhere.
    EXPECT_NE("\x87\x40", FromUtf8(932, "\xE2\x91\xA0"));
}

// Mac Korean, Chinese Simplified and Traditional: EUC-KR's, GB 2312's and Big Five's pairs.
TEST(MacEncoding, KoreanAndChinese)
{
    Both(949, "\xED\x95\x9C\xEA\xB5\xAD\xEC\x96\xB4", "\xC7\xD1\xB1\xB9\xBE\xEE");
    Both(936, "\xE4\xB8\xAD\xE6\x96\x87\xE7\xAE\x80\xE4\xBD\x93", "\xD6\xD0\xCE\xC4\xBC\xF2\xCC\xE5");
    Both(950, "\xE4\xB8\xAD\xE6\x96\x87\xE7\xB9\x81\xE9\xAB\x94", "\xA4\xA4\xA4\xE5\xC1\x63\xC5\xE9");
    // A pair of code page 949's Unified Hangul Code, which Mac Korean lacks.
    EXPECT_EQ("(failed)", FromUtf8(949, "\xEA\xB0\x82"));
}

// Without the code page's pairs, only the single bytes convert.
TEST(MacEncoding, WithoutPairs)
{
    const nls_mac_encoding *japanese = nls_mac_encoding_find(1);
    char                    out[8];

    EXPECT_EQ(0u, nls_mac_encode(japanese, nullptr, 0x65E5, out));
    EXPECT_EQ(1u, nls_mac_encode(japanese, nullptr, 0xFF71, out));
    EXPECT_EQ((size_t)-1, nls_mac_to_utf8(japanese, nullptr, "\x93\xFA", 2, out, sizeof(out)));
}