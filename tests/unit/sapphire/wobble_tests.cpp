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
 * @file wobble_tests.cpp
 * @brief The wobble of a dragged window: wobble.h's spring and the rows' places (D450).
 */

#include <gtest/gtest.h>

extern "C"
{
#include "wobble.h"
}

TEST(Wobble, TheBottomStaysBehindTheTitle)
{
    wobble w = {0.0F, 0.0F};

    wobble_pull(&w, 10);
    EXPECT_FLOAT_EQ(w.lag, -10.0F);

    // However fast the pointer goes.
    wobble_pull(&w, 1000);
    EXPECT_FLOAT_EQ(w.lag, -WOBBLE_MAX);
    wobble_pull(&w, -1000);
    EXPECT_FLOAT_EQ(w.lag, WOBBLE_MAX);
}

TEST(Wobble, SwingsAndSettles)
{
    wobble w      = {0.0F, 0.0F};
    bool   across = false;
    int    frames = 0;

    wobble_pull(&w, 30);

    while(wobble_step(&w) && frames < 1000)
    {
        if(w.lag > 1.0F) across = true;

        EXPECT_LE(w.lag, WOBBLE_MAX);
        frames++;
    }

    // It passes its place at least once, and is done in between a tenth of a second and two seconds.
    EXPECT_TRUE(across);
    EXPECT_GT(frames * WOBBLE_FRAME_MS, 100);
    EXPECT_LT(frames * WOBBLE_FRAME_MS, 2000);
    EXPECT_FLOAT_EQ(w.lag, 0.0F);
    EXPECT_FALSE(wobble_step(&w));
}

TEST(Wobble, RowsLagMoreTowardsTheBottom)
{
    EXPECT_EQ(wobble_at(-20.0F, 0, 100), 0);
    EXPECT_EQ(wobble_at(-20.0F, 99, 100), -20);
    EXPECT_EQ(wobble_at(20.0F, 99, 100), 20);

    for(int row = 1; row < 100; row++) EXPECT_GE(wobble_at(20.0F, row, 100), wobble_at(20.0F, row - 1, 100));

    EXPECT_EQ(wobble_at(20.0F, 0, 1), 0);
}