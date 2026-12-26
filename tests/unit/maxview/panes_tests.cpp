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
 * @file panes_tests.cpp
 * @brief Unit tests for the pure rules of MAXVIEW's panes under the host's windows (D253): which pane the
 *        scroll bars drive, what a scroll event moves, and which window fills the desktop.
 */

#include <gtest/gtest.h>

#include "panes.h"

namespace
{

TEST(MaxviewPanes, BarsDriveTheFocusedPane)
{
    /* A split window whose tree has the frame: the tree's bars. */
    EXPECT_TRUE(panes_bars_tree(true, true, true));

    /* The contents have the frame, or the window is not the active one, or it is not split: the contents'. */
    EXPECT_FALSE(panes_bars_tree(true, true, false));
    EXPECT_FALSE(panes_bars_tree(true, false, true));
    EXPECT_FALSE(panes_bars_tree(false, true, true));
    EXPECT_FALSE(panes_bars_tree(false, false, false));
}

TEST(MaxviewPanes, ScrollPartsAreVerticalOrHorizontal)
{
    EXPECT_TRUE(panes_part_vertical(SAP_PART_UP));
    EXPECT_TRUE(panes_part_vertical(SAP_PART_DOWN));
    EXPECT_TRUE(panes_part_vertical(SAP_PART_PAGE_UP));
    EXPECT_TRUE(panes_part_vertical(SAP_PART_PAGE_DOWN));
    EXPECT_TRUE(panes_part_vertical(SAP_PART_VSLIDER));

    EXPECT_FALSE(panes_part_vertical(SAP_PART_LEFT));
    EXPECT_FALSE(panes_part_vertical(SAP_PART_RIGHT));
    EXPECT_FALSE(panes_part_vertical(SAP_PART_PAGE_LEFT));
    EXPECT_FALSE(panes_part_vertical(SAP_PART_PAGE_RIGHT));
    EXPECT_FALSE(panes_part_vertical(SAP_PART_HSLIDER));
    EXPECT_FALSE(panes_part_vertical(SAP_PART_NONE));
    EXPECT_FALSE(panes_part_vertical(SAP_PART_TITLE));
}

TEST(MaxviewPanes, SizedWindowFillsTheDesktop)
{
    sap_rect desk = {0, 18, 640, 382};
    sap_rect own  = {8, 26, 624, 175};

    /* Sized to the desktop: that window fills it. */
    EXPECT_EQ(panes_full_after(desk, desk, -1, 1), 1);
    EXPECT_EQ(panes_full_after(desk, desk, 0, 1), 1);

    /* Sized back to its own place: no window fills it when it was the one. */
    EXPECT_EQ(panes_full_after(desk, own, 1, 1), -1);

    /* Another window sized: the filled one is unchanged. */
    EXPECT_EQ(panes_full_after(desk, own, 0, 1), 0);
    EXPECT_EQ(panes_full_after(desk, own, -1, 1), -1);
}

}  // namespace
