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
 * @file hangul_tests.cpp
 * @brief Unit tests for FEP's input methods: Hangul composed on the two-set keyboard.
 */

#include <string>

#include <gtest/gtest.h>

#include "hangul.h"

namespace
{

/** Types keys of the two-set keyboard: the syllables finished, then the one being composed after a '|'. */
std::u32string type(const std::string &keys)
{
    ime_hangul     hangul;
    std::u32string out;

    ime_hangul_reset(&hangul);

    for(char key : keys)
    {
        if(key == '<')
        {
            ime_hangul_backspace(&hangul);
            continue;
        }

        uint32_t done = ime_hangul_add(&hangul, ime_hangul_jamo(key));

        if(done) out += (char32_t)done;
    }

    out += U'|';

    if(ime_hangul_current(&hangul)) out += (char32_t)ime_hangul_current(&hangul);

    return out;
}

}  // namespace

TEST(Hangul, Jamo)
{
    EXPECT_EQ(ime_hangul_jamo('r'), U'ㄱ');
    EXPECT_EQ(ime_hangul_jamo('R'), U'ㄲ');
    EXPECT_EQ(ime_hangul_jamo('k'), U'ㅏ');
    EXPECT_EQ(ime_hangul_jamo('K'), U'ㅏ');
    EXPECT_EQ(ime_hangul_jamo('O'), U'ㅒ');
    EXPECT_EQ(ime_hangul_jamo('1'), 0U);
}

TEST(Hangul, Syllables)
{
    EXPECT_EQ(type("gksrmf"), U"한|글");
    EXPECT_EQ(type("dkssudgktpdy"), U"안녕하세|요");
    EXPECT_EQ(type("r"), U"|ㄱ");
    EXPECT_EQ(type("k"), U"|ㅏ");
    EXPECT_EQ(type("rr"), U"ㄱ|ㄱ");
}

TEST(Hangul, CombinedJamo)
{
    // ㅗ and ㅏ make ㅘ; ㄹ and ㄱ make ㄺ, which a vowel splits.
    EXPECT_EQ(type("ghk"), U"|화");
    EXPECT_EQ(type("dlfr"), U"|읽");
    EXPECT_EQ(type("dlfrrh"), U"읽|고");
    EXPECT_EQ(type("ekfrdl"), U"닭|이");
    EXPECT_EQ(type("ekfrl"), U"달|기");
    EXPECT_EQ(type("Ekf"), U"|딸");
}

TEST(Hangul, Backspace)
{
    EXPECT_EQ(type("gks<"), U"|하");
    EXPECT_EQ(type("gks<<"), U"|ㅎ");
    EXPECT_EQ(type("ghk<"), U"|호");
    EXPECT_EQ(type("dlfr<"), U"|일");
    EXPECT_EQ(type("ekfrl<"), U"달|ㄱ");
}