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
 * @file desktop_icon_tests.cpp
 * @brief Unit tests for the desktop's Computer and Control Panel cells (D402): their places at the desktop's
 *        top left and the Computer hit test.
 */

#include <gtest/gtest.h>

#include "desktop.h"

namespace
{

TEST(MaxviewDesktopIcon, CellAtTheDesktopTopLeft)
{
    sap_rect desk = {0, 18, 640, 382};

    /* A label narrower than the icon: the cell is as wide as the icon. */
    sap_rect c = desktop_icon_cell(desk, 24, 16);
    EXPECT_EQ(c.x, 8);
    EXPECT_EQ(c.y, 26);
    EXPECT_EQ(c.w, DESKTOP_ICON_SIZE);
    EXPECT_EQ(c.h, DESKTOP_ICON_SIZE + 4 + 16);

    /* A label wider than the icon widens the cell. */
    c = desktop_icon_cell(desk, 80, 16);
    EXPECT_EQ(c.w, 80);
    EXPECT_EQ(c.x, 8);
}

TEST(MaxviewDesktopIcon, HitTest)
{
    sap_rect desk = {0, 18, 640, 382};
    sap_rect c    = desktop_icon_cell(desk, 24, 16);

    EXPECT_TRUE(desktop_icon_hit(desk, 24, 16, c.x, c.y));
    EXPECT_TRUE(desktop_icon_hit(desk, 24, 16, c.x + c.w - 1, c.y + c.h - 1));
    EXPECT_TRUE(desktop_icon_hit(desk, 24, 16, c.x + 16, c.y + 20));

    EXPECT_FALSE(desktop_icon_hit(desk, 24, 16, c.x - 1, c.y));
    EXPECT_FALSE(desktop_icon_hit(desk, 24, 16, c.x, c.y - 1));
    EXPECT_FALSE(desktop_icon_hit(desk, 24, 16, c.x + c.w, c.y));
    EXPECT_FALSE(desktop_icon_hit(desk, 24, 16, c.x, c.y + c.h));
    EXPECT_FALSE(desktop_icon_hit(desk, 24, 16, 300, 300));
}

TEST(MaxviewDesktopIcon, SlotsGoDownThenToTheNextColumn)
{
    sap_rect desk  = {0, 18, 640, 382};
    sap_rect first = desktop_icon_cell(desk, 88, 16);
    sap_rect s     = desktop_icon_slot(desk, 88, 16, 0);

    EXPECT_EQ(s.x, first.x);
    EXPECT_EQ(s.y, first.y);

    sap_rect before = s;

    /* Computer and sixteen groups, all on the desktop and none over another. */
    for(int k = 1; k <= 16; k++)
    {
        s = desktop_icon_slot(desk, 88, 16, k);

        if(s.x == before.x)
            EXPECT_GE(s.y, before.y + before.h);
        else
        {
            EXPECT_GE(s.x, before.x + before.w);
            EXPECT_EQ(s.y, first.y);
        }

        EXPECT_LE(s.y + s.h, desk.y + desk.h);
        EXPECT_LE(s.x + s.w, desk.x + desk.w);
        before = s;
    }

    /* A desktop with no room for one row still gives places. */
    s = desktop_icon_slot((sap_rect){0, 18, 640, 20}, 88, 16, 2);
    EXPECT_EQ(s.x, first.x + 2 * (first.w + DESKTOP_ICON_MARGIN));
}

TEST(MaxviewDesktopIcon, ColumnLeavesTheCellFree)
{
    /* The windows start right of the cell, with the margins and the gap between. */
    EXPECT_EQ(desktop_icon_column(24), 3 * DESKTOP_ICON_MARGIN + DESKTOP_ICON_SIZE);
    EXPECT_EQ(desktop_icon_column(80), 3 * DESKTOP_ICON_MARGIN + 80);

    sap_rect desk = {0, 18, 640, 382};
    sap_rect c    = desktop_icon_cell(desk, 80, 16);
    int      left = desktop_icon_column(80);

    EXPECT_GT(left, c.x + c.w);  // the cell ends before the windows start
}

}  // namespace
