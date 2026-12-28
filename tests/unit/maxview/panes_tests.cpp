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
 *        scroll bars drive, what a scroll event moves, which window fills the desktop, and how the z-order
 *        list tracks the windows opened, topped and closed.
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

TEST(MaxviewPanes, ToppingMovesTheWindowToTheTopOfTheZOrder)
{
    /* Three windows, bottom to top: 0, 1, 2. */
    int zorder[3] = {0, 1, 2};

    /* Topping the bottom one leaves the others in their order. */
    panes_zorder_top(zorder, 3, 0);
    EXPECT_EQ(zorder[0], 1);
    EXPECT_EQ(zorder[1], 2);
    EXPECT_EQ(zorder[2], 0);

    /* Topping the one already on top changes nothing. */
    panes_zorder_top(zorder, 3, 0);
    EXPECT_EQ(zorder[0], 1);
    EXPECT_EQ(zorder[1], 2);
    EXPECT_EQ(zorder[2], 0);

    /* Topping the middle one. */
    panes_zorder_top(zorder, 3, 1);
    EXPECT_EQ(zorder[0], 2);
    EXPECT_EQ(zorder[1], 0);
    EXPECT_EQ(zorder[2], 1);

    /* A window not in the list changes nothing. */
    panes_zorder_top(zorder, 3, 7);
    EXPECT_EQ(zorder[0], 2);
    EXPECT_EQ(zorder[1], 0);
    EXPECT_EQ(zorder[2], 1);
}

TEST(MaxviewPanes, ClosingRemovesTheWindowAndShiftsTheIndicesAboveIt)
{
    /* Three windows, bottom to top: 0, 1, 2; the middle one closes. */
    int zorder[3] = {0, 1, 2};
    int n         = 3;

    panes_zorder_remove(zorder, &n, 1);
    EXPECT_EQ(n, 2);
    EXPECT_EQ(zorder[0], 0);
    EXPECT_EQ(zorder[1], 1);  // was 2, shifted down

    /* The bottom one closes. */
    panes_zorder_remove(zorder, &n, 0);
    EXPECT_EQ(n, 1);
    EXPECT_EQ(zorder[0], 0);  // was 1, shifted down

    /* A window not in the list changes nothing. */
    panes_zorder_remove(zorder, &n, 5);
    EXPECT_EQ(n, 1);
    EXPECT_EQ(zorder[0], 0);
}

TEST(MaxviewPanes, TreeWidthLeavesRoomForBothPanes)
{
    EXPECT_EQ(panes_tree_width(0, 600), PANES_TREE_W);  // never dragged
    EXPECT_EQ(panes_tree_width(300, 600), 300);
    EXPECT_EQ(panes_tree_width(1, 600), PANES_TREE_MIN);
    EXPECT_EQ(panes_tree_width(900, 600), 600 - 1 - PANES_CONTENTS_MIN);

    /* A narrow window gives the tree less, and a tiny one what there is. */
    EXPECT_EQ(panes_tree_width(0, 300), 300 - 1 - PANES_CONTENTS_MIN);
    EXPECT_EQ(panes_tree_width(300, 120), PANES_TREE_MIN);
    EXPECT_EQ(panes_tree_width(300, 40), 39);
    EXPECT_EQ(panes_tree_width(300, 0), 0);
}

TEST(MaxviewPanes, TheSplitIsTakenAroundItsLine)
{
    sap_rect contents = {227, 50, 300, 200};  // the line is at 226

    EXPECT_TRUE(panes_on_split(contents, 226, 50));
    EXPECT_TRUE(panes_on_split(contents, 226 - PANES_GRIP, 249));
    EXPECT_TRUE(panes_on_split(contents, 226 + PANES_GRIP, 100));
    EXPECT_FALSE(panes_on_split(contents, 226 - PANES_GRIP - 1, 100));
    EXPECT_FALSE(panes_on_split(contents, 226 + PANES_GRIP + 1, 100));
    EXPECT_FALSE(panes_on_split(contents, 226, 49));
    EXPECT_FALSE(panes_on_split(contents, 226, 250));
}

TEST(MaxviewPanes, IndicesAfterARemoval)
{
    EXPECT_EQ(panes_index_after_remove(1, 1), -1);  // the removed window itself
    EXPECT_EQ(panes_index_after_remove(0, 1), 0);   // below it: unchanged
    EXPECT_EQ(panes_index_after_remove(2, 1), 1);   // above it: shifted down
    EXPECT_EQ(panes_index_after_remove(-1, 1), -1); // no window: unchanged
}

}  // namespace
