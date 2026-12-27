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
 * @file desktop_float_tests.cpp
 * @brief Unit tests for the rectangle MAXVIEW's windows float at over the desktop's background (D402):
 *        its moderate size at the top left of the area the icon column leaves free, and the clamps.
 */

#include <gtest/gtest.h>

#include "desktop.h"

namespace
{

TEST(MaxviewDesktopFloat, ModerateSizeAtTheFreeAreaTopLeft)
{
    sap_rect desk = {0, 18, 640, 382};
    int      left = desktop_icon_column(56);

    sap_rect r = desktop_float_rect(desk, left);

    EXPECT_EQ(r.x, desk.x + left + DESKTOP_ICON_MARGIN);
    EXPECT_EQ(r.y, desk.y + DESKTOP_ICON_MARGIN);
    EXPECT_EQ(r.w, (desk.w - left) * 3 / 5);
    EXPECT_EQ(r.h, desk.h / 2);
}

TEST(MaxviewDesktopFloat, BackgroundShowsAroundTheCascade)
{
    /* The first window and the one cascaded over it (view.c's cascade_rect steps +24,+24) leave the
     * desktop's right and bottom strips and the icon column free, so the background shows around them. */
    sap_rect desk = {0, 18, 640, 382};
    int      left = desktop_icon_column(56);
    sap_rect base = desktop_float_rect(desk, left);
    sap_rect top  = {base.x + 24, base.y + 24, base.w, base.h};

    EXPECT_GT(base.x, desk.x + DESKTOP_ICON_SIZE);  // the icon column stays free
    EXPECT_LT(top.x + top.w, desk.x + desk.w);      // a right strip stays free
    EXPECT_LT(top.y + top.h, desk.y + desk.h);      // a bottom strip stays free
    EXPECT_GT(top.x + top.w, base.x + base.w / 2);  // the cascade actually overlaps
}

TEST(MaxviewDesktopFloat, SmallDesktopStaysInside)
{
    sap_rect desk = {0, 18, 320, 200};
    int      left = desktop_icon_column(56);

    sap_rect r = desktop_float_rect(desk, left);

    EXPECT_GT(r.w, 0);
    EXPECT_GT(r.h, 0);
    EXPECT_LE(r.x + r.w, desk.x + desk.w);
    EXPECT_LE(r.y + r.h, desk.y + desk.h);
}

TEST(MaxviewDesktopFloat, TinyDesktopClampsToPositive)
{
    /* A desktop barely wider than the icon column: the size clamps keep the rectangle positive and
     * inside the desktop. */
    sap_rect desk = {0, 18, 120, 60};
    int      left = desktop_icon_column(56);

    sap_rect r = desktop_float_rect(desk, left);

    EXPECT_GT(r.w, 0);
    EXPECT_GT(r.h, 0);
    EXPECT_LE(r.x + r.w, desk.x + desk.w);
    EXPECT_LE(r.y + r.h, desk.y + desk.h);
}

}  // namespace
