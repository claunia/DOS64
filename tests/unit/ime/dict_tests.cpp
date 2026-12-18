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
 * @file dict_tests.cpp
 * @brief Unit tests for FEP's input methods: the input methods' dictionaries.
 */

#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "dict.h"

namespace
{

void put32(std::vector<uint8_t> &out, size_t at, uint32_t value)
{
    for(int i = 0; i < 4; i++) out[at + i] = (uint8_t)(value >> (8 * i));
}

/** A dictionary file, made as tools/nls/gen_ime.py makes them. */
std::vector<uint8_t> make(const std::map<std::string, std::vector<std::string>> &entries)
{
    std::vector<uint8_t> out(IME_DICT_HEADER_SIZE + 4 * entries.size());
    size_t               i = 0;

    std::memcpy(out.data(), IME_DICT_MAGIC, 8);
    out[8]  = IME_DICT_VERSION;
    out[10] = IME_DICT_CHINESE;
    put32(out, 12, (uint32_t)entries.size());
    put32(out, 16, IME_DICT_HEADER_SIZE);

    for(const auto &[reading, candidates] : entries)
    {
        put32(out, IME_DICT_HEADER_SIZE + 4 * i++, (uint32_t)out.size());
        out.insert(out.end(), reading.begin(), reading.end());
        out.push_back(0);

        for(const auto &candidate : candidates)
        {
            out.insert(out.end(), candidate.begin(), candidate.end());
            out.push_back(0);
        }

        out.push_back(0);
    }

    out.push_back(0);
    put32(out, 20, (uint32_t)out.size());

    return out;
}

}  // namespace

TEST(Dict, Finds)
{
    auto     file = make({
        {  "hao", {"3好", "4号"}},
        {   "ni",        {"3你"}},
        {"zhong", {"1中", "4重"}}
    });
    ime_dict dict;

    ASSERT_TRUE(ime_dict_open(&dict, file.data(), file.size()));
    EXPECT_EQ(dict.count, 3U);
    EXPECT_EQ(dict.language, IME_DICT_CHINESE);

    const char *c = ime_dict_find(&dict, "zhong", 5);

    ASSERT_NE(c, nullptr);
    EXPECT_STREQ(c, "1中");
    c = ime_dict_next(c);
    ASSERT_NE(c, nullptr);
    EXPECT_STREQ(c, "4重");
    EXPECT_EQ(ime_dict_next(c), nullptr);

    EXPECT_STREQ(ime_dict_find(&dict, "hao", 3), "3好");
    EXPECT_STREQ(ime_dict_find(&dict, "nihao", 2), "3你");
    EXPECT_EQ(ime_dict_find(&dict, "zhon", 4), nullptr);
    EXPECT_EQ(ime_dict_find(&dict, "zhongg", 6), nullptr);
    EXPECT_EQ(ime_dict_find(&dict, "a", 1), nullptr);
}

TEST(Dict, RefusesDamaged)
{
    auto     file = make({
        {"ni", {"3你"}}
    });
    ime_dict dict;

    EXPECT_FALSE(ime_dict_open(&dict, file.data(), file.size() - 1));

    auto bad = file;
    bad[0]   = 'X';
    EXPECT_FALSE(ime_dict_open(&dict, bad.data(), bad.size()));

    bad = file;
    put32(bad, IME_DICT_HEADER_SIZE, (uint32_t)bad.size());
    EXPECT_FALSE(ime_dict_open(&dict, bad.data(), bad.size()));

    bad = file;
    put32(bad, 12, 1000);
    EXPECT_FALSE(ime_dict_open(&dict, bad.data(), bad.size()));
}