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
 * @file graphics_step_tests.cpp
 * @brief STEP in the statements with two coordinate pairs, and where they leave the graphics cursor.
 *
 * The values are what qbasic/STEP.BAS found on QBasic 1.1: a second pair's STEP is relative to the first pair, not
 * to the graphics cursor, in pixels, in a VIEW's frame and in WINDOW's units.
 */

#include <gtest/gtest.h>

#include "graphics_scene.h"

namespace
{

/** LINE with its own pairs, either of them STEP. */
int LineSteps(rbg_screen *s, rbg_coord from, rbg_coord to, long c, rbg_line_shape shape = RBG_LINE)
{ return rbg_line(s, &from, to, true, c, shape, false, 0); }

void ExpectCursor(rbg_screen *s, double x, double y, double lx, double ly)
{
    EXPECT_EQ(Cursor(s, 0), x);
    EXPECT_EQ(Cursor(s, 1), y);
    EXPECT_EQ(Cursor(s, 2), lx);
    EXPECT_EQ(Cursor(s, 3), ly);
}

}  // namespace

TEST(RbasicGraphicsStep, LineSecondStepFromTheFirstPoint)
{
    Screen      scr(13);
    rbg_screen *s = &scr.s;

    /* PSET (5, 5), 1: LINE (100, 100)-STEP(10, 10), 4 */
    rbg_pset(s, At(5, 5), true, 1, false);
    ASSERT_EQ(LineSteps(s, At(100, 100), Step(10, 10), 4), 0);
    ExpectCursor(s, 110, 110, 110, 110);
    EXPECT_EQ(Point(s, 110, 110), 4);
    EXPECT_EQ(Point(s, 105, 105), 4);
    EXPECT_EQ(Point(s, 15, 15), 0);
    EXPECT_EQ(Point(s, 10, 10), 0);

    /* PSET (5, 5), 1: LINE STEP(10, 10)-STEP(5, 5), 4: from (15, 15) to (20, 20). */
    rbg_cls(s);
    rbg_pset(s, At(5, 5), true, 1, false);
    ASSERT_EQ(LineSteps(s, Step(10, 10), Step(5, 5), 4), 0);
    ExpectCursor(s, 20, 20, 20, 20);
    EXPECT_EQ(Point(s, 15, 15), 4);
    EXPECT_EQ(Point(s, 20, 20), 4);
    EXPECT_EQ(Point(s, 10, 10), 0);
    EXPECT_EQ(Point(s, 17, 17), 4);
    EXPECT_EQ(Point(s, 12, 12), 0);

    /* LINE -STEP(10, 10): from the graphics cursor, and relative to it. */
    rbg_cls(s);
    rbg_pset(s, At(5, 5), true, 1, false);
    ASSERT_EQ(rbg_line(s, nullptr, Step(10, 10), true, 4, RBG_LINE, false, 0), 0);
    ExpectCursor(s, 15, 15, 15, 15);
    EXPECT_EQ(Point(s, 15, 15), 4);
}

TEST(RbasicGraphicsStep, BoxSecondStepFromTheFirstPoint)
{
    Screen      scr(13);
    rbg_screen *s = &scr.s;

    /* LINE (100, 100)-STEP(10, 20), 4, B */
    rbg_pset(s, At(5, 5), true, 1, false);
    ASSERT_EQ(LineSteps(s, At(100, 100), Step(10, 20), 4, RBG_BOX), 0);
    ExpectCursor(s, 110, 120, 110, 120);
    EXPECT_EQ(Point(s, 110, 120), 4);
    EXPECT_EQ(Point(s, 110, 100), 4);
    EXPECT_EQ(Point(s, 15, 25), 0);
    EXPECT_EQ(Point(s, 100, 120), 4);

    /* LINE (100, 100)-STEP(10, 20), 4, BF */
    rbg_cls(s);
    rbg_pset(s, At(5, 5), true, 1, false);
    ASSERT_EQ(LineSteps(s, At(100, 100), Step(10, 20), 4, RBG_BOX_FILLED), 0);
    ExpectCursor(s, 110, 120, 110, 120);
    EXPECT_EQ(Point(s, 110, 120), 4);
    EXPECT_EQ(Point(s, 105, 110), 4);
    EXPECT_EQ(Point(s, 15, 25), 0);
    EXPECT_EQ(Point(s, 111, 121), 0);

    /* LINE (100, 100)-STEP(-10, -20), 4, B */
    rbg_cls(s);
    rbg_pset(s, At(5, 5), true, 1, false);
    ASSERT_EQ(LineSteps(s, At(100, 100), Step(-10, -20), 4, RBG_BOX), 0);
    ExpectCursor(s, 90, 80, 90, 80);
    EXPECT_EQ(Point(s, 90, 80), 4);
    EXPECT_EQ(Point(s, 15, 25), 0);
}

