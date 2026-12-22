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
 * @file edit_layout_tests.cpp
 * @brief The windows' rows, and Alt+Plus and Alt+Minus, as QBasic 1.1 changes them (D336).
 */

#include <gtest/gtest.h>

extern "C"
{
#include "edit/layout.h"
}

TEST(EditLayout, QBasicsStart)
{
    rbe_layout l;
    rbe_layout_init(&l, 25);
    EXPECT_EQ(l.views, 1);
    EXPECT_EQ(l.view[0], 19) << "rows 2 to 21: the title on row 2";
    EXPECT_EQ(l.immediate, 2);
    rbe_layout_split(&l, true);
    EXPECT_EQ(l.view[0] + 1, 10) << "Split: two windows of ten rows";
    EXPECT_EQ(l.view[1] + 1, 10);
    rbe_layout_split(&l, false);
    EXPECT_EQ(l.view[0], 19);
}

TEST(EditLayout, AltPlusAndAltMinus)
{
    rbe_layout l;
    rbe_layout_init(&l, 25);
    // QBasic 1.1: two Alt+Plus make the View window two rows taller, from the Immediate window's.
    ASSERT_TRUE(rbe_layout_grow(&l, 0, 1));
    ASSERT_TRUE(rbe_layout_grow(&l, 0, 1));
    EXPECT_EQ(l.view[0], 21);
    EXPECT_EQ(l.immediate, 0);
    EXPECT_FALSE(rbe_layout_grow(&l, 0, 1)) << "the Immediate window keeps its title";
    ASSERT_TRUE(rbe_layout_grow(&l, 0, -1));
    EXPECT_EQ(l.immediate, 1);

    // The Immediate window grows from the View window above it, to ten rows.
    for(int i = 0; i < 20; i++) rbe_layout_grow(&l, 2, 1);
    EXPECT_EQ(l.immediate, RBE_IMMEDIATE_MAX);
    EXPECT_EQ(l.view[0] + l.immediate, 21);

    // Split: the upper View window grows from the lower one, which keeps a row.
    rbe_layout_init(&l, 25);
    rbe_layout_split(&l, true);
    for(int i = 0; i < 20; i++) rbe_layout_grow(&l, 0, 1);
    EXPECT_EQ(l.view[1], 1);
    EXPECT_EQ(l.view[0], 17);
    ASSERT_TRUE(rbe_layout_grow(&l, 1, 1)) << "the lower one from the Immediate window below it";
    EXPECT_EQ(l.immediate, 1);
}