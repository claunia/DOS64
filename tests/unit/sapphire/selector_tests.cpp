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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file selector_tests.cpp
 * @brief Unit tests for the host's file selector logic (D402): selector.c's patterns and paths.
 *
 * The directory scan (selector_scan.c) needs dos64_find_* and is verified in a booted VM.
 */

#include <gtest/gtest.h>

#include <cstring>

#include "selector.h"

namespace
{

TEST(SelectorPattern, NullAndEmptyMatchEverything)
{
    EXPECT_TRUE(selector_name_matches(nullptr, "ANY.FILE"));
    EXPECT_TRUE(selector_name_matches("", "ANY.FILE"));
    EXPECT_TRUE(selector_name_matches("*.*", "ANY.FILE"));
    EXPECT_TRUE(selector_name_matches("*.*", "NOEXT"));
    EXPECT_TRUE(selector_name_matches("*", "NOEXT"));
}

TEST(SelectorPattern, StarAndQuestionMark)
{
    EXPECT_TRUE(selector_name_matches("*.APP", "MAXVIEW.APP"));
    EXPECT_TRUE(selector_name_matches("*.APP", "maxview.app"));
    EXPECT_TRUE(selector_name_matches("*.APP", "A.APP"));
    EXPECT_FALSE(selector_name_matches("*.APP", "MAXVIEW.EXE"));
    EXPECT_FALSE(selector_name_matches("*.APP", "NOEXT"));

    EXPECT_TRUE(selector_name_matches("CAL?.ACC", "CALC.ACC"));
    EXPECT_TRUE(selector_name_matches("CAL?.ACC", "CAL1.ACC"));
    EXPECT_FALSE(selector_name_matches("CAL?.ACC", "CALCI.ACC"));

    EXPECT_TRUE(selector_name_matches("CLOCK.*", "CLOCK.ACC"));
    EXPECT_TRUE(selector_name_matches("*LOCK.ACC", "CLOCK.ACC"));
    EXPECT_FALSE(selector_name_matches("*.A", "CLOCK.ACC"));
    EXPECT_TRUE(selector_name_matches("*.A*", "CLOCK.ACC"));

    EXPECT_FALSE(selector_name_matches("*.APP", nullptr));
}

TEST(SelectorPath, JoinPutsOneBackslash)
{
    char out[64];

    selector_join("C:\\DOS64", "SAPPHIRE", out, sizeof(out));
    EXPECT_STREQ(out, "C:\\DOS64\\SAPPHIRE");

    selector_join("C:\\", "DOS64", out, sizeof(out));
    EXPECT_STREQ(out, "C:\\DOS64");

    selector_join("C:\\DOS64\\", "SAPPHIRE", out, sizeof(out));
    EXPECT_STREQ(out, "C:\\DOS64\\SAPPHIRE");
}

TEST(SelectorPath, AbsoluteDetection)
{
    EXPECT_TRUE(selector_path_is_absolute("C:\\DOS64"));
    EXPECT_TRUE(selector_path_is_absolute("c:\\dos64"));
    EXPECT_TRUE(selector_path_is_absolute("\\DOS64"));
    /* Drive-qualified paths go through unchanged: the kernel resolves them against the drive. */
    EXPECT_TRUE(selector_path_is_absolute("C:"));
    EXPECT_TRUE(selector_path_is_absolute("C:FOO.TXT"));
    EXPECT_FALSE(selector_path_is_absolute("DOS64\\SAPPHIRE"));
    EXPECT_FALSE(selector_path_is_absolute(""));
    EXPECT_FALSE(selector_path_is_absolute(nullptr));
}

TEST(SelectorPath, NormalizeDropsTrailingBackslashButTheRoots)
{
    char out[64];

    selector_normalize("C:\\DOS64\\", out, sizeof(out));
    EXPECT_STREQ(out, "C:\\DOS64");

    selector_normalize("C:\\", out, sizeof(out));
    EXPECT_STREQ(out, "C:\\");

    selector_normalize("\\", out, sizeof(out));
    EXPECT_STREQ(out, "\\");

    selector_normalize("C:\\DOS64", out, sizeof(out));
    EXPECT_STREQ(out, "C:\\DOS64");

    selector_normalize("", out, sizeof(out));
    EXPECT_STREQ(out, "");
}

TEST(SelectorPath, ParentWalksUpToTheRoot)
{
    char out[64];

    EXPECT_TRUE(selector_parent("C:\\DOS64\\SAPPHIRE", out, sizeof(out)));
    EXPECT_STREQ(out, "C:\\DOS64");

    EXPECT_TRUE(selector_parent("C:\\DOS64", out, sizeof(out)));
    EXPECT_STREQ(out, "C:\\");

    EXPECT_TRUE(selector_parent("\\DOS64", out, sizeof(out)));
    EXPECT_STREQ(out, "\\");

    /* The roots have no parent. */
    EXPECT_FALSE(selector_parent("C:\\", out, sizeof(out)));
    EXPECT_FALSE(selector_parent("\\", out, sizeof(out)));
    EXPECT_FALSE(selector_parent("C:", out, sizeof(out)));
    EXPECT_FALSE(selector_parent("NAME.FILE", out, sizeof(out)));
    EXPECT_FALSE(selector_parent("", out, sizeof(out)));
}

TEST(SelectorPath, RootDetection)
{
    EXPECT_TRUE(selector_path_is_root("C:\\"));
    EXPECT_TRUE(selector_path_is_root("C:"));
    EXPECT_TRUE(selector_path_is_root("\\"));
    EXPECT_TRUE(selector_path_is_root("c:\\"));

    EXPECT_FALSE(selector_path_is_root("C:\\DOS64"));
    EXPECT_FALSE(selector_path_is_root("\\DOS64"));
    EXPECT_FALSE(selector_path_is_root(""));
    EXPECT_FALSE(selector_path_is_root(nullptr));
}

TEST(SelectorPath, ANewFilesNameIsANameWithoutWildcards)
{
    EXPECT_TRUE(selector_names_new_file("C:\\NOTES\\NEW.TXT"));
    EXPECT_TRUE(selector_names_new_file("C:\\NEW.TXT"));
    EXPECT_TRUE(selector_names_new_file("\\NEW"));
    EXPECT_TRUE(selector_names_new_file("C:NEW.TXT"));
    EXPECT_TRUE(selector_names_new_file("NEW.TXT"));
    EXPECT_TRUE(selector_names_new_file("C:\\A.B\\..NEW"));

    EXPECT_FALSE(selector_names_new_file(nullptr));
    EXPECT_FALSE(selector_names_new_file(""));
    EXPECT_FALSE(selector_names_new_file("C:\\NOTES\\*.TXT"));
    EXPECT_FALSE(selector_names_new_file("C:\\NOTES\\NEW?.TXT"));
    EXPECT_FALSE(selector_names_new_file("C:\\NOTES\\"));
    EXPECT_FALSE(selector_names_new_file("C:"));
    EXPECT_FALSE(selector_names_new_file("C:\\NOTES\\."));
    EXPECT_FALSE(selector_names_new_file("C:\\NOTES\\.."));
    EXPECT_FALSE(selector_names_new_file(".."));

    /* A wildcard in a directory's name is that directory's problem, not the name's. */
    EXPECT_TRUE(selector_names_new_file("C:\\N*\\NEW.TXT"));
}

/* A typed pattern chooses what the list shows: its directory and its pattern, never a name to return. */
TEST(SelectorPath, AFilterIsSplitIntoItsDirectoryAndPattern)
{
    char dir[64], pattern[16];

    EXPECT_TRUE(selector_split_filter("C:\\DOCS\\*.TXT", dir, sizeof(dir), pattern, sizeof(pattern)));
    EXPECT_STREQ(dir, "C:\\DOCS");
    EXPECT_STREQ(pattern, "*.TXT");

    EXPECT_TRUE(selector_split_filter("C:\\A?.DOC", dir, sizeof(dir), pattern, sizeof(pattern)));
    EXPECT_STREQ(dir, "C:\\");
    EXPECT_STREQ(pattern, "A?.DOC");

    EXPECT_TRUE(selector_split_filter("\\*.*", dir, sizeof(dir), pattern, sizeof(pattern)));
    EXPECT_STREQ(dir, "\\");
    EXPECT_STREQ(pattern, "*.*");
}

TEST(SelectorPath, ANameOrAWildDirectoryIsNoFilter)
{
    char dir[64], pattern[16];

    EXPECT_FALSE(selector_split_filter("C:\\DOCS\\README.TXT", dir, sizeof(dir), pattern, sizeof(pattern)));
    EXPECT_FALSE(selector_split_filter("C:\\D*\\*.TXT", dir, sizeof(dir), pattern, sizeof(pattern)));
    EXPECT_FALSE(selector_split_filter("*.TXT", dir, sizeof(dir), pattern, sizeof(pattern)));
}

TEST(SelectorSort, DirectoriesFirstThenByName)
{
    selector_entry entries[5];

    std::strcpy(entries[0].name, "zeta.txt");
    entries[0].is_dir = false;
    std::strcpy(entries[1].name, "Beta");
    entries[1].is_dir = true;
    std::strcpy(entries[2].name, "alpha.txt");
    entries[2].is_dir = false;
    std::strcpy(entries[3].name, "alpha");
    entries[3].is_dir = true;
    std::strcpy(entries[4].name, "Gamma.txt");
    entries[4].is_dir = false;

    selector_sort(entries, 5);

    EXPECT_STREQ(entries[0].name, "alpha");
    EXPECT_STREQ(entries[1].name, "Beta");
    EXPECT_STREQ(entries[2].name, "alpha.txt");
    EXPECT_STREQ(entries[3].name, "Gamma.txt");
    EXPECT_STREQ(entries[4].name, "zeta.txt");

    EXPECT_TRUE(entries[0].is_dir);
    EXPECT_TRUE(entries[1].is_dir);
    EXPECT_FALSE(entries[2].is_dir);
}

TEST(SelectorSort, EmptyAndSingleAreUntouched)
{
    selector_entry one;
    std::strcpy(one.name, "ONLY.FILE");
    one.is_dir = false;

    selector_sort(nullptr, 0);
    selector_sort(&one, 0);
    selector_sort(&one, 1);

    EXPECT_STREQ(one.name, "ONLY.FILE");
}

} /* namespace */