TEST(RbasicGraphicsStep, LineSecondStepInWindowAndView)
{
    Screen      scr(13);
    rbg_screen *s = &scr.s;

    /* WINDOW SCREEN (0, 0)-(159, 99): PSET (5, 5), 1: LINE (50, 50)-STEP(5, 5), 4 */
    rbg_window(s, true, true, 0, 0, 159, 99);
    rbg_pset(s, At(5, 5), true, 1, false);
    ASSERT_EQ(LineSteps(s, At(50, 50), Step(5, 5), 4), 0);
    ExpectCursor(s, 110, 111, 55, 55);
    EXPECT_EQ(Point(s, 55, 55), 4);
    EXPECT_EQ(Point(s, 10, 10), 0);

    /* VIEW (10, 10)-(200, 150): the same in the view's pixels. */
    rbg_window(s, false, false, 0, 0, 0, 0);
    rbg_cls(s);
    rbg_view(s, true, false, 10, 10, 200, 150, false, 0, false, 0);
    rbg_pset(s, At(5, 5), true, 1, false);
    ASSERT_EQ(LineSteps(s, At(50, 50), Step(5, 5), 4), 0);
    ExpectCursor(s, 55, 55, 55, 55);
    EXPECT_EQ(Point(s, 55, 55), 4);
    EXPECT_EQ(Point(s, 10, 10), 0);

    /* SCREEN 12: LINE (100, 100)-STEP(10, 10), 4 */
    Screen twelve(12);
    rbg_pset(&twelve.s, At(5, 5), true, 1, false);
    ASSERT_EQ(LineSteps(&twelve.s, At(100, 100), Step(10, 10), 4), 0);
    ExpectCursor(&twelve.s, 110, 110, 110, 110);
}

TEST(RbasicGraphicsStep, GetSecondStepFromTheFirstPoint)
{
    uint8_t buffer[4096];

    /* GET (100, 100)-STEP(10, 20): 11 by 21 pixels; GET STEP(10, 10)-STEP(5, 7) after PSET (5, 5): 6 by 8. */
    Screen      scr(13);
    rbg_screen *s = &scr.s;
    rbg_pset(s, At(5, 5), true, 1, false);
    ASSERT_EQ(rbg_get(s, At(100, 100), Step(10, 20), buffer, sizeof buffer), 0);
    EXPECT_EQ(buffer[0] | buffer[1] << 8, 88);
    EXPECT_EQ(buffer[2] | buffer[3] << 8, 21);
    rbg_pset(s, At(5, 5), true, 1, false);
    ASSERT_EQ(rbg_get(s, Step(10, 10), Step(5, 7), buffer, sizeof buffer), 0);
    EXPECT_EQ(buffer[0] | buffer[1] << 8, 48);
    EXPECT_EQ(buffer[2] | buffer[3] << 8, 8);

    /* WINDOW SCREEN (0, 0)-(159, 99): GET (20, 20)-STEP(5, 6) is pixels 40 to 50 by 40 to 52. */
    rbg_window(s, true, true, 0, 0, 159, 99);
    rbg_pset(s, At(5, 5), true, 1, false);
    ASSERT_EQ(rbg_get(s, At(20, 20), Step(5, 6), buffer, sizeof buffer), 0);
    EXPECT_EQ(buffer[0] | buffer[1] << 8, 88);
    EXPECT_EQ(buffer[2] | buffer[3] << 8, 13);

    /* VIEW (10, 10)-(200, 150): GET (20, 20)-STEP(5, 6) in the view's pixels. */
    rbg_window(s, false, false, 0, 0, 0, 0);
    rbg_view(s, true, false, 10, 10, 200, 150, false, 0, false, 0);
    rbg_pset(s, At(5, 5), true, 1, false);
    ASSERT_EQ(rbg_get(s, At(20, 20), Step(5, 6), buffer, sizeof buffer), 0);
    EXPECT_EQ(buffer[0] | buffer[1] << 8, 48);
    EXPECT_EQ(buffer[2] | buffer[3] << 8, 7);

    /* SCREEN 12, its width in pixels. */
    Screen twelve(12);
    rbg_pset(&twelve.s, At(5, 5), true, 1, false);
    ASSERT_EQ(rbg_get(&twelve.s, At(100, 100), Step(10, 20), buffer, sizeof buffer), 0);
    EXPECT_EQ(buffer[0] | buffer[1] << 8, 11);
    EXPECT_EQ(buffer[2] | buffer[3] << 8, 21);
}

