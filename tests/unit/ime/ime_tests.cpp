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
 * @file ime_tests.cpp
 * @brief Unit tests for FEP's input methods: the input methods, with the dictionaries the build makes.
 */

#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "ime.h"

namespace
{

const std::vector<uint8_t> &dictionary(const std::string &name)
{
    static std::map<std::string, std::vector<uint8_t>> files;

    if(!files.count(name))
    {
        std::ifstream in(std::string(DOS64_IME_DIR) + "/" + name, std::ios::binary);
        files[name] = std::vector<uint8_t>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }

    return files[name];
}

/** Code page 950 has no simplified characters: a stand-in for its check. */
bool not_simplified(void *, uint32_t c) { return c != U'国' && c != U'种'; }

/** An input method, turned on, and what it gave the program. */
struct session
{
    std::unique_ptr<ime> m = std::make_unique<ime>();
    ime_dict             dict{};
    std::u32string       given;
    std::string          passed;  ///< The keys that passed, as their characters, or {scan} for others.

    explicit session(ime_method method, const char *file, ime_can_show can_show = nullptr)
    {
        const auto &data = dictionary(file);

        EXPECT_TRUE(ime_dict_open(&dict, data.data(), data.size()));
        ime_init(m.get(), method, &dict, can_show, nullptr);
        m->on = true;
    }

    void key(uint16_t word, uint8_t shifts = 0)
    {
        ime_result result = ime_key(m.get(), word, shifts);

        given.append(m->commit, m->commit + m->commit_length);

        if(result == IME_PASS)
            passed += (word & 0xFF) ? std::string(1, (char)word) : "{" + std::to_string(word >> 8) + "}";
    }

    /** Types text: {space}, {enter}, {bs}, {esc}, {left}, {right}, {sleft}, {sright}, {down}, {f7}, {f9}. */
    void type(const std::string &text)
    {
        static const std::map<std::string, std::pair<uint16_t, uint8_t>> named = {
            { "space", {0x3920, 0}},
            { "enter", {0x1C0D, 0}},
            {    "bs", {0x0E08, 0}},
            {   "esc", {0x011B, 0}},
            {  "left", {0x4B00, 0}},
            { "right", {0x4D00, 0}},
            { "sleft", {0x4B00, 1}},
            {"sright", {0x4D00, 1}},
            {  "down", {0x5000, 0}},
            {    "f7", {0x4100, 0}},
            {    "f9", {0x4300, 0}},
            {  "pgdn", {0x5100, 0}},
        };

        for(size_t i = 0; i < text.size(); i++)
        {
            if(text[i] == '{')
            {
                size_t end      = text.find('}', i);
                auto [word, sh] = named.at(text.substr(i + 1, end - i - 1));

                key(word, sh);
                i = end;
                continue;
            }

            uint8_t c = (uint8_t)text[i];
            key((uint16_t)(0x1000 | c), c >= 'A' && c <= 'Z' ? 1 : 0);
        }
    }

    std::u32string shown()
    {
        ime_cell       cells[128];
        size_t         caret;
        size_t         count = ime_composition(m.get(), cells, 128, &caret);
        std::u32string out;

        for(size_t i = 0; i < count; i++) out += (char32_t)cells[i].character;

        return out;
    }

    std::vector<std::string> candidates()
    {
        uint16_t                 chosen;
        const ime_list          *list = ime_candidates(m.get(), &chosen);
        std::vector<std::string> out;

        for(uint16_t i = 0; list && i < list->count; i++) out.push_back(list->items[i]);

        return out;
    }
};

}  // namespace

TEST(Ime, TurnsOnAndOff)
{
    session s(IME_KOREAN, "FEPKO.DIC");

    s.m->on = false;
    s.key(0x3920, IME_CTRL);
    EXPECT_FALSE(s.m->on);
    s.key(0x3920, IME_SHIFT);
    EXPECT_TRUE(s.m->on);
    s.type("gk");
    s.key(0x3920, IME_SHIFT);
    EXPECT_FALSE(s.m->on);
    EXPECT_EQ(s.given, U"하");
    s.type("gk");
    EXPECT_EQ(s.passed, " gk");  // Ctrl+Space, which Korean does not take, and the keys typed while off.

    session j(IME_JAPANESE, "FEPJA.DIC");

    j.m->on = false;
    j.key(0x2900);
    EXPECT_TRUE(j.m->on);
    j.key(0xB200);
    EXPECT_FALSE(j.m->on);
    j.key(0xB700);
    EXPECT_TRUE(j.m->on);
    EXPECT_TRUE(j.m->katakana);
}

