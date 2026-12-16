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
 * @file descript_tests.cpp
 * @brief Unit tests for lib/shell's DESCRIPT.ION handling.
 */

#include <cstdlib>
#include <string>

#include <gtest/gtest.h>

#include <shell/descript.h>

namespace
{

std::string find(const std::string &text, const char *name)
{
    char out[256];

    return shell_description_find(text.data(), text.size(), name, out, sizeof(out)) ? std::string(out) : "<none>";
}

std::string set(const std::string &text, const char *name, const char *description)
{
    char  *result;
    size_t length;

    EXPECT_TRUE(shell_description_set(text.data(), text.size(), name, description, &result, &length));

    std::string out(result, length);

    free(result);
    return out;
}

}  // namespace

TEST(ShellDescript, Find)
{
    std::string text = "memo.txt Memo to Bob about party\r\n\"Long Name.doc\" A long one\r\nDATA,data file\r\n";

    EXPECT_EQ(find(text, "MEMO.TXT"), "Memo to Bob about party");
    EXPECT_EQ(find(text, "long name.doc"), "A long one");
    EXPECT_EQ(find(text, "data"), "data file");
    EXPECT_EQ(find(text, "other"), "<none>");
}

TEST(ShellDescript, Set)
{
    std::string text = set("", "memo.txt", "First");

    EXPECT_EQ(text, "memo.txt First\r\n");

    text = set(text, "Long Name.doc", "Second");
    EXPECT_EQ(text, "memo.txt First\r\n\"Long Name.doc\" Second\r\n");

    text = set(text, "MEMO.TXT", "Changed");
    EXPECT_EQ(text, "\"Long Name.doc\" Second\r\nMEMO.TXT Changed\r\n");

    text = set(text, "long name.doc", nullptr);
    EXPECT_EQ(text, "MEMO.TXT Changed\r\n");

    text = set(text, "memo.txt", "");
    EXPECT_EQ(text, "");
}