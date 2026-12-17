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
 * @file fnmatch_tests.cpp
 * @brief Tests for the SDK POSIX shim's fnmatch().
 */

#include <gtest/gtest.h>

#include "../../../sdk/libdos64/include/fnmatch.h"

TEST(Fnmatch, Wildcards)
{
    EXPECT_EQ(fnmatch("*.txt", "notes.txt", 0), 0);
    EXPECT_EQ(fnmatch("*.txt", "notes.doc", 0), FNM_NOMATCH);
    EXPECT_EQ(fnmatch("n?tes.*", "notes.txt", 0), 0);
    EXPECT_EQ(fnmatch("a*b*c", "aXXbYYc", 0), 0);
    EXPECT_EQ(fnmatch("a*b*c", "aXXbYY", 0), FNM_NOMATCH);
    EXPECT_EQ(fnmatch("", "", 0), 0);
    EXPECT_EQ(fnmatch("*", "", 0), 0);
}

TEST(Fnmatch, Brackets)
{
    EXPECT_EQ(fnmatch("[abc]x", "bx", 0), 0);
    EXPECT_EQ(fnmatch("[a-c]x", "dx", 0), FNM_NOMATCH);
    EXPECT_EQ(fnmatch("[!a-c]x", "dx", 0), 0);
    EXPECT_EQ(fnmatch("[]]", "]", 0), 0);
    EXPECT_EQ(fnmatch("[Cc][Oo][Nn]", "Con", 0), 0);
    EXPECT_EQ(fnmatch("[a", "[a", 0), FNM_NOMATCH);
}

TEST(Fnmatch, CaseAndEscapes)
{
    EXPECT_EQ(fnmatch("README", "readme", 0), FNM_NOMATCH);
    EXPECT_EQ(fnmatch("README", "readme", FNM_CASEFOLD), 0);
    EXPECT_EQ(fnmatch("a\\*", "a*", 0), 0);
    EXPECT_EQ(fnmatch("a\\*", "ab", 0), FNM_NOMATCH);
    EXPECT_EQ(fnmatch("a\\*", "a\\b", FNM_NOESCAPE), 0);
}

TEST(Fnmatch, PathsAndPeriods)
{
    EXPECT_EQ(fnmatch("*", "dir/file", FNM_PATHNAME), FNM_NOMATCH);
    EXPECT_EQ(fnmatch("*/*", "dir/file", FNM_PATHNAME), 0);
    EXPECT_EQ(fnmatch("*\\*", "dir\\file", FNM_PATHNAME | FNM_NOESCAPE), 0);
    EXPECT_EQ(fnmatch("*", ".hidden", FNM_PERIOD), FNM_NOMATCH);
    EXPECT_EQ(fnmatch(".*", ".hidden", FNM_PERIOD), 0);
    EXPECT_EQ(fnmatch("*", ".hidden", 0), 0);
}