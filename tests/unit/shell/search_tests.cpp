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
 * @file search_tests.cpp
 * @brief Unit tests for lib/shell's text searches.
 */

#include <cstring>
#include <string>

#include <gtest/gtest.h>

#include <shell/search.h>

static long find(const char *pattern, const char *text, unsigned flags = 0, size_t *found = nullptr)
{ return shell_search(pattern, strlen(pattern), text, strlen(text), flags, found); }

TEST(ShellSearch, Plain)
{
    EXPECT_EQ(find("color", "set COLOR=red"), 4);
    EXPECT_EQ(find("color", "set COLOR=red", SHELL_SEARCH_CASE), -1);
    EXPECT_EQ(find("COLOR", "set COLOR=red", SHELL_SEARCH_CASE), 4);
    EXPECT_EQ(find("blue", "set COLOR=red"), -1);
    EXPECT_EQ(find("a", "banana"), 1);
    EXPECT_EQ(find("a", "banana", SHELL_SEARCH_LAST), 5);
    EXPECT_EQ(find("", "banana"), -1);
    EXPECT_EQ(find("nana", "ban"), -1);
}

TEST(ShellSearch, Wildcards)
{
    size_t found = 0;

    EXPECT_EQ(find("Ju[nl][ey]", "Meet in July"), 8);
    EXPECT_EQ(find("Ju[nl][ey]", "Meet in Juny"), 8);
    EXPECT_EQ(find("Ju[nl][ey]", "Meet in Jury"), -1);
    EXPECT_EQ(find("c?t", "the cat sat"), 4);
    EXPECT_EQ(find("c*t", "the cart sat", 0, &found), 4);
    EXPECT_EQ(found, 4u);
    EXPECT_EQ(find("[!a]b", "abcb"), 2);
    EXPECT_EQ(find("[a-c]x", "zzBx"), 2);
    EXPECT_EQ(find("[a-c]x", "zzBx", SHELL_SEARCH_CASE), -1);
}

TEST(ShellSearch, Literal)
{
    EXPECT_EQ(find("?", "why?", SHELL_SEARCH_LITERAL), 3);
    EXPECT_EQ(find("[x]", "a[x]", SHELL_SEARCH_LITERAL), 1);
    EXPECT_EQ(find("a*", "abc", SHELL_SEARCH_LITERAL), -1);
}

TEST(ShellSearch, Bytes)
{
    const char text[] = {'A', '\0', 'c', 'e', '\0', 'B'};
    const char hex[]  = {'\0', 'c', 'e'};

    EXPECT_EQ(shell_search(hex, sizeof(hex), text, sizeof(text), SHELL_SEARCH_CASE | SHELL_SEARCH_LITERAL, nullptr), 1);
}

TEST(ShellSearch, Hexadecimal)
{
    unsigned char out[8];

    EXPECT_EQ(shell_search_hex("41 63 65", out, sizeof(out)), 3);
    EXPECT_EQ(out[0], 0x41);
    EXPECT_EQ(out[2], 0x65);
    EXPECT_EQ(shell_search_hex("4163ff", out, sizeof(out)), 3);
    EXPECT_EQ(out[2], 0xFF);
    EXPECT_EQ(shell_search_hex("4", out, sizeof(out)), -1);
    EXPECT_EQ(shell_search_hex("zz", out, sizeof(out)), -1);
    EXPECT_EQ(shell_search_hex("41 42", out, 1), -1);
}