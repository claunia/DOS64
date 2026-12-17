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
 * @file libgen_tests.cpp
 * @brief Tests for the SDK POSIX shim's basename() and dirname(), on DOS paths.
 */

#include <string>

#include <gtest/gtest.h>

// The shim's, renamed for the host, whose C library has its own (CMakeLists.txt).
extern "C" char *shim_basename(char *path);
extern "C" char *shim_dirname(char *path);

namespace
{

std::string base(std::string path) { return shim_basename(path.data()); }

std::string dir(std::string path) { return shim_dirname(path.data()); }

}  // namespace

TEST(Libgen, Basename)
{
    EXPECT_EQ(base("C:\\DOS64\\VDM.EXE"), "VDM.EXE");
    EXPECT_EQ(base("C:/DIR/file.txt"), "file.txt");
    EXPECT_EQ(base("C:\\DIR\\"), "DIR");
    EXPECT_EQ(base("NAME"), "NAME");
    EXPECT_EQ(base("C:\\"), "\\");
    EXPECT_EQ(base("\\"), "\\");
    EXPECT_EQ(base("C:"), ".");
    EXPECT_EQ(base(""), ".");
}

TEST(Libgen, Dirname)
{
    EXPECT_EQ(dir("C:\\DOS64\\VDM.EXE"), "C:\\DOS64");
    EXPECT_EQ(dir("C:/DIR/file.txt"), "C:/DIR");
    EXPECT_EQ(dir("C:\\FILE"), "C:\\");
    EXPECT_EQ(dir("\\FILE"), "\\");
    EXPECT_EQ(dir("C:NAME"), "C:");
    EXPECT_EQ(dir("NAME"), ".");
    EXPECT_EQ(dir("A\\\\B\\"), "A");
    EXPECT_EQ(dir(""), ".");
}