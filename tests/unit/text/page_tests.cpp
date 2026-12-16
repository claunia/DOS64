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
 * @file page_tests.cpp
 * @brief Unit tests for MORE's rows and command line in lib/text.
 */

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <text/page.h>

namespace
{
void collect(void *context, const char *text, size_t length, bool full)
{ static_cast<std::vector<std::string> *>(context)->push_back(std::string(text, length) + (full ? "|" : "")); }

std::vector<std::string> rows(const char *text, unsigned width, unsigned tab = MORE_TAB_SIZE)
{
    std::vector<std::string> out;
    text_line                line = {text, strlen(text)};

    EXPECT_EQ(more_rows(&line, width, tab, collect, &out), out.size());

    return out;
}
}  // namespace

TEST(TextPage, Rows)
{
    EXPECT_EQ(rows("", 10), (std::vector<std::string>{""}));
    EXPECT_EQ(rows("short", 10), (std::vector<std::string>{"short"}));

    // A row that fills the width is marked full, and a line that ends with one has no empty row after it.
    EXPECT_EQ(rows("0123456789", 10), (std::vector<std::string>{"0123456789|"}));
    EXPECT_EQ(rows("0123456789ab", 10), (std::vector<std::string>{"0123456789|", "ab"}));

    // Characters, not bytes, fill a row.
    EXPECT_EQ(rows("\xC3\xA9\xC3\xA9\xC3\xA9", 2), (std::vector<std::string>{"\xC3\xA9\xC3\xA9|", "\xC3\xA9"}));
}

TEST(TextPage, Tabs)
{
    EXPECT_EQ(rows("a\tb", 20), (std::vector<std::string>{"a       b"}));
    EXPECT_EQ(rows("a\tb", 20, 4), (std::vector<std::string>{"a   b"}));
    EXPECT_EQ(rows("a\tb", 20, 0), (std::vector<std::string>{"a\tb"}));

    // A tab stops at the end of the row.
    EXPECT_EQ(rows("abcdef\tg", 8, 4), (std::vector<std::string>{"abcdef  |", "g"}));
}

TEST(TextPage, Parse)
{
    char         a0[] = "MORE", a1[] = "/e", a2[] = "/C", a3[] = "/T4", a4[] = "+10", a5[] = "one.txt", a6[] = "/S",
                 a7[]   = "/P";
    char        *argv[] = {a0, a1, a2, a3, a4, a5, a6, a7};
    more_options o;

    ASSERT_TRUE(more_parse(8, argv, &o));
    EXPECT_TRUE(o.extended);
    EXPECT_TRUE(o.clear);
    EXPECT_TRUE(o.squeeze);
    EXPECT_TRUE(o.form_feeds);
    EXPECT_EQ(o.tab_size, 4u);
    EXPECT_EQ(o.skip, 10ul);
    ASSERT_EQ(o.file_count, 1u);
    EXPECT_STREQ(o.files[0], "one.txt");
    free(o.files);

    char  b1[]  = "/X";
    char *bad[] = {a0, b1};

    EXPECT_FALSE(more_parse(2, bad, &o));
    EXPECT_STREQ(o.bad, "/X");
    free(o.files);

    char  c1[]      = "/T0";
    char *bad_tab[] = {a0, c1};

    EXPECT_FALSE(more_parse(2, bad_tab, &o));
    free(o.files);
}