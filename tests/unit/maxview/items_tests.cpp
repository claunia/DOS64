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

}  // namespace
