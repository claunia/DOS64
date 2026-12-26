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
 * @file zorder_tests.cpp
 * @brief The flush cascade: zorder.c's pick of the windows above a drawn one (D253).
 */

#include <gtest/gtest.h>

extern "C"
{
#include "zorder.h"
}

/* Two windows, the top one covering part of the lower one's content: a flush of the lower window's
 * content area hits the top window's frame and content. */
TEST(Zorder, FlushHitsTheWindowAbove)
{
    const zorder_window windows[] = {
        {{100, 100, 200, 150}, {104, 120, 192, 126}, true, true},   /* top */
        {{ 40,  40, 200, 150}, { 44,  60, 192, 126}, true, true},   /* drawn, below = 1 */
    };
    int  hits[4];
    bool content_hit[4];

    /* The lower window flushed its whole content area. */
    int n = zorder_cascade(windows, 2, 1, (sap_rect){44, 60, 192, 126}, hits, content_hit, 4);

    ASSERT_EQ(n, 1);
    EXPECT_EQ(hits[0], 0);
    EXPECT_TRUE(content_hit[0]);
}

/* A flush that only grazes the top window's frame, not its content, draws the frame back but asks no
 * redraw. */
TEST(Zorder, FrameHitWithoutContentHitAsksNoRedraw)
{
    const zorder_window windows[] = {
        {{100, 100, 200, 150}, {104, 120, 192, 126}, true, true},
        {{ 40,  40, 200, 150}, { 44,  60, 192, 126}, true, true},
    };
    int  hits[4];
    bool content_hit[4];

    /* A strip of the top window's title bar only. */
    int n = zorder_cascade(windows, 2, 1, (sap_rect){100, 100, 200, 18}, hits, content_hit, 4);

    ASSERT_EQ(n, 1);
    EXPECT_EQ(hits[0], 0);
    EXPECT_FALSE(content_hit[0]);
}

/* Windows below the drawn one are never visited, and a flush that hits nothing above collects nothing. */
TEST(Zorder, NothingAboveNothingHit)
{
    const zorder_window windows[] = {
        {{100, 100, 200, 150}, {104, 120, 192, 126}, true, true},
        {{ 40,  40, 200, 150}, { 44,  60, 192, 126}, true, true},
    };
    int  hits[4];
    bool content_hit[4];

    /* The top window itself drew: nothing is above it. */
    EXPECT_EQ(zorder_cascade(windows, 2, 0, (sap_rect){104, 120, 192, 126}, hits, content_hit, 4), 0);

    /* The lower window flushed a corner no window above covers. */
    EXPECT_EQ(zorder_cascade(windows, 2, 1, (sap_rect){44, 60, 40, 30}, hits, content_hit, 4), 0);
}

/* A hidden window above is skipped: its owner is not asked and its frame is not drawn back. */
TEST(Zorder, HiddenWindowAboveIsSkipped)
{
    const zorder_window windows[] = {
        {{100, 100, 200, 150}, {104, 120, 192, 126}, false, true},
        {{ 40,  40, 200, 150}, { 44,  60, 192, 126}, true, true},
    };
    int  hits[4];
    bool content_hit[4];

    EXPECT_EQ(zorder_cascade(windows, 2, 1, (sap_rect){44, 60, 192, 126}, hits, content_hit, 4), 0);
}

/* A window without an owner is drawn back but nobody is asked for a redraw. */
TEST(Zorder, OwnerlessWindowAsksNoRedraw)
{
    const zorder_window windows[] = {
        {{100, 100, 200, 150}, {104, 120, 192, 126}, true, false},
        {{ 40,  40, 200, 150}, { 44,  60, 192, 126}, true, true},
    };
    int  hits[4];
    bool content_hit[4];

    int n = zorder_cascade(windows, 2, 1, (sap_rect){44, 60, 192, 126}, hits, content_hit, 4);

    ASSERT_EQ(n, 1);
    EXPECT_FALSE(content_hit[0]);
}

/* The walk stops at the drawn window: with three windows, a flush of the bottom one hits both above. */
TEST(Zorder, CascadeReachesEveryWindowAbove)
{
    const zorder_window windows[] = {
        {{200, 200, 100, 100}, {204, 220, 92, 76}, true, true},
        {{100, 100, 200, 150}, {104, 120, 192, 126}, true, true},
        {{ 40,  40, 300, 300}, { 44,  60, 292, 276}, true, true},
    };
    int  hits[4];
    bool content_hit[4];

    int n = zorder_cascade(windows, 3, 2, (sap_rect){44, 60, 292, 276}, hits, content_hit, 4);

    ASSERT_EQ(n, 2);
    EXPECT_EQ(hits[0], 0);
    EXPECT_EQ(hits[1], 1);
    EXPECT_TRUE(content_hit[0]);
    EXPECT_TRUE(content_hit[1]);
}

/* Bad arguments collect nothing. */
TEST(Zorder, BadArgumentsCollectNothing)
{
    const zorder_window windows[] = {
        {{100, 100, 200, 150}, {104, 120, 192, 126}, true, true},
    };
    int  hits[4];
    bool content_hit[4];

    EXPECT_EQ(zorder_cascade(nullptr, 1, 1, (sap_rect){0, 0, 10, 10}, hits, content_hit, 4), 0);
    EXPECT_EQ(zorder_cascade(windows, 1, 1, (sap_rect){0, 0, 10, 10}, nullptr, content_hit, 4), 0);
    EXPECT_EQ(zorder_cascade(windows, 1, 1, (sap_rect){0, 0, 10, 10}, hits, nullptr, 4), 0);
    EXPECT_EQ(zorder_cascade(windows, 1, 1, (sap_rect){0, 0, 10, 10}, hits, content_hit, 0), 0);
    EXPECT_EQ(zorder_cascade(windows, 0, 0, (sap_rect){0, 0, 10, 10}, hits, content_hit, 4), 0);
}
