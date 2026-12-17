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
 * @file names_tests.cpp
 * @brief Unit tests for libdos64's case-insensitive comparisons and path splitting and joining.
 */

#include <cstdio>
#include <string>

#include <gtest/gtest.h>

#include <dos64/dos64.h>

namespace
{

dos64_path_parts split(const char *path)
{
    dos64_path_parts parts;

    dos64_split_path(path, &parts);
    return parts;
}

std::string make(const char *drive, const char *directory, const char *name, const char *extension)
{
    dos64_path_parts parts{};
    char             buffer[600];

    snprintf(parts.drive, sizeof(parts.drive), "%s", drive);
    snprintf(parts.directory, sizeof(parts.directory), "%s", directory);
    snprintf(parts.name, sizeof(parts.name), "%s", name);
    snprintf(parts.extension, sizeof(parts.extension), "%s", extension);

    const int64_t length = dos64_make_path(&parts, buffer, sizeof(buffer));

    EXPECT_EQ(length, static_cast<int64_t>(std::string(buffer).size()));
    return buffer;
}

}  // namespace

TEST(Names, CompareWithoutCase)
{
    EXPECT_EQ(dos64_stricmp("command.com", "COMMAND.COM"), 0);
    EXPECT_LT(dos64_stricmp("ABC", "abd"), 0);
    EXPECT_GT(dos64_stricmp("abd", "ABC"), 0);
    EXPECT_LT(dos64_stricmp("AB", "abc"), 0);
    EXPECT_GT(dos64_stricmp("abc", "AB"), 0);
    EXPECT_NE(dos64_stricmp("\x81", "\xA1"), 0);  // Bytes past ASCII are compared as they are.
    EXPECT_EQ(dos64_strnicmp("/HELP", "/help me", 5), 0);
    EXPECT_NE(dos64_strnicmp("/HELP", "/help me", 6), 0);
    EXPECT_EQ(dos64_strnicmp("x", "y", 0), 0);
}

TEST(Names, SplitAWholePath)
{
    const dos64_path_parts p = split("C:\\DOS64\\VDM\\VDM.EXE");

    EXPECT_STREQ(p.drive, "C:");
    EXPECT_STREQ(p.directory, "\\DOS64\\VDM\\");
    EXPECT_STREQ(p.name, "VDM");
    EXPECT_STREQ(p.extension, ".EXE");
}

TEST(Names, SplitPartialPaths)
{
    dos64_path_parts p = split("readme");

    EXPECT_STREQ(p.drive, "");
    EXPECT_STREQ(p.directory, "");
    EXPECT_STREQ(p.name, "readme");
    EXPECT_STREQ(p.extension, "");

    p = split("d:archive.tar.gz");
    EXPECT_STREQ(p.drive, "d:");
    EXPECT_STREQ(p.directory, "");
    EXPECT_STREQ(p.name, "archive.tar");
    EXPECT_STREQ(p.extension, ".gz");

    p = split("src/dir.d/file");
    EXPECT_STREQ(p.directory, "src/dir.d/");
    EXPECT_STREQ(p.name, "file");
    EXPECT_STREQ(p.extension, "");

    p = split("\\TEMP\\");
    EXPECT_STREQ(p.directory, "\\TEMP\\");
    EXPECT_STREQ(p.name, "");

    p = split("C:..");
    EXPECT_STREQ(p.drive, "C:");
    EXPECT_STREQ(p.name, "..");
    EXPECT_STREQ(p.extension, "");

    p = split(".profile");
    EXPECT_STREQ(p.name, "");
    EXPECT_STREQ(p.extension, ".profile");

    p = split("1:foo");  // Not a drive.
    EXPECT_STREQ(p.drive, "");
    EXPECT_STREQ(p.name, "1:foo");
}

TEST(Names, SplitCutsLongPartsShort)
{
    const std::string      longest(300, 'N');
    const dos64_path_parts p = split(longest.c_str());

    EXPECT_EQ(std::string(p.name), std::string(DOS64_NAME_MAX - 1, 'N'));
}

TEST(Names, Make)
{
    EXPECT_EQ(make("C:", "\\DOS64\\", "MEM", ".EXE"), "C:\\DOS64\\MEM.EXE");
    EXPECT_EQ(make("C", "\\DOS64", "MEM", "EXE"), "C:\\DOS64\\MEM.EXE");
    EXPECT_EQ(make("", "", "MEM", ""), "MEM");
    EXPECT_EQ(make("", "dir/", "file", ".c"), "dir/file.c");
}

TEST(Names, MakeIntoTooSmallABuffer)
{
    dos64_path_parts parts{};
    char             buffer[8] = "x";

    snprintf(parts.name, sizeof(parts.name), "%s", "LONGNAME");
    EXPECT_EQ(dos64_make_path(&parts, buffer, sizeof(buffer)), -DOS64_E_BUFFER_TOO_SMALL);
    EXPECT_STREQ(buffer, "");
    EXPECT_EQ(dos64_make_path(&parts, buffer, 9), 8);
    EXPECT_STREQ(buffer, "LONGNAME");
}