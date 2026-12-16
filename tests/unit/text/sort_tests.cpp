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
 * @file sort_tests.cpp
 * @brief Unit tests for SORT's ordering in lib/text.
 */

#include <cstring>
#include <random>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <text/sort.h>

static std::vector<std::string> sorted(const std::vector<std::string> &in, sort_options options = {})
{
    std::vector<text_line> lines;

    for(const auto &s : in) lines.push_back({s.data(), s.size()});

    EXPECT_TRUE(sort_lines(lines.data(), lines.size(), &options));

    std::vector<std::string> out;

    for(const auto &l : lines) out.emplace_back(l.text, l.length);

    return out;
}

TEST(TextSort, Collating)
{
    EXPECT_EQ(sorted({"pear", "Apple", "banana", "apple", "Cherry"}),
              (std::vector<std::string>{"Apple", "apple", "banana", "Cherry", "pear"}));

    // Accented letters go with their base letters; shorter lines first.
    EXPECT_EQ(sorted({"\xC3\xA9t\xC3\xA9", "ezz", "eta", "et"}),
              (std::vector<std::string>{"et", "eta", "\xC3\xA9t\xC3\xA9", "ezz"}));
    EXPECT_EQ(sorted({"b", "", "a"}), (std::vector<std::string>{"", "a", "b"}));
    EXPECT_EQ(sorted({"10", "9", "1"}), (std::vector<std::string>{"1", "10", "9"}));
}

TEST(TextSort, ReverseIsStable)
{
    sort_options o = {};

    o.reverse = true;
    EXPECT_EQ(sorted({"a", "C", "b", "A", "c"}, o), (std::vector<std::string>{"C", "c", "b", "a", "A"}));
}

TEST(TextSort, Column)
{
    sort_options o = {};

    o.column = 3;
    EXPECT_EQ(sorted({"zzb", "aac", "mma", "x"}, o), (std::vector<std::string>{"x", "mma", "zzb", "aac"}));

    // Columns count characters, not bytes.
    o.column = 2;
    EXPECT_EQ(sorted({"\xC3\xA9z", "ea"}, o), (std::vector<std::string>{"ea", "\xC3\xA9z"}));
}

TEST(TextSort, Binary)
{
    sort_options o = {};

    o.binary = true;
    EXPECT_EQ(sorted({"b", "B", "a", "A"}, o), (std::vector<std::string>{"A", "B", "a", "b"}));
}

TEST(TextSort, CountryTable)
{
    // A Swedish-like table for code page 850: case ignored, and A with diaeresis after Z.
    uint8_t collate[256];

    for(unsigned i = 0; i < 256; i++) collate[i] = (uint8_t)(i >= 'a' && i <= 'z' ? i - 32 : i);

    collate[0x8E] = collate[0x84] = 'Z' + 1;

    sort_options o = {};

    o.codepage = nls_codepage_find(850);
    o.collate  = collate;

    // UTF-8 and code page bytes both weigh as the code page's byte; a character outside the code page goes last.
    EXPECT_EQ(sorted({"\xC3\xA4r", "zeta", "Alfa", "\x84ta", "\xE2\x82\xAC", "beta"}, o),
              (std::vector<std::string>{"Alfa", "beta", "zeta", "\xC3\xA4r", "\x84ta", "\xE2\x82\xAC"}));

    // Without the table, lib/text's own order puts it with A.
    o.collate = nullptr;
    EXPECT_EQ(sorted({"zeta", "\xC3\xA4r", "Alfa"}, o), (std::vector<std::string>{"Alfa", "\xC3\xA4r", "zeta"}));
}

TEST(TextSort, Large)
{
    std::mt19937             random(42);
    std::vector<std::string> in;

    for(int i = 0; i < 100000; i++) in.push_back(std::to_string(random() % 1000000));

    auto out = sorted(in);

    ASSERT_EQ(out.size(), in.size());

    sort_options o = {};

    for(size_t i = 1; i < out.size(); i++)
    {
        text_line a = {out[i - 1].data(), out[i - 1].size()}, b = {out[i].data(), out[i].size()};

        ASSERT_LE(sort_compare(&a, &b, &o), 0);
    }
}