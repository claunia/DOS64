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
 * @file screen_start_tests.cpp
 * @brief A program that starts with DOS's cursor below the view: the view scrolls once, as QBasic 1.1's did.
 *
 * Measured on QBasic 1.1: AUTOEXEC.BAT echoed lines until DOS's cursor was on the screen's last row, then ran a
 * program that printed two lines and read rows 20 to 25 back with SCREEN(row, col). CSRLIN was 24 at its start and
 * after each line, and the last row stayed blank: nothing printed is left on row 25 for DOS's prompt to overwrite.
 */

#include <gtest/gtest.h>

#include "screen_helpers.h"

TEST(RbasicScreen, AProgramStartingBelowTheViewScrollsItOnce)
{
    Console t;
    // What DOS showed: FILL3 to FILL26 on rows 1 to 24, its cursor on row 25
    for(int r = 1; r <= 24; r++)
    {
        t.locate(r, 1);
        t.item("FILL" + std::to_string(r + 2));
    }
    t.c.cursor_row[0] = 25;
    t.c.cursor_col[0] = 1;
    rbs_enter_view(&t.c);
    EXPECT_EQ(rbs_csrlin(&t.c), 24);
    EXPECT_EQ(rbs_pos(&t.c), 1);
    t.line("LINE1");
    EXPECT_EQ(rbs_csrlin(&t.c), 24);
    t.line("LINE2");
    EXPECT_EQ(rbs_csrlin(&t.c), 24);
    EXPECT_EQ(t.row(20), "20:FILL25");
    EXPECT_EQ(t.row(21), "21:FILL26");
    EXPECT_EQ(t.row(22), "22:LINE1");
    EXPECT_EQ(t.row(23), "23:LINE2");
    EXPECT_EQ(t.row(24), "");
    EXPECT_EQ(t.row(25), "");

    // A cursor in the view stays where it is
    t.locate(10, 5);
    rbs_enter_view(&t.c);
    EXPECT_EQ(rbs_csrlin(&t.c), 10);
    EXPECT_EQ(rbs_pos(&t.c), 5);
    EXPECT_EQ(t.row(23), "23:LINE2");
}