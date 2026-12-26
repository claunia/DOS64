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

TEST(MaxviewDesktopIcon, ControlPanelIsBelowComputer)
{
    sap_rect desk     = {0, 18, 640, 382};
    sap_rect computer = desktop_icon_cell(desk, 80, 16);
    sap_rect panel    = desktop_control_panel_cell(desk, 80, 16);

    EXPECT_EQ(panel.x, computer.x);
    EXPECT_EQ(panel.w, computer.w);
    EXPECT_EQ(panel.h, computer.h);
    EXPECT_EQ(panel.y, computer.y + computer.h + DESKTOP_ICON_MARGIN);
    EXPECT_GT(panel.y, computer.y + computer.h - 1);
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
