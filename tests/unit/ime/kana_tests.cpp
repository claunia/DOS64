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
 * @file kana_tests.cpp
 * @brief Unit tests for FEP's input methods: romaji, hiragana, katakana and half-width katakana.
 */

#include <string>

#include <gtest/gtest.h>

#include "kana.h"

namespace
{

/** Turns romaji into kana; what is left of the romaji goes in @p rest. */
std::u32string romaji(const std::string &typed, bool final, std::string *rest = nullptr)
{
    std::u32string out;
    char           pending[32];
    size_t         length = 0;

    for(char c : typed)
    {
        uint32_t kana[16];

        pending[length++] = c;
        size_t made       = ime_romaji(pending, &length, false, kana, 16);
        out.append(kana, kana + made);
    }

    if(final)
    {
        uint32_t kana[16];
        size_t   made = ime_romaji(pending, &length, true, kana, 16);
        out.append(kana, kana + made);
    }

    if(rest) *rest = std::string(pending, length);

    return out;
}

}  // namespace

TEST(Romaji, Syllables)
{
    EXPECT_EQ(romaji("kanji", true), U"かんじ");
    EXPECT_EQ(romaji("nihongo", true), U"にほんご");
    EXPECT_EQ(romaji("shinbun", true), U"しんぶん");
    EXPECT_EQ(romaji("tukue", true), U"つくえ");
    EXPECT_EQ(romaji("chotto", true), U"ちょっと");
    EXPECT_EQ(romaji("matcha", true), U"まっちゃ");
    EXPECT_EQ(romaji("kyouto", true), U"きょうと");
    EXPECT_EQ(romaji("fairu", true), U"ふぁいる");
    EXPECT_EQ(romaji("xtu", true), U"っ");
    EXPECT_EQ(romaji("la", true), U"ぁ");
}

TEST(Romaji, N)
{
    EXPECT_EQ(romaji("nn", true), U"ん");
    EXPECT_EQ(romaji("kin'en", true), U"きんえん");
    EXPECT_EQ(romaji("hon", true), U"ほん");

    std::string rest;

    EXPECT_EQ(romaji("hon", false, &rest), U"ほ");
    EXPECT_EQ(rest, "n");
    EXPECT_EQ(romaji("ky", false, &rest), U"");
    EXPECT_EQ(rest, "ky");
}

TEST(Romaji, NotKana)
{
    // Letters that make no kana stay as letters once nothing can follow them.
    EXPECT_EQ(romaji("q", true), U"q");
    EXPECT_EQ(romaji("kq", true), U"kq");
}

TEST(Kana, KatakanaAndHiragana)
{
    EXPECT_EQ(ime_katakana(U'か'), U'カ');
    EXPECT_EQ(ime_katakana(U'ゃ'), U'ャ');
    EXPECT_EQ(ime_katakana(U'A'), U'A');
    EXPECT_EQ(ime_hiragana(U'ン'), U'ん');
    EXPECT_EQ(ime_hiragana(U'ー'), U'ー');
}

TEST(Kana, HalfWidth)
{
    uint32_t out[2];

    ASSERT_EQ(ime_halfwidth(U'か', out), 1U);
    EXPECT_EQ(out[0], U'ｶ');
    ASSERT_EQ(ime_halfwidth(U'が', out), 2U);
    EXPECT_EQ(out[0], U'ｶ');
    EXPECT_EQ(out[1], U'ﾞ');
    ASSERT_EQ(ime_halfwidth(U'ぱ', out), 2U);
    EXPECT_EQ(out[0], U'ﾊ');
    EXPECT_EQ(out[1], U'ﾟ');
    ASSERT_EQ(ime_halfwidth(U'ッ', out), 1U);
    EXPECT_EQ(out[0], U'ｯ');
    ASSERT_EQ(ime_halfwidth(U'ヴ', out), 2U);
    EXPECT_EQ(out[0], U'ｳ');
    EXPECT_EQ(ime_halfwidth(U'漢', out), 0U);
}

TEST(Kana, FromHalfWidth)
{
    bool replace;

    EXPECT_EQ(ime_from_halfwidth(U'ｶ', 0, &replace), U'か');
    EXPECT_FALSE(replace);
    EXPECT_EQ(ime_from_halfwidth(U'ﾞ', U'か', &replace), U'が');
    EXPECT_TRUE(replace);
    EXPECT_EQ(ime_from_halfwidth(U'ﾟ', U'ほ', &replace), U'ぽ');
    EXPECT_TRUE(replace);
    EXPECT_EQ(ime_from_halfwidth(U'ﾟ', U'か', &replace), U'゜');
    EXPECT_FALSE(replace);
    EXPECT_EQ(ime_from_halfwidth(U'ﾞ', U'う', &replace), U'ゔ');
    EXPECT_EQ(ime_from_halfwidth(U'ｰ', 0, &replace), U'ー');
    EXPECT_EQ(ime_from_halfwidth(U'A', 0, &replace), 0U);
}

TEST(Kana, FullWidthAndOkuri)
{
    EXPECT_EQ(ime_fullwidth('.'), U'。');
    EXPECT_EQ(ime_fullwidth('-'), U'ー');
    EXPECT_EQ(ime_fullwidth('1'), U'１');
    EXPECT_EQ(ime_fullwidth('!'), U'！');
    EXPECT_EQ(ime_okuri_letter(U'く'), 'k');
    EXPECT_EQ(ime_okuri_letter(U'し'), 's');
    EXPECT_EQ(ime_okuri_letter(U'じ'), 'j');
    EXPECT_EQ(ime_okuri_letter(U'っ'), 't');
    EXPECT_EQ(ime_okuri_letter(U'い'), 'i');
    EXPECT_EQ(ime_okuri_letter(U'ん'), 'n');
    EXPECT_EQ(ime_okuri_letter(U'カ'), 0);
}