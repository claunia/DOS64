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
 * @file colors_tests.cpp
 * @brief Unit tests for lib/shell's colour names.
 */

#include <gtest/gtest.h>

#include <shell/colors.h>

TEST(ShellColors, Names)
{
    shell_colors c;
    size_t       used;

    ASSERT_TRUE(shell_parse_colors("bright white on blue", &c, &used));
    EXPECT_EQ(c.attribute, 0x1F);
    EXPECT_EQ(used, 20u);

    ASSERT_TRUE(shell_parse_colors("Bla on Whi rest", &c, &used));
    EXPECT_EQ(c.attribute, 0x70);
    EXPECT_EQ(used, 11u) << "the blanks after it too";

    ASSERT_TRUE(shell_parse_colors("blink yel on red", &c, &used));
    EXPECT_EQ(c.attribute, 0xC6);

    ASSERT_TRUE(shell_parse_colors("blink bright yel on red", &c, &used));
    EXPECT_EQ(c.attribute, 0xCE);

    ASSERT_TRUE(shell_parse_colors("bri bli yel on red", &c, &used));
    EXPECT_EQ(c.attribute, 0xCE) << "BRIght before BLInk too";

    ASSERT_TRUE(shell_parse_colors("11 on 1", &c, &used));
    EXPECT_EQ(c.attribute, 0x1B);

    ASSERT_TRUE(shell_parse_colors("white on black border cyan", &c, &used));
    EXPECT_EQ(c.attribute, 0x07);
    EXPECT_TRUE(c.has_border);
    EXPECT_EQ(c.border, 3);

    EXPECT_FALSE(shell_parse_colors("white blue", &c, &used));
    EXPECT_FALSE(shell_parse_colors("wh on blue", &c, &used)) << "three letters at least";
    EXPECT_FALSE(shell_parse_colors("16 on 1", &c, &used));
}

TEST(ShellColors, One)
{
    int    color;
    size_t used;

    ASSERT_TRUE(shell_parse_color("bright red", &color, &used));
    EXPECT_EQ(color, 12);
    ASSERT_TRUE(shell_parse_color("8", &color, &used));
    EXPECT_EQ(color, 8);
    EXPECT_FALSE(shell_parse_color("orange", &color, &used));
}