TEST(RbasicGraphicsStep, GetAndPutMoveTheCursor)
{
    uint8_t buffer[4096];

    Screen      scr(13);
    rbg_screen *s = &scr.s;

    /* GET leaves the graphics cursor at its second corner, PUT at its point (qbasic/STEP.BAS). */
    rbg_pset(s, At(5, 5), true, 1, false);
    ASSERT_EQ(rbg_get(s, At(100, 100), Step(10, 20), buffer, sizeof buffer), 0);
    ExpectCursor(s, 110, 120, 110, 120);
    rbg_pset(s, At(5, 5), true, 1, false);
    ASSERT_EQ(rbg_get(s, Step(10, 10), Step(5, 7), buffer, sizeof buffer), 0);
    ExpectCursor(s, 20, 22, 20, 22);
    rbg_pset(s, At(5, 5), true, 1, false);
    ASSERT_EQ(rbg_get(s, At(20, 20), At(30, 33), buffer, sizeof buffer), 0);
    ExpectCursor(s, 30, 33, 30, 33);
    rbg_pset(s, At(5, 5), true, 1, false);
    ASSERT_EQ(rbg_put(s, At(40, 40), buffer, sizeof buffer, RBG_PUT_PSET), 0);
    ExpectCursor(s, 40, 40, 40, 40);
    rbg_pset(s, At(5, 5), true, 1, false);
    ASSERT_EQ(rbg_put(s, Step(40, 40), buffer, sizeof buffer, RBG_PUT_PSET), 0);
    ExpectCursor(s, 45, 45, 45, 45);

    /* In WINDOW's units, and in a VIEW's frame. */
    rbg_window(s, true, true, 0, 0, 159, 99);
    rbg_pset(s, At(5, 5), true, 1, false);
    ASSERT_EQ(rbg_get(s, At(20, 20), Step(5, 6), buffer, sizeof buffer), 0);
    ExpectCursor(s, 50, 52, 25, 26);
    rbg_window(s, false, false, 0, 0, 0, 0);
    rbg_view(s, true, false, 10, 10, 200, 150, false, 0, false, 0);
    rbg_pset(s, At(5, 5), true, 1, false);
    ASSERT_EQ(rbg_get(s, At(20, 20), Step(5, 6), buffer, sizeof buffer), 0);
    ExpectCursor(s, 25, 26, 25, 26);
    rbg_view(s, false, false, 0, 0, 0, 0, false, 0, false, 0);

    /* Even when they fail (qbasic/GETPUT.BAS): an array too small, a corner off the screen, an image beyond it. */
    rbg_pset(s, At(5, 5), true, 1, false);
    EXPECT_EQ(rbg_get(s, At(100, 100), At(120, 120), buffer, 6), 5);
    ExpectCursor(s, 120, 120, 120, 120);
    rbg_pset(s, At(5, 5), true, 1, false);
    EXPECT_EQ(rbg_get(s, At(-5, 100), At(120, 120), buffer, sizeof buffer), 5);
    ExpectCursor(s, 120, 120, 120, 120);
    rbg_pset(s, At(5, 5), true, 1, false);
    ASSERT_EQ(rbg_get(s, At(10, 10), At(30, 30), buffer, sizeof buffer), 0);
    ExpectCursor(s, 30, 30, 30, 30);
    rbg_pset(s, At(5, 5), true, 1, false);
    EXPECT_EQ(rbg_put(s, At(310, 190), buffer, sizeof buffer, RBG_PUT_XOR), 5);
    ExpectCursor(s, 310, 190, 310, 190);
    rbg_pset(s, At(5, 5), true, 1, false);
    EXPECT_EQ(rbg_put(s, At(-3, 10), buffer, sizeof buffer, RBG_PUT_XOR), 5);
    ExpectCursor(s, -3, 10, -3, 10);
}