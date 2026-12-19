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
 * @file fdnpkg_tests.cpp
 * @brief Tests of PKG's reading of FreeDOS's FDNPKG.CFG.
 */

#include <gtest/gtest.h>

#include "fdnpkg.h"

TEST(Fdnpkg, Repositories)
{
    // As FreeDOS 1.3's fdnpkg.cfg has them, among its other settings and comments.
    const char text[] = "# FDNPKG configuration file\r\n"
                        "maxcachetime 7200\r\n"
                        "# REPO http://example.org/commented\r\n"
                        "REPO http://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/repositories/1.3/base\r\n"
                        "\r\n"
                        "  repo\thttp://example.org/1.3/util/   # a comment after it\r\n"
                        "REPOSITORY http://example.org/not-this\r\n"
                        "REPO\r\n"
                        "REPO D:\\PACKAGES\\GAMES\\\n"
                        "dir games c:\\games\n";
    char       locations[8][100];

    ASSERT_EQ(fdnpkg_repositories(text, locations[0], 100, 8), 3);
    EXPECT_STREQ(locations[0], "http://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/repositories/1.3/base");
    EXPECT_STREQ(locations[1], "http://example.org/1.3/util");
    EXPECT_STREQ(locations[2], "D:\\PACKAGES\\GAMES");

    // No more than asked for, and none too long for the room given.
    EXPECT_EQ(fdnpkg_repositories(text, locations[0], 100, 1), 1);
    EXPECT_EQ(fdnpkg_repositories(text, locations[0], 30, 8), 2);
    EXPECT_STREQ(locations[0], "http://example.org/1.3/util");
}

TEST(Fdnpkg, Names)
{
    char name[32];

    fdnpkg_repository_name("fd", "http://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/repositories/1.3/base", name,
                           sizeof(name));
    EXPECT_STREQ(name, "FD-BASE");
    fdnpkg_repository_name("FD", "D:\\PACKAGES\\GAMES", name, sizeof(name));
    EXPECT_STREQ(name, "FD-GAMES");
    fdnpkg_repository_name("FREEDOS", "http://example.org/a-very-long-group-name-indeed", name, 16);
    EXPECT_STREQ(name, "FREEDOS-A-VERY-");
}