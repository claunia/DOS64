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
 * @file boxes_tests.cpp
 * @brief Unit tests for lib/shell's line drawing characters.
 */

#include <gtest/gtest.h>

#include <shell/boxes.h>

TEST(ShellBoxes, Arms)
{
    shell_arms a;

    ASSERT_TRUE(shell_box_arms(0xC5, &a));
    EXPECT_EQ(a.up, 1);
    EXPECT_EQ(a.right, 1);
    ASSERT_TRUE(shell_box_arms(0xC9, &a));
    EXPECT_EQ(a.down, 2);
    EXPECT_EQ(a.right, 2);
    EXPECT_EQ(a.up, 0);
    EXPECT_FALSE(shell_box_arms('A', &a));
}

TEST(ShellBoxes, Characters)
{
    EXPECT_EQ(shell_box_character({0, 0, 1, 1}), 0xC4);
    EXPECT_EQ(shell_box_character({2, 2, 0, 0}), 0xBA);
    EXPECT_EQ(shell_box_character({0, 1, 0, 1}), 0xDA);
    EXPECT_EQ(shell_box_character({0, 0, 0, 0}), 0);
    EXPECT_EQ(shell_box_character({0, 0, 0, 1}), 0xC4) << "a half line is drawn whole";
}

TEST(ShellBoxes, Joins)
{
    // A horizontal line across a vertical one makes a cross.
    EXPECT_EQ(shell_box_join(0xB3, {0, 0, 1, 1}), 0xC5);
    // Double across single.
    EXPECT_EQ(shell_box_join(0xB3, {0, 0, 2, 2}), 0xD8);
    // A line ending at a box's side makes a T.
    EXPECT_EQ(shell_box_join(0xB3, {0, 0, 0, 1}), 0xC3);
    EXPECT_EQ(shell_box_join(0xBA, {0, 0, 1, 0}), 0xB6);
    // On a character that is not a line, the line alone.
    EXPECT_EQ(shell_box_join(' ', {0, 0, 1, 1}), 0xC4);
}

namespace
{

/** Code page 850's line drawing characters: single and double lines, but no mixes of the two. */
bool code_page_850(unsigned char c, void *)
{
    static const unsigned char has[] = {0xB3, 0xB4, 0xB9, 0xBA, 0xBB, 0xBC, 0xBF, 0xC0, 0xC1, 0xC2, 0xC3,
                                        0xC4, 0xC5, 0xC8, 0xC9, 0xCA, 0xCB, 0xCC, 0xCD, 0xCE, 0xD9, 0xDA};

    for(unsigned char h : has)
        if(c == h) return true;

    return false;
}

bool nothing(unsigned char, void *) { return false; }

}  // namespace

TEST(ShellBoxes, NearestInACodePage)
{
    EXPECT_EQ(shell_box_nearest(0xC5, code_page_850, nullptr), 0xC5);
    // ╓ and ╕ become ╔ and ╗; ╞ becomes ╠.
    EXPECT_EQ(shell_box_nearest(0xD6, code_page_850, nullptr), 0xC9);
    EXPECT_EQ(shell_box_nearest(0xB8, code_page_850, nullptr), 0xBB);
    EXPECT_EQ(shell_box_nearest(0xC6, code_page_850, nullptr), 0xCC);
    EXPECT_EQ(shell_box_nearest('A', code_page_850, nullptr), 0);
    EXPECT_EQ(shell_box_nearest(0xC5, nothing, nullptr), 0);
}