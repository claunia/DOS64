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
 * @file path_tests.cpp
 * @brief Unit tests for path resolution.
 */

#include <map>
#include <string>

#include <gtest/gtest.h>

#include <fs/path.h>

namespace
{

std::map<int, std::string> directories = {
    {2,      "\\DOS\\BIN"},
    {3,              "\\"},
    {4, "\\Long Dir\\Sub"}
};

const char *cwd(void *, int drive)
{
    auto it = directories.find(drive);

    return it == directories.end() ? "\\" : it->second.c_str();
}

/** Resolves on current drive C:, returning "status:kind:drive:result". */
std::string resolve(const char *path, size_t size = FS_PATH_MAX)
{
    char         out[FS_PATH_MAX];
    int          drive;
    fs_path_kind kind;
    auto         status = fs_path_resolve(path, 2, cwd, nullptr, out, size, &drive, &kind);

    if(status != FS_PATH_OK) return "error " + std::to_string(status);

    return std::to_string(kind) + ":" + std::to_string(drive) + ":" + out;
}

}  // namespace

TEST(Path, Absolute)
{
    EXPECT_EQ(resolve("C:\\"), "0:2:C:\\");
    EXPECT_EQ(resolve("c:\\dos\\edit.com"), "0:2:C:\\dos\\edit.com") << "names keep their case";
    EXPECT_EQ(resolve("\\AUTOEXEC.BAT"), "0:2:C:\\AUTOEXEC.BAT");
    EXPECT_EQ(resolve("D:/games//doom/"), "0:3:D:\\games\\doom");
}

TEST(Path, Relative)
{
    EXPECT_EQ(resolve("EDIT.COM"), "0:2:C:\\DOS\\BIN\\EDIT.COM");
    EXPECT_EQ(resolve(""), "0:2:C:\\DOS\\BIN");
    EXPECT_EQ(resolve("..\\HELP"), "0:2:C:\\DOS\\HELP");
    EXPECT_EQ(resolve("E:file.txt"), "0:4:E:\\Long Dir\\Sub\\file.txt") << "another drive's current directory";
    EXPECT_EQ(resolve("D:"), "0:3:D:\\");
}

TEST(Path, DotsAndRoot)
{
    EXPECT_EQ(resolve("C:\\A\\.\\B\\..\\C"), "0:2:C:\\A\\C");
    EXPECT_EQ(resolve("C:\\A\\.."), "0:2:C:\\");
    EXPECT_EQ(resolve("..\\.."), "0:2:C:\\");
    EXPECT_EQ(resolve("..\\..\\.."), "error 2") << "above the root";
    EXPECT_EQ(resolve("C:\\..."), "error 2");
}

TEST(Path, InvalidCharactersAndDrives)
{
    EXPECT_EQ(resolve("C:\\a|b"), "error 2");
    EXPECT_EQ(resolve("C:\\a\"b"), "error 2");
    EXPECT_EQ(resolve("C:\\a:b"), "error 2");
    EXPECT_EQ(resolve("1:\\x"), "error 1");
    EXPECT_EQ(resolve("C:\\*.TXT"), "0:2:C:\\*.TXT") << "wildcards are the caller's business";
}

TEST(Path, Devices)
{
    EXPECT_EQ(resolve("NUL"), "1:-1:NUL");
    EXPECT_EQ(resolve("con"), "1:-1:CON");
    EXPECT_EQ(resolve("C:\\TEMP\\nul.txt"), "1:-1:NUL") << "devices exist in every directory, with any extension";
    EXPECT_EQ(resolve("COM1:"), "1:-1:COM1");
    EXPECT_EQ(resolve("CLOCK$"), "1:-1:CLOCK$");
    EXPECT_EQ(resolve("CONFIG.SYS"), "0:2:C:\\DOS\\BIN\\CONFIG.SYS");
    EXPECT_EQ(resolve("COM5"), "0:2:C:\\DOS\\BIN\\COM5");

    char device[9];

    EXPECT_FALSE(fs_device_name("NUL:X", device));
}

TEST(Path, Network)
{
    EXPECT_EQ(resolve("\\\\server\\share\\dir\\..\\file"), "2:-1:\\\\server\\share\\file");
    EXPECT_EQ(resolve("//server/share"), "2:-1:\\\\server\\share");
    EXPECT_EQ(resolve("\\\\server\\share\\.."), "error 2") << "the share is the root";
    EXPECT_EQ(resolve("\\\\server"), "error 2");
}

TEST(Path, TooLong)
{
    std::string deep = "C:";

    for(int i = 0; i < 60; i++) deep += "\\directory";

    EXPECT_EQ(resolve(deep.c_str()), "error 3");
    EXPECT_EQ(resolve("C:\\abcdef", 6), "error 3");
}

TEST(Path, AsksForDevicesDriversAdd)
{
    char device[9];

    fs_path_set_device_check([](const char *name) { return std::string(name) == "SAMPLE$"; });
    EXPECT_TRUE(fs_device_name("sample$", device));
    EXPECT_STREQ(device, "SAMPLE$");
    EXPECT_TRUE(fs_device_name("SAMPLE$.TXT", device));
    EXPECT_FALSE(fs_device_name("OTHER$", device));
    EXPECT_TRUE(fs_device_name("CON", device));

    fs_path_set_device_check(nullptr);
    EXPECT_FALSE(fs_device_name("SAMPLE$", device));
}