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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file items_tests.cpp
 * @brief Unit tests for MAXVIEW's item kinds: which file names are programs, which are documents, and
 *        which are folders (D343).
 */

#include <gtest/gtest.h>

#include "items.h"

/* items.c's wildcard match is not exercised here; the linker only needs it to exist. */
extern "C" bool fs_wildcard_match(const char *pattern, const char *name)
{
    (void)pattern; (void)name;
    return false;
}

namespace
{

TEST(MaxviewItems, ProgramsAreApplications)
{
    /* DOS programs and Sapphire's own (D343). */
    EXPECT_EQ(items_kind_of("EDIT.EXE", 0x20), ITEM_APPLICATION);
    EXPECT_EQ(items_kind_of("COMMAND.COM", 0x20), ITEM_APPLICATION);
    EXPECT_EQ(items_kind_of("AUTOEXEC.BAT", 0x20), ITEM_APPLICATION);
    EXPECT_EQ(items_kind_of("MAXVIEW.APP", 0x20), ITEM_APPLICATION);
    EXPECT_EQ(items_kind_of("WINDEMO.APP", 0x20), ITEM_APPLICATION);
    EXPECT_EQ(items_kind_of("CALC.ACC", 0x20), ITEM_APPLICATION);
    EXPECT_EQ(items_kind_of("CLOCK.ACC", 0x20), ITEM_APPLICATION);

    /* Case does not matter. */
    EXPECT_EQ(items_kind_of("windemo.app", 0x20), ITEM_APPLICATION);
    EXPECT_EQ(items_kind_of("Calc.Acc", 0x20), ITEM_APPLICATION);
}

TEST(MaxviewItems, CutNames)
{
    char out[16];

    EXPECT_EQ(items_cut("README", 6, out), 6u);
    EXPECT_STREQ(out, "README");
    EXPECT_EQ(items_cut("README", 4, out), 4u);
    EXPECT_STREQ(out, "REA~");
    EXPECT_EQ(items_cut("README", 1, out), 1u);
    EXPECT_STREQ(out, "~");

    // A window with no content, as a minimized one, has cells with no room.
    out[1] = 'x';
    EXPECT_EQ(items_cut("README", 0, out), 0u);
    EXPECT_STREQ(out, "");
    EXPECT_EQ(out[1], 'x');
}

TEST(MaxviewItems, DocumentsAndFolders)
{
    EXPECT_EQ(items_kind_of("CONFIG.SYS", 0x20), ITEM_DOCUMENT);
    EXPECT_EQ(items_kind_of("README.TXT", 0x20), ITEM_DOCUMENT);
    EXPECT_EQ(items_kind_of("SWISS10.SBF", 0x20), ITEM_DOCUMENT);
    EXPECT_EQ(items_kind_of("ATASCIIC.TTF", 0x20), ITEM_DOCUMENT);
    EXPECT_EQ(items_kind_of("NOEXT", 0x20), ITEM_DOCUMENT);

    /* The directory attribute wins over the name. */
    EXPECT_EQ(items_kind_of("DEMOS", 0x10), ITEM_FOLDER);
    EXPECT_EQ(items_kind_of("PROGRAM.EXE", 0x10), ITEM_FOLDER);
}

TEST(MaxviewItems, SapphireProgramsAreAppsAndAccessories)
{
    /* .APP and .ACC, in any letter case, alone or in a full path. */
    EXPECT_TRUE(items_sapphire_program("MAXVIEW.APP"));
    EXPECT_TRUE(items_sapphire_program("CALC.ACC"));
    EXPECT_TRUE(items_sapphire_program("windemo.app"));
    EXPECT_TRUE(items_sapphire_program("clock.acc"));
    EXPECT_TRUE(items_sapphire_program("C:\\DOS64\\SAPPHIRE\\WINDEMO.APP"));

    /* DOS programs and documents are not Sapphire's. */
    EXPECT_FALSE(items_sapphire_program("EDIT.EXE"));
    EXPECT_FALSE(items_sapphire_program("COMMAND.COM"));
    EXPECT_FALSE(items_sapphire_program("AUTOEXEC.BAT"));
    EXPECT_FALSE(items_sapphire_program("README.TXT"));
    EXPECT_FALSE(items_sapphire_program("NOEXT"));
    EXPECT_FALSE(items_sapphire_program(""));
}

TEST(MaxviewItems, SapphireAccessoriesAreAccs)
{
    EXPECT_TRUE(items_sapphire_accessory("CALC.ACC"));
    EXPECT_TRUE(items_sapphire_accessory("clock.acc"));
    EXPECT_TRUE(items_sapphire_accessory("C:\\DOS64\\SAPPHIRE\\CLOCK.ACC"));

    EXPECT_FALSE(items_sapphire_accessory("WINDEMO.APP"));
    EXPECT_FALSE(items_sapphire_accessory("EDIT.EXE"));
    EXPECT_FALSE(items_sapphire_accessory("README.TXT"));
    EXPECT_FALSE(items_sapphire_accessory("NOEXT"));
}

}  // namespace