TEST(Ime, JapaneseKana)
{
    session s(IME_JAPANESE, "FEPJA.DIC");

    s.type("nihongo");
    EXPECT_EQ(s.shown(), U"にほんご");
    s.type("{bs}{bs}");
    EXPECT_EQ(s.shown(), U"にほ");
    s.type("{enter}");
    EXPECT_EQ(s.given, U"にほ");
    EXPECT_EQ(s.passed, "");

    // Keys pass when nothing is being composed.
    s.type("{enter} ");
    EXPECT_EQ(s.passed, "\r ");

    s.type("a.1");
    EXPECT_EQ(s.shown(), U"あ。１");
    s.type("{esc}");
    EXPECT_EQ(s.shown(), U"");
}

TEST(Ime, JapaneseConversion)
{
    session s(IME_JAPANESE, "FEPJA.DIC");

    s.type("kanji{space}");
    EXPECT_EQ(s.shown(), U"漢字");
    s.type("{space}");
    EXPECT_EQ(s.shown(), U"幹事");
    EXPECT_TRUE(s.candidates().empty());
    s.type("{space}");
    EXPECT_FALSE(s.candidates().empty());
    EXPECT_EQ(s.candidates()[0], "漢字");
    s.type("1");
    s.type("{enter}");
    EXPECT_EQ(s.given, U"漢字");

    // Okurigana: the stem and the first letter of the okurigana's romaji.
    s.given.clear();
    s.type("kaku{space}{enter}");
    EXPECT_EQ(s.given, U"書く");

    // Segments, moved between and resized.
    s.given.clear();
    s.type("nihongonobunshou{space}");
    EXPECT_EQ(s.m->segment_count, 3);
    EXPECT_EQ(s.shown(), U"日本語の文章");
    s.type("{right}{right}{f7}{enter}");
    EXPECT_EQ(s.given, U"日本語のブンショウ");

    // Typing while converting takes the conversion.
    s.given.clear();
    s.type("kanji{space}a");
    EXPECT_EQ(s.given, U"漢字");
    EXPECT_EQ(s.shown(), U"あ");
}

TEST(Ime, JapaneseKanaLock)
{
    session s(IME_JAPANESE, "FEPJA.DIC");

    // ｶﾝｼﾞ typed with Kana Lock, as code page 932's bytes.
    s.key(0x1EB6);
    s.key(0x1EDD);
    s.key(0x1EBC);
    s.key(0x1EDE);
    EXPECT_EQ(s.shown(), U"かんじ");
    s.type("{space}{enter}");
    EXPECT_EQ(s.given, U"漢字");
}

TEST(Ime, Korean)
{
    session s(IME_KOREAN, "FEPKO.DIC");

    s.type("gksrmf");
    EXPECT_EQ(s.given, U"한");
    EXPECT_EQ(s.shown(), U"글");
    s.type(".");
    EXPECT_EQ(s.given, U"한글");
    EXPECT_EQ(s.passed, ".");

    s.type("gks{bs}{bs}{bs}{bs}");
    EXPECT_EQ(s.shown(), U"");
    EXPECT_EQ(s.passed, ".\b");

    // Hanja.
    s.given.clear();
    s.type("wnd{f9}");
    ASSERT_FALSE(s.candidates().empty());
    EXPECT_EQ(s.candidates()[0], "中");
    s.type("1");
    EXPECT_EQ(s.given, U"中");
}

TEST(Ime, Pinyin)
{
    session s(IME_PINYIN, "FEPZH.DIC");

    s.type("zhong");
    ASSERT_FALSE(s.candidates().empty());
    EXPECT_EQ(s.candidates()[0], "中");
    s.type("1");
    EXPECT_EQ(s.given, U"中");

    s.given.clear();
    s.type("zhongguo");
    EXPECT_EQ(s.candidates()[0], "中");
    s.type("{space}");
    EXPECT_EQ(s.shown(), U"中guo");
    EXPECT_EQ(s.candidates()[0], "国");
    s.type("{space}");
    EXPECT_EQ(s.given, U"中国");

    s.given.clear();
    s.type("abc{enter}");
    EXPECT_EQ(s.given, U"abc");
}

TEST(Ime, Zhuyin)
{
    session s(IME_ZHUYIN, "FEPZH.DIC", not_simplified);

    // ㄓㄨㄥ with the first tone.
    s.type("5j/");
    EXPECT_EQ(s.shown(), U"ㄓㄨㄥ");
    s.type(" ");
    ASSERT_FALSE(s.candidates().empty());
    EXPECT_EQ(s.candidates()[0], "中");
    s.type("1");
    EXPECT_EQ(s.given, U"中");

    // ㄍㄨㄛˊ: the second tone; code page 950 shows 國, not 国.
    s.given.clear();
    s.type("eji6");
    EXPECT_EQ(s.candidates()[0], "國");
    s.type("{enter}");
    EXPECT_EQ(s.given, U"國");

    // The next syllable takes the first candidate.
    s.given.clear();
    s.type("5j/ eji6{enter}");
    EXPECT_EQ(s.given, U"中國");
}