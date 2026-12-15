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
 * @file format_tests.cpp
 * @brief Unit tests for the lib/base formatter.
 *
 * Most cases are checked against the host C library's snprintf, which follows the C standard.
 */

#include <climits>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <string>

#include <gtest/gtest.h>

#include <base/format.h>

namespace
{

std::string host(const char *format, ...)
{
    char    buffer[512];
    va_list args;

    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);

    return buffer;
}

std::string ours(const char *format, ...)
{
    char    buffer[512];
    va_list args;

    va_start(args, format);
    base_vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);

    return buffer;
}

}  // namespace

#define EXPECT_LIKE_HOST(...) EXPECT_EQ(ours(__VA_ARGS__), host(__VA_ARGS__))

TEST(BaseFormat, PlainText)
{
    EXPECT_LIKE_HOST("");
    EXPECT_LIKE_HOST("DOS64");
    EXPECT_LIKE_HOST("100%%");
}

TEST(BaseFormat, SignedIntegers)
{
    EXPECT_LIKE_HOST("%d|%i|%d|%d", 0, 42, -42, INT_MIN);
    EXPECT_LIKE_HOST("%+d|% d|%+d|% d", 5, 5, -5, -5);
    EXPECT_LIKE_HOST("%5d|%-5d|%05d|%-05d", -42, -42, -42, -42);
    EXPECT_LIKE_HOST("%.3d|%8.3d|%-8.3d|%08.3d", -7, -7, -7, -7);
    EXPECT_LIKE_HOST("%.0d|%5.0d|%+.0d", 0, 0, 0);
    EXPECT_LIKE_HOST("%lld|%lld", LLONG_MIN, LLONG_MAX);
    EXPECT_LIKE_HOST("%ld|%hd|%hhd", LONG_MIN, (short)-1234, (signed char)-12);
    EXPECT_LIKE_HOST("%jd|%zd|%td", (intmax_t)-9, (ptrdiff_t)-10, (ptrdiff_t)11);
}

TEST(BaseFormat, UnsignedIntegers)
{
    EXPECT_LIKE_HOST("%u|%u|%llu", 0u, UINT_MAX, ULLONG_MAX);
    EXPECT_LIKE_HOST("%x|%X|%#x|%#X|%#x", 0xBEEFu, 0xBEEFu, 0xBEEFu, 0xBEEFu, 0u);
    EXPECT_LIKE_HOST("%o|%#o|%#o|%#.0o|%#5o", 8u, 8u, 0u, 0u, 8u);
    EXPECT_LIKE_HOST("%08x|%#010x|%-#10x|%.6x", 0x1Fu, 0x1Fu, 0x1Fu, 0x1Fu);
    EXPECT_LIKE_HOST("%hhx|%hx|%zx|%llx", (unsigned char)0xFE, (unsigned short)0xFFFE, (size_t)0x123, 0xFFFFFFFFFFULL);
    EXPECT_LIKE_HOST("%.0u|%.0x|%#.0x", 0u, 0u, 0u);
}

TEST(BaseFormat, CharactersAndStrings)
{
    EXPECT_LIKE_HOST("%c|%3c|%-3c|", 'A', 'B', 'C');
    EXPECT_LIKE_HOST("%s|%8s|%-8s|%.3s|%8.3s|", "DOS", "DOS", "DOS", "COMMAND", "COMMAND");
    EXPECT_LIKE_HOST("%.*s|%*s|%-*s|", 2, "ABCD", 6, "x", 4, "y");
    EXPECT_LIKE_HOST("%*d|%.*d", -6, 12, -1, 7);
}

TEST(BaseFormat, NullStringPrintsNull)
{
    const char *null_string = nullptr;

    EXPECT_EQ(ours("%s", null_string), "(null)");
    EXPECT_EQ(ours("%.2s", null_string), "(n");
}

TEST(BaseFormat, Pointers)
{
    EXPECT_EQ(ours("%p", (void *)0xFFFF800000001000ULL), "0xffff800000001000");
    EXPECT_EQ(ours("%p", (void *)nullptr), "0x0");
    EXPECT_EQ(ours("[%8p]", (void *)0x1A), "[    0x1a]");
    EXPECT_EQ(ours("[%-6p]", (void *)0x1A), "[0x1a  ]");
}

TEST(BaseFormat, UnknownConversionIsPrintedUnchanged) { EXPECT_EQ(ours("%y|%5k|%"), "%y|%5k|%"); }

TEST(BaseFormat, SnprintfTruncatesAndReportsFullLength)
{
    char buffer[6];

    EXPECT_EQ(base_snprintf(buffer, sizeof(buffer), "%s-%d", "AUTOEXEC", 64), 11);
    EXPECT_STREQ(buffer, "AUTOE");
    EXPECT_EQ(base_snprintf(buffer, sizeof(buffer), "%d", 7), 1);
    EXPECT_STREQ(buffer, "7");
    EXPECT_EQ(base_snprintf(nullptr, 0, "%d", 12345), 5);
}

TEST(BaseFormat, FormatSendsEveryCharacterToTheSink)
{
    std::string collected;
    int n = base_format([](void *context, char c) { static_cast<std::string *>(context)->push_back(c); }, &collected,
                        "%s=%04X", "AX", 0x4C00);

    EXPECT_EQ(n, 7);
    EXPECT_EQ(collected, "AX=4C00");
}