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
 * @file attrib_tests.cpp
 * @brief Unit tests for lib/shell's ATTRIB changes and listing.
 */

#include <string>

#include <gtest/gtest.h>

#include <shell/attrib.h>

TEST(ShellAttrib, OneAtATime)
{
    shell_attribute_change change = {};

    EXPECT_TRUE(shell_attribute_change_parse("+R", &change));
    EXPECT_TRUE(shell_attribute_change_parse("-a", &change));
    EXPECT_TRUE(shell_attribute_change_parse("+h", &change));
    EXPECT_EQ(change.set, SHELL_ATTR_READ_ONLY | SHELL_ATTR_HIDDEN);
    EXPECT_EQ(change.clear, SHELL_ATTR_ARCHIVE);
    EXPECT_FALSE(change.directories);
    EXPECT_EQ(shell_attribute_apply(&change, SHELL_ATTR_ARCHIVE | SHELL_ATTR_SYSTEM),
              SHELL_ATTR_READ_ONLY | SHELL_ATTR_HIDDEN | SHELL_ATTR_SYSTEM);
}

TEST(ShellAttrib, LaterChangeWins)
{
    shell_attribute_change change = {};

    EXPECT_TRUE(shell_attribute_change_parse("+R", &change));
    EXPECT_TRUE(shell_attribute_change_parse("-R", &change));
    EXPECT_EQ(change.set, 0);
    EXPECT_EQ(change.clear, SHELL_ATTR_READ_ONLY);
}

TEST(ShellAttrib, FourDosForms)
{
    shell_attribute_change change = {};

    EXPECT_TRUE(shell_attribute_change_parse("+RH-S_D", &change));
    EXPECT_EQ(change.set, SHELL_ATTR_READ_ONLY | SHELL_ATTR_HIDDEN);
    EXPECT_EQ(change.clear, SHELL_ATTR_SYSTEM);
    EXPECT_TRUE(change.directories);
}

TEST(ShellAttrib, Invalid)
{
    shell_attribute_change change = {};

    EXPECT_FALSE(shell_attribute_is_change("+"));
    EXPECT_FALSE(shell_attribute_is_change("FILE.TXT"));
    EXPECT_TRUE(shell_attribute_is_change("-X"));
    EXPECT_FALSE(shell_attribute_change_parse("-X", &change));
    EXPECT_FALSE(shell_attribute_change_parse("+", &change));
}

TEST(ShellAttrib, Columns)
{
    char out[12];

    shell_attribute_columns(0, out);
    EXPECT_EQ(std::string(out), "           ");
    shell_attribute_columns(SHELL_ATTR_ARCHIVE, out);
    EXPECT_EQ(std::string(out), "A          ");
    shell_attribute_columns(SHELL_ATTR_ARCHIVE | SHELL_ATTR_SYSTEM | SHELL_ATTR_HIDDEN | SHELL_ATTR_READ_ONLY, out);
    EXPECT_EQ(std::string(out), "A  SHR     ");
    shell_attribute_columns(SHELL_ATTR_READ_ONLY | SHELL_ATTR_DIRECTORY, out);
    EXPECT_EQ(std::string(out), "     R     ");
}