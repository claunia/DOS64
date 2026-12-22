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
 * @file mouse_tests.cpp
 * @brief Unit tests for the INT 33h mouse state.
 */

#include <gtest/gtest.h>

#include <string>

#include "dev/mouse_state.h"

namespace
{

/** A mouse on 80x25 text: 640x200, eight a cell. */
mouse_state text_mouse()
{
    mouse_state m;

    mouse_state_init(&m, 640, 200, 8, 8);
    return m;
}

}  // namespace

TEST(Mouse, ResetCentresAndHides)
{
    mouse_state m = text_mouse();

    EXPECT_EQ(mouse_x(&m), 320);
    EXPECT_EQ(mouse_y(&m), 96);
    EXPECT_FALSE(mouse_visible(&m));
    EXPECT_EQ(m.min_x, 0);
    EXPECT_EQ(m.max_x, 639);
    EXPECT_EQ(m.max_y, 199);
    EXPECT_EQ(m.text_and, 0x77FF);
    EXPECT_EQ(m.text_xor, 0x7700);
}

TEST(Mouse, ShowCountsLikeInt33)
{
    mouse_state m = text_mouse();

    mouse_show(&m);
    EXPECT_TRUE(mouse_visible(&m));
    mouse_show(&m);  // Never above 0.
    mouse_hide(&m);
    EXPECT_FALSE(mouse_visible(&m));
    mouse_hide(&m);
    mouse_show(&m);
    EXPECT_FALSE(mouse_visible(&m));
    mouse_show(&m);
    EXPECT_TRUE(mouse_visible(&m));
}

TEST(Mouse, MickeysBecomePixelsByTheRatio)
{
    mouse_state m = text_mouse();

    mouse_set_position(&m, 0, 0);

    // 8 mickeys for 8 pixels across, 16 for 8 down; slow enough not to double.
    EXPECT_EQ(mouse_motion(&m, 16, 32, 0, 0, 1000), (uint32_t)MOUSE_MOVED);
    EXPECT_EQ(mouse_x(&m), 16);
    EXPECT_EQ(mouse_y(&m), 16);

    // Positions are whole cells in text modes.
    mouse_motion(&m, 7, 0, 0, 0, 1000);
    EXPECT_EQ(mouse_x(&m), 16);
    mouse_motion(&m, 1, 0, 0, 0, 1000);
    EXPECT_EQ(mouse_x(&m), 24);

    int32_t x, y;

    mouse_take_mickeys(&m, &x, &y);
    EXPECT_EQ(x, 24);
    EXPECT_EQ(y, 32);
    mouse_take_mickeys(&m, &x, &y);
    EXPECT_EQ(x, 0);
}

TEST(Mouse, FastMovementDoubles)
{
    mouse_state m = text_mouse();

    mouse_set_position(&m, 0, 0);

    // 10 mickeys in 10 milliseconds is 1000 a second, above the threshold of 64.
    mouse_motion(&m, 10, 0, 0, 0, 10);
    EXPECT_EQ(mouse_x(&m), 16);  // 20 pixels, rounded down to a cell.
}

TEST(Mouse, StaysInsideTheRange)
{
    mouse_state m = text_mouse();

    mouse_set_range_x(&m, 400, 104);
    EXPECT_EQ(m.min_x, 104);
    EXPECT_EQ(m.max_x, 400);
    mouse_motion(&m, 1000, 1000, 0, 0, 1000);
    EXPECT_EQ(mouse_x(&m), 400);
    EXPECT_EQ(mouse_y(&m), 192);
    mouse_set_position(&m, 0, 0);
    EXPECT_EQ(mouse_x(&m), 104);
}

TEST(Mouse, ButtonsAreCounted)
{
    mouse_state m = text_mouse();
    mouse_count count;

    mouse_set_position(&m, 80, 40);
    EXPECT_EQ(mouse_motion(&m, 0, 0, 0, MOUSE_LEFT, 1000), (uint32_t)MOUSE_LEFT_DOWN);
    EXPECT_EQ(mouse_motion(&m, 0, 0, 0, MOUSE_RIGHT, 1000), (uint32_t)(MOUSE_LEFT_UP | MOUSE_RIGHT_DOWN));
    EXPECT_EQ(mouse_motion(&m, 0, 0, 0, MOUSE_MIDDLE | MOUSE_BUTTON4, 1000),
              (uint32_t)(MOUSE_RIGHT_UP | MOUSE_MIDDLE_DOWN));
    mouse_motion(&m, 0, 0, 0, MOUSE_LEFT, 1000);

    ASSERT_TRUE(mouse_take_presses(&m, 0, &count));
    EXPECT_EQ(count.count, 2);
    EXPECT_EQ(count.x, 80);
    EXPECT_EQ(count.y, 40);
    ASSERT_TRUE(mouse_take_presses(&m, 0, &count));
    EXPECT_EQ(count.count, 0);
    ASSERT_TRUE(mouse_take_releases(&m, 1, &count));
    EXPECT_EQ(count.count, 1);
    ASSERT_TRUE(mouse_take_presses(&m, 3, &count));
    EXPECT_EQ(count.count, 1);
    EXPECT_FALSE(mouse_take_presses(&m, 5, &count));
    EXPECT_EQ(m.buttons, MOUSE_LEFT);
}

