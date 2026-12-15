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
 * @file string_tests.cpp
 * @brief Unit tests for the lib/base memory and string functions.
 */

#include <cstring>
#include <string>

#include <gtest/gtest.h>

#include <base/string.h>

TEST(BaseString, MemcpyCopiesBytes)
{
    char dst[8] = {};

    EXPECT_EQ(base_memcpy(dst, "abcdefg", 8), dst);
    EXPECT_STREQ(dst, "abcdefg");
}

TEST(BaseString, MemmoveHandlesOverlapBothWays)
{
    char forward[] = "0123456789";
    base_memmove(forward + 2, forward, 5);
    EXPECT_STREQ(forward, "0101234789");

    char backward[] = "0123456789";
    base_memmove(backward, backward + 2, 5);
    EXPECT_STREQ(backward, "2345656789");
}

TEST(BaseString, MemsetFillsBytes)
{
    unsigned char buffer[5] = {1, 2, 3, 4, 5};

    base_memset(buffer + 1, 0x1AB, 3);
    EXPECT_EQ(buffer[0], 1);
    EXPECT_EQ(buffer[1], 0xAB);
    EXPECT_EQ(buffer[3], 0xAB);
    EXPECT_EQ(buffer[4], 5);
}

TEST(BaseString, MemcmpOrdersUnsignedBytes)
{
    EXPECT_EQ(base_memcmp("abc", "abc", 3), 0);
    EXPECT_LT(base_memcmp("abc", "abd", 3), 0);
    EXPECT_GT(base_memcmp("\xff", "\x01", 1), 0);
    EXPECT_EQ(base_memcmp("abc", "xyz", 0), 0);
}

TEST(BaseString, MemchrFindsByte)
{
    const char *s = "hello";

    EXPECT_EQ(base_memchr(s, 'l', 5), s + 2);
    EXPECT_EQ(base_memchr(s, 'z', 5), nullptr);
    EXPECT_EQ(base_memchr(s, 'o', 4), nullptr);
}

TEST(BaseString, LengthFunctions)
{
    EXPECT_EQ(base_strlen(""), 0u);
    EXPECT_EQ(base_strlen("DOS64"), 5u);
    EXPECT_EQ(base_strnlen("DOS64", 3), 3u);
    EXPECT_EQ(base_strnlen("DOS64", 10), 5u);
}

TEST(BaseString, CompareFunctionsMatchTheCLibrary)
{
    const char *pairs[][2] = {
        {    "",     ""},
        {   "a",     ""},
        {    "",    "a"},
        { "abc",  "abd"},
        { "abc",   "ab"},
        {"\xe9",    "e"},
        {"same", "same"}
    };

    for(auto &p : pairs)
    {
        EXPECT_EQ(base_strcmp(p[0], p[1]) < 0, std::strcmp(p[0], p[1]) < 0) << p[0] << " " << p[1];
        EXPECT_EQ(base_strcmp(p[0], p[1]) == 0, std::strcmp(p[0], p[1]) == 0) << p[0] << " " << p[1];
        EXPECT_EQ(base_strncmp(p[0], p[1], 2) < 0, std::strncmp(p[0], p[1], 2) < 0) << p[0] << " " << p[1];
        EXPECT_EQ(base_strncmp(p[0], p[1], 2) == 0, std::strncmp(p[0], p[1], 2) == 0) << p[0] << " " << p[1];
    }
}

TEST(BaseString, CaseInsensitiveCompare)
{
    EXPECT_EQ(base_strcasecmp("AUTOEXEC.BAT", "autoexec.bat"), 0);
    EXPECT_LT(base_strcasecmp("a", "B"), 0);
    EXPECT_GT(base_strcasecmp("config.sys", "CONFIG"), 0);
    EXPECT_EQ(base_strncasecmp("COMMAND.COM", "command.exe", 8), 0);
    EXPECT_NE(base_strncasecmp("COMMAND.COM", "command.exe", 9), 0);
    EXPECT_EQ(base_strncasecmp("x", "y", 0), 0);
}

TEST(BaseString, CharacterSearch)
{
    const char *s = "C:\\DOS\\EDIT.COM";

    EXPECT_EQ(base_strchr(s, '\\'), s + 2);
    EXPECT_EQ(base_strrchr(s, '\\'), s + 6);
    EXPECT_EQ(base_strchr(s, '\0'), s + std::strlen(s));
    EXPECT_EQ(base_strrchr(s, '/'), nullptr);
}

TEST(BaseString, StrlcpyTruncatesAndTerminates)
{
    char buffer[6];

    EXPECT_EQ(base_strlcpy(buffer, "DOS", sizeof(buffer)), 3u);
    EXPECT_STREQ(buffer, "DOS");
    EXPECT_EQ(base_strlcpy(buffer, "AUTOEXEC", sizeof(buffer)), 8u);
    EXPECT_STREQ(buffer, "AUTOE");
    EXPECT_EQ(base_strlcpy(buffer, "X", 0), 1u);
    EXPECT_STREQ(buffer, "AUTOE");
}

TEST(BaseString, StrlcatAppendsAndTruncates)
{
    char buffer[8] = "C:\\";

    EXPECT_EQ(base_strlcat(buffer, "DOS", sizeof(buffer)), 6u);
    EXPECT_STREQ(buffer, "C:\\DOS");
    EXPECT_EQ(base_strlcat(buffer, "\\EDIT", sizeof(buffer)), 11u);
    EXPECT_STREQ(buffer, "C:\\DOS\\");
}

TEST(BaseString, AsciiCaseConversion)
{
    EXPECT_EQ(base_toupper('a'), 'A');
    EXPECT_EQ(base_toupper('Z'), 'Z');
    EXPECT_EQ(base_toupper('1'), '1');
    EXPECT_EQ(base_tolower('Q'), 'q');
    EXPECT_EQ(base_tolower(0xC9), 0xC9);
}