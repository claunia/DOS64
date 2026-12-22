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
 * @file screen_reset_tests.cpp
 * @brief When SCREEN 0 and WIDTH set the text mode up again in SCREEN 0: the screen cleared, COLOR, the view and the
 *        palette reset.
 *
 * Measured on QBasic 1.1 by programs that changed attribute 1's colour with PALETTE 1, 63, printed on pages 0 and 1,
 * ran one statement, and read the cells back with PEEK at B800h, the attribute controller's palette register with INP,
 * and LOCATE's errors for the view and the width.
 */

#include <gtest/gtest.h>

#include "screen_helpers.h"

namespace
{
/** A statement, then whether page 0 and page 1 were cleared and the palette reset. */
struct Case
{
    const char *what;
    long        mode, colorswitch, apage, vpage;  ///< -2: WIDTH cols (in colorswitch), rows (in apage) instead
    bool        cleared, reset;
};

void prepare(Console &t)
{
    rbs_screen(&t.c, 0, 0, 0);
    rbs_width(&t.c, 80, 25);
    rbs_cls(&t.c, -1);
    rbg_palette(t.c.gfx, 1, 63);
    t.c.vram[t.c.page_size] = 'Y';
    t.locate(3, 5);
    t.item("X");
    t.locate(1, 1);
    t.item("X");
}
}  // namespace

TEST(RbasicScreen, ScreenAndWidthSetTheTextModeUpAgainAsQBasic)
{
    const Case cases[] = {
        {      "SCREEN 0, 0",  0,  0, -1, -1,  true,  true},
        {    "SCREEN 0, , 0",  0, -1,  0, -1, false, false},
        { "SCREEN 0, , 0, 0",  0, -1,  0,  0, false, false},
        {  "SCREEN 0, , , 0",  0, -1, -1,  0, false, false},
        {         "SCREEN 0",  0, -1, -1, -1, false, false},
        {     "SCREEN , , 0", -1, -1,  0, -1, false, false},
        {      "SCREEN 0, 1",  0,  1, -1, -1, false, false},
        { "SCREEN 0, , 1, 0",  0, -1,  1,  0, false, false},
        { "SCREEN 0, , 1, 1",  0, -1,  1,  1, false, false},
        {       "SCREEN , 0", -1,  0, -1, -1,  true,  true},
        {"SCREEN 0, 0, 0, 0",  0,  0,  0,  0,  true,  true},
        {"SCREEN 0, 1, 0, 0",  0,  1,  0,  0, false, false},
        {         "WIDTH 80", -2, 80, -1, -1, false, false},
        {         "WIDTH 40", -2, 40, -1, -1,  true,  true},
        {     "WIDTH 80, 25", -2, 80, 25, -1, false, false},
        {       "WIDTH , 43", -2, -1, 43, -1,  true,  true},
    };
    for(const Case &k : cases)
    {
        Console t;
        prepare(t);
        if(k.mode == -2)
            EXPECT_EQ(rbs_width(&t.c, k.colorswitch, k.apage), 0) << k.what;
        else
            EXPECT_EQ(rbs_screen_switch(&t.c, k.mode, k.colorswitch, k.apage, k.vpage), 0) << k.what;
        EXPECT_EQ(t.c.vram[0], k.cleared ? ' ' : 'X') << k.what;
        EXPECT_EQ(t.c.vram[(2 * t.c.cols + 4) * 2], k.cleared ? ' ' : 'X') << k.what;
        EXPECT_EQ(t.c.vram[t.c.page_size], k.cleared ? ' ' : 'Y') << k.what;
        EXPECT_EQ(t.c.gfx->palette[1], k.reset ? 1 : 63) << k.what;
        if(k.cleared)
        {
            EXPECT_EQ(rbs_csrlin(&t.c), 1) << k.what;
            EXPECT_EQ(rbs_pos(&t.c), 1) << k.what;
        }
    }
}

TEST(RbasicScreen, TheColourSwitchClearsWhenItChanges)
{
    // A sequence QBasic 1.1 ran: each statement after "X" printed at row 3, column 5; whether it was cleared
    struct Step
    {
        long colorswitch, apage, vpage;
        bool cleared;
    };

    const Step steps[] = {
        {  0, -1, -1,  true}, // SCREEN 0, 0
        {  0, -1, -1, false}, // SCREEN 0, 0 again
        {  1, -1, -1,  true}, // SCREEN 0, 1
        {  1, -1, -1, false}, // SCREEN 0, 1 again
        {  0, -1, -1,  true}, // SCREEN 0, 0
        {  1,  0,  0,  true}, // SCREEN 0, 1, 0, 0
        {  0,  0,  0,  true}, // SCREEN 0, 0, 0, 0
        {  1,  0, -1,  true}, // SCREEN 0, 1, 0
        {  0, -1,  0,  true}, // SCREEN 0, 0, , 0
        {  1, -1,  0,  true}, // SCREEN 0, 1, , 0
        {  0, -1, -1,  true}, // SCREEN 0, 0
        {  2, -1, -1,  true}, // SCREEN 0, 2: on, as 1
        {  0, -1, -1,  true}, // SCREEN 0, 0
        {255, -1, -1,  true}, // SCREEN 0, 255
    };
    Console t;
    rbs_color(&t.c, true, 14, true, 1, false, 0);
    rbs_view_print(&t.c, true, 2, 10);
    for(const Step &s : steps)
    {
        t.locate(3, 5);
        t.item("X");
        EXPECT_EQ(rbs_screen_switch(&t.c, 0, s.colorswitch, s.apage, s.vpage), 0);
        EXPECT_EQ(t.c.vram[(2 * t.c.cols + 4) * 2], s.cleared ? ' ' : 'X')
            << "SCREEN 0, " << s.colorswitch << ", " << s.apage << ", " << s.vpage;
    }
    // Set up again: COLOR 7, 0 and every row in reach, as QBasic's LOCATE 20 found
    EXPECT_EQ(t.c.attribute, 0x07);
    EXPECT_EQ(t.c.view_top, 1);
    EXPECT_EQ(t.c.view_bottom, 24);

    // Left out, the switch turns colour on without setting the mode up: SCREEN 0, 1 after it changes nothing
    rbs_screen_switch(&t.c, 0, 0, -1, -1);
    rbs_screen(&t.c, 0, 0, 0);
    t.locate(3, 5);
    t.item("X");
    rbs_screen_switch(&t.c, 0, 1, 0, 0);
    EXPECT_EQ(t.c.vram[(2 * t.c.cols + 4) * 2], 'X');

    // WIDTH keeps the switch: colour stays off after a new width, and SCREEN 0, 1 sets the mode up
    rbs_screen_switch(&t.c, 0, 0, -1, -1);
    rbs_width(&t.c, 40, -1);
    rbs_width(&t.c, 80, -1);
    t.locate(3, 5);
    t.item("X");
    rbs_screen_switch(&t.c, 0, 1, -1, -1);
    EXPECT_EQ(t.c.vram[(2 * t.c.cols + 4) * 2], ' ');

    // A width kept across the setting up
    rbs_width(&t.c, 40, -1);
    rbs_screen_switch(&t.c, 0, 0, -1, -1);
    EXPECT_EQ(t.c.cols, 40);
}