TEST(Mouse, WheelIsCountedUntilTaken)
{
    mouse_state m = text_mouse();

    EXPECT_EQ(mouse_motion(&m, 0, 0, 2, 0, 1000), (uint32_t)MOUSE_WHEEL);
    mouse_motion(&m, 0, 0, -3, 0, 1000);
    EXPECT_EQ(mouse_take_wheel(&m), -1);
    EXPECT_EQ(mouse_take_wheel(&m), 0);
}

TEST(Mouse, ExclusionAreaHidesUntilShown)
{
    mouse_state m = text_mouse();

    mouse_show(&m);
    mouse_set_position(&m, 0, 0);
    mouse_exclude(&m, 100, 0, 200, 50);
    EXPECT_TRUE(mouse_visible(&m));
    mouse_motion(&m, 60, 0, 0, 0, 1000);
    EXPECT_TRUE(mouse_visible(&m));
    mouse_motion(&m, 60, 0, 0, 0, 1000);
    EXPECT_FALSE(mouse_visible(&m));
    mouse_show(&m);
    EXPECT_TRUE(mouse_visible(&m));
}

TEST(Mouse, SensitivityScales)
{
    mouse_state m = text_mouse();

    mouse_set_position(&m, 0, 0);
    mouse_set_sensitivity(&m, 100, 25, 50);
    mouse_motion(&m, 8, 32, 0, 0, 1000);
    EXPECT_EQ(mouse_x(&m), 16);
    EXPECT_EQ(mouse_y(&m), 8);
    mouse_set_sensitivity(&m, 500, 0, 50);
    EXPECT_EQ(m.sensitivity_x, 100);
    EXPECT_EQ(m.sensitivity_y, 1);
}

TEST(Mouse, NewScreenKeepsThePointerInside)
{
    mouse_state m = text_mouse();

    mouse_set_position(&m, 639, 199);
    mouse_set_screen(&m, 320, 200, 1, 1);
    EXPECT_EQ(mouse_x(&m), 319);
    EXPECT_EQ(m.max_x, 319);
}

TEST(Mouse, DefaultArrowHasAnOutline)
{
    uint16_t masks[32];

    mouse_default_masks(masks);

    // Every white pixel is cleared by the screen mask first, and the tip's corner is black.
    for(int row = 0; row < 16; row++) EXPECT_EQ(masks[row] & masks[16 + row], 0) << row;

    EXPECT_EQ(masks[0] & 0x8000, 0);
    EXPECT_EQ(masks[15] & 0x0001, 0x0001);
}

TEST(Mouse, PixelsMoveAsTheyAre)
{
    mouse_state m = text_mouse();
    int32_t     x, y;

    mouse_set_position(&m, 0, 0);
    mouse_set_ratio(&m, 16, 32);
    mouse_set_sensitivity(&m, 100, 100, 1);

    // Fast or slow, at any ratio and sensitivity, 24 pixels are 24 pixels: three cells.
    EXPECT_EQ(mouse_motion_pixels(&m, 24, 16, 0), (uint32_t)MOUSE_MOVED);
    EXPECT_EQ(mouse_x(&m), 24);
    EXPECT_EQ(mouse_y(&m), 16);

    // The mickeys count what a mouse would have counted at the ratio: 16 for 8 pixels across, 32 down.
    mouse_take_mickeys(&m, &x, &y);
    EXPECT_EQ(x, 48);
    EXPECT_EQ(y, 64);

    // Buttons are counted as a mouse's are.
    EXPECT_EQ(mouse_motion_pixels(&m, 0, 0, MOUSE_LEFT), (uint32_t)MOUSE_LEFT_DOWN);
    EXPECT_EQ(mouse_motion_pixels(&m, 0, 0, 0), (uint32_t)MOUSE_LEFT_UP);

    // The range holds it.
    mouse_motion_pixels(&m, -1000, 5000, 0);
    EXPECT_EQ(mouse_x(&m), 0);
    EXPECT_EQ(mouse_y(&m), 192);
}

TEST(Mouse, MovesToCountMickeys)
{
    mouse_state m = text_mouse();
    int32_t     x, y;

    mouse_set_position(&m, 0, 0);
    mouse_take_mickeys(&m, &x, &y);

    // A tablet puts the pointer where its pen is: 80 pixels across and 40 down are 80 mickeys and 80 at the default
    // ratio, 8 for 8 pixels across and 16 for 8 down, whatever the sensitivity.
    mouse_set_sensitivity(&m, 100, 100, 1);
    EXPECT_EQ(mouse_move_to(&m, 80, 40), (uint32_t)MOUSE_MOVED);
    EXPECT_EQ(mouse_x(&m), 80);
    EXPECT_EQ(mouse_y(&m), 40);
    mouse_take_mickeys(&m, &x, &y);
    EXPECT_EQ(x, 80);
    EXPECT_EQ(y, 80);

    // Back, and nowhere: the same place raises nothing and counts nothing.
    EXPECT_EQ(mouse_move_to(&m, 16, 40), (uint32_t)MOUSE_MOVED);
    EXPECT_EQ(mouse_move_to(&m, 16, 40), 0U);
    mouse_take_mickeys(&m, &x, &y);
    EXPECT_EQ(x, -64);
    EXPECT_EQ(y, 0);

    // Past the range it counts only what the pointer went.
    EXPECT_EQ(mouse_move_to(&m, 5000, 40), (uint32_t)MOUSE_MOVED);
    mouse_take_mickeys(&m, &x, &y);
    EXPECT_EQ(mouse_x(&m), 632);
    EXPECT_EQ(x, 639 - 16);
}

TEST(Mouse, AccelerationProfiles)
{
    mouse_state m = text_mouse();

    // Normal, the first, adds nothing.
    EXPECT_EQ(m.profile, 1);
    EXPECT_EQ(mouse_acceleration(&m, 100), MOUSE_FACTOR_ONE);
    EXPECT_EQ(std::string(m.profiles.names[0], MOUSE_PROFILE_NAME), "Normal          ");

    // Fast: from 2 mickeys a thirtieth of a second, 1.25; from 4, 1.75; from 16 on, 3.
    ASSERT_TRUE(mouse_select_profile(&m, 3));
    EXPECT_EQ(mouse_acceleration(&m, 1), 16);
    EXPECT_EQ(mouse_acceleration(&m, 2), 20);
    EXPECT_EQ(mouse_acceleration(&m, 5), 28);
    EXPECT_EQ(mouse_acceleration(&m, 100), 48);
    EXPECT_FALSE(mouse_select_profile(&m, 5));
    EXPECT_EQ(m.profile, 3);

    // 30 mickeys in 100 milliseconds is 9 a thirtieth of a second: 2.25 times, after doubling past the threshold.
    mouse_set_ratio(&m, 8, 8);
    mouse_set_position(&m, 0, 0);
    mouse_motion(&m, 30, 0, 0, 0, 100);
    EXPECT_EQ(mouse_x(&m), 128);  // 30 x 2 x 2.25 = 135 pixels, rounded down to a cell.

    // Loaded profiles: one of a single step, its unused steps cut to 32.
    mouse_profiles loaded;

    mouse_default_profiles(&loaded);
    loaded.lengths[1]    = 200;
    loaded.lengths[3]    = 1;
    loaded.speeds[3][0]  = 10;
    loaded.factors[3][0] = 64;
    ASSERT_TRUE(mouse_load_profiles(&m, &loaded, 4));
    EXPECT_EQ(m.profiles.lengths[1], MOUSE_PROFILE_STEPS);
    EXPECT_EQ(mouse_acceleration(&m, 9), 16);
    EXPECT_EQ(mouse_acceleration(&m, 10), 64);
    EXPECT_FALSE(mouse_load_profiles(&m, &loaded, 0));

    // NULL puts DOS64's back; a reset keeps the profiles, as it keeps the sensitivity.
    ASSERT_TRUE(mouse_load_profiles(&m, nullptr, 2));
    EXPECT_EQ(m.profiles.lengths[3], 4);
    mouse_reset(&m, 640, 200, 8, 8);
    EXPECT_EQ(m.profile, 2);
}