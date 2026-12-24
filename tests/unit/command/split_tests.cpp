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
 * @file split_tests.cpp
 * @brief Tests of where COMMAND.COM ends an internal command's name (apps/command/split.c), against what MS-DOS
 *        6.22's COMMAND.COM does.
 */

extern "C"
{
#include "split.h"
}

#include <gtest/gtest.h>

namespace
{

TEST(CommandSplit, NameEndsAtABlankOrADelimiter)
{
    EXPECT_EQ(internal_name_length("ECHO"), 4u);
    EXPECT_EQ(internal_name_length("ECHO hello"), 4u);
    EXPECT_EQ(internal_name_length("ECHO\thello"), 4u);
    EXPECT_EQ(internal_name_length("ECHO.DLL"), 4u);
    EXPECT_EQ(internal_name_length("ECHO."), 4u);
    EXPECT_EQ(internal_name_length("ECHO/x"), 4u);
    EXPECT_EQ(internal_name_length("CD\\DOS"), 2u);
    EXPECT_EQ(internal_name_length("CD.."), 2u);
    EXPECT_EQ(internal_name_length("CD.\\DOS"), 2u);

    for(const char *line : {"ECHO:x", "ECHO;x", "ECHO,x", "ECHO=x", "ECHO+x", "ECHO[x", "ECHO]x", "ECHO\"x"})
        EXPECT_EQ(internal_name_length(line), 4u) << line;
}

TEST(CommandSplit, DriveIsNoName)
{
    EXPECT_EQ(internal_name_length("Y:\\PROGRAM.EXE"), 0u);
    EXPECT_EQ(internal_name_length("C:"), 0u);
    EXPECT_EQ(internal_name_length("\\DOS\\MEM"), 0u);
    EXPECT_EQ(internal_name_length("..\\X"), 0u);
}

TEST(CommandSplit, NameWithAProgramsExtension)
{
    EXPECT_TRUE(names_program("CANCEL.BTM", 6, 10));
    EXPECT_TRUE(names_program("echo.bat x", 4, 8));
    EXPECT_TRUE(names_program("DIR.EXE", 3, 7));
    EXPECT_TRUE(names_program("VER.com", 3, 7));
    EXPECT_FALSE(names_program("ECHO.DLL", 4, 8));
    EXPECT_FALSE(names_program("ECHO.", 4, 5));
    EXPECT_FALSE(names_program("ECHO.BATS", 4, 9));
    EXPECT_FALSE(names_program("CD\\X.EXE", 2, 8));
    EXPECT_FALSE(names_program("ECHO", 4, 4));
}

}  // namespace