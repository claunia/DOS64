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
 * @file edit_output_tests.cpp
 * @brief "Press any key to continue" on the page that shows, as QBasic 1.1 writes it (D336).
 */

#include <gtest/gtest.h>

#include <string>

#include "screen_helpers.h"

extern "C"
{
#include "edit/output.h"
}

namespace
{
std::string visible_row(rbs_console *c, int row)
{
    const uint8_t *cells = rbs_visible_cells(c);
    std::string    out;
    for(int col = 0; col < c->cols; col++) out += (char)cells[((row - 1) * c->cols + col) * 2];
    return out.substr(0, out.find_last_not_of(' ') + 1);
}
}  // namespace

TEST(EditOutput, ThePromptGoesOnTheVisiblePage)
{
    Console t;
    ASSERT_EQ(rbs_screen(&t.c, 0, 1, 0), 0) << "SCREEN 0, , 1, 0: page 1 active, page 0 shown";
    t.locate(25, 1);
    t.item("hidden");
    t.locate(3, 1);
    rbe_prompt p;
    rbe_prompt_show(&t.c, "Press any key to continue", &p);
    EXPECT_EQ(visible_row(&t.c, 25), "Press any key to continue");
    EXPECT_EQ(t.c.active_page, 0) << "while it shows";
    rbe_prompt_hide(&t.c, &p);
    EXPECT_EQ(visible_row(&t.c, 25), "") << "not part of the output screen";
    EXPECT_EQ(t.c.active_page, 1);
    EXPECT_EQ(rbs_csrlin(&t.c), 3) << "the active page's cursor where it was";
}

TEST(EditOutput, ThePromptWithOnePage)
{
    Console t;
    t.line("Line 1");
    rbe_prompt p;
    rbe_prompt_show(&t.c, "Press any key to continue", &p);
    EXPECT_EQ(visible_row(&t.c, 25), "Press any key to continue");
    rbe_prompt_hide(&t.c, &p);
    EXPECT_EQ(visible_row(&t.c, 1), "Line 1");
    EXPECT_EQ(visible_row(&t.c, 25), "");
    EXPECT_EQ(rbs_csrlin(&t.c), 2);
}

TEST(EditOutput, InAGraphicsModeTheShownPage)
{
    Console t;
    ASSERT_EQ(rbs_screen(&t.c, 7, 1, 0), 0) << "SCREEN 7, , 1, 0";
    rbe_prompt p;
    rbe_prompt_show(&t.c, "Press any key to continue", &p);
    EXPECT_EQ(t.g.active_page, 0) << "drawn where it shows";
    rbe_prompt_hide(&t.c, &p);
    EXPECT_EQ(t.g.active_page, 1);
}