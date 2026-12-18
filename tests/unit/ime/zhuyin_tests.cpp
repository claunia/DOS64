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
 * @file zhuyin_tests.cpp
 * @brief Unit tests for FEP's input methods: zhuyin and its pinyin.
 */

#include <string>

#include <gtest/gtest.h>

#include "zhuyin.h"

namespace
{

/** The pinyin of the keys of a syllable. */
std::string pinyin(const std::string &keys)
{
    uint32_t parts[IME_ZHUYIN_PARTS] = {0, 0, 0};
    char     out[IME_PINYIN_MAX];

    for(char key : keys)
    {
        int      part;
        uint32_t symbol = ime_zhuyin_symbol(key, &part);

        if(symbol) parts[part] = symbol;
    }

    return ime_zhuyin_pinyin(parts, out) ? std::string(out) : std::string("-");
}

}  // namespace

TEST(Zhuyin, Keys)
{
    int part;

    EXPECT_EQ(ime_zhuyin_symbol('1', &part), U'ㄅ');
    EXPECT_EQ(part, IME_ZHUYIN_INITIAL);
    EXPECT_EQ(ime_zhuyin_symbol('u', &part), U'ㄧ');
    EXPECT_EQ(part, IME_ZHUYIN_MEDIAL);
    EXPECT_EQ(ime_zhuyin_symbol('/', &part), U'ㄥ');
    EXPECT_EQ(part, IME_ZHUYIN_FINAL);
    EXPECT_EQ(ime_zhuyin_symbol('3', &part), 0U);
    EXPECT_EQ(ime_zhuyin_tone(' '), 1);
    EXPECT_EQ(ime_zhuyin_tone('6'), 2);
    EXPECT_EQ(ime_zhuyin_tone('7'), 5);
    EXPECT_EQ(ime_zhuyin_tone('a'), 0);
    EXPECT_EQ(ime_zhuyin_tone_mark(4), U'ˋ');
    EXPECT_EQ(ime_zhuyin_tone_mark(1), 0U);
}

TEST(Zhuyin, Pinyin)
{
    EXPECT_EQ(pinyin("5j/"), "zhong");  // ㄓㄨㄥ
    EXPECT_EQ(pinyin("ej"), "gu");      // ㄍㄨ
    EXPECT_EQ(pinyin("ejo"), "gui");    // ㄍㄨㄟ
    EXPECT_EQ(pinyin("eji"), "guo");    // ㄍㄨㄛ
    EXPECT_EQ(pinyin("sm"), "nv");      // ㄋㄩ
    EXPECT_EQ(pinyin("rm"), "ju");      // ㄐㄩ
    EXPECT_EQ(pinyin("rm,"), "jue");    // ㄐㄩㄝ
    EXPECT_EQ(pinyin("vm/"), "xiong");  // ㄒㄩㄥ
    EXPECT_EQ(pinyin("u"), "yi");       // ㄧ
    EXPECT_EQ(pinyin("u."), "you");     // ㄧㄡ
    EXPECT_EQ(pinyin("xu."), "liu");    // ㄌㄧㄡ
    EXPECT_EQ(pinyin("ji"), "wo");      // ㄨㄛ
    EXPECT_EQ(pinyin("j/"), "weng");    // ㄨㄥ
    EXPECT_EQ(pinyin("m0"), "yuan");    // ㄩㄢ
    EXPECT_EQ(pinyin("g"), "shi");      // ㄕ
    EXPECT_EQ(pinyin("1"), "-");        // ㄅ alone
    EXPECT_EQ(pinyin("-"), "er");       // ㄦ
    EXPECT_EQ(pinyin("1u"), "bi");      // ㄅㄧ
    EXPECT_EQ(pinyin("rj"), "-");       // ㄐㄨ is no syllable
}