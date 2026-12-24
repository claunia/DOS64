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
 * @file view_tests.cpp
 * @brief Tests of DEBUG's full-screen view without the screen: where its panes go, the kinds of its command lines, its
 * command line's editing, its panes' wrapped lines and DEBUG's flags.
 */

#include <cstring>
#include <memory>
#include <string>

#include <gtest/gtest.h>

#include <tui/tui.h>

#include "viewlay.h"

namespace
{

/** Whether two shown panes overlap. */
bool overlap(const view_box &a, const view_box &b)
{
    return a.shown && b.shown && a.row < b.row + b.rows && b.row < a.row + a.rows && a.column < b.column + b.columns &&
           b.column < a.column + a.columns;
}

TEST(view_layout, EightyByTwentyFive)
{
    view_layout l;

    ASSERT_TRUE(view_layout_make(80, 25, VIEW_PANES, &l));
    EXPECT_EQ(l.area_top, 1);
    EXPECT_EQ(l.area_bottom, 22);
    EXPECT_EQ(l.command_row, 23);
    EXPECT_EQ(l.status_row, 24);
    EXPECT_EQ(l.divider, 56);

    const view_box &code = l.panes[VIEW_PANE_CODE], &stack = l.panes[VIEW_PANE_STACK];
    const view_box &locals = l.panes[VIEW_PANE_LOCALS], &memory = l.panes[VIEW_PANE_MEMORY];
    const view_box &output = l.panes[VIEW_PANE_OUTPUT], &registers = l.panes[VIEW_PANE_REGISTERS];
    const view_box &watches = l.panes[VIEW_PANE_WATCHES];

    EXPECT_EQ(code.row, 1);
    EXPECT_EQ(code.rows, 8);
    EXPECT_EQ(code.columns, 56);
    EXPECT_EQ(stack.row, 9);
    EXPECT_EQ(stack.rows, 4);
    EXPECT_EQ(locals.row, 9);
    EXPECT_EQ(stack.columns + 1 + locals.columns, 56);
    EXPECT_EQ(l.band_divider, stack.columns);
    EXPECT_EQ(memory.row, 13);
    EXPECT_EQ(memory.rows, 3);
    EXPECT_EQ(output.row, 16);
    EXPECT_EQ(output.row + output.rows - 1, 22);

    // The registers: a title, 16 general registers, RIP, RFLAGS and DEBUG's flags line, 23 columns wide.
    EXPECT_EQ(registers.column, 57);
    EXPECT_EQ(registers.columns, VIEW_RIGHT_WIDTH);
    EXPECT_EQ(registers.rows, 20);
    EXPECT_EQ(watches.row, 21);
    EXPECT_EQ(watches.row + watches.rows - 1, 22);

    for(int a = 0; a < VIEW_PANES; a++)
    {
        EXPECT_TRUE(l.panes[a].shown);
        EXPECT_LE(l.panes[a].column + l.panes[a].columns, 80);

        for(int b = a + 1; b < VIEW_PANES; b++) EXPECT_FALSE(overlap(l.panes[a], l.panes[b])) << a << " " << b;
    }
}

TEST(view_layout, TallerAndWiderScreensGrowThePanes)
{
    view_layout small, tall;

    ASSERT_TRUE(view_layout_make(80, 25, VIEW_PANES, &small));
    ASSERT_TRUE(view_layout_make(132, 50, VIEW_PANES, &tall));

    // 25 rows more: the code half, the stack and locals a quarter, memory an eighth, the output the rest.
    EXPECT_EQ(tall.panes[VIEW_PANE_CODE].rows, small.panes[VIEW_PANE_CODE].rows + 12);
    EXPECT_EQ(tall.panes[VIEW_PANE_STACK].rows, small.panes[VIEW_PANE_STACK].rows + 6);
    EXPECT_EQ(tall.panes[VIEW_PANE_MEMORY].rows, small.panes[VIEW_PANE_MEMORY].rows + 3);
    EXPECT_EQ(tall.panes[VIEW_PANE_OUTPUT].row + tall.panes[VIEW_PANE_OUTPUT].rows - 1, tall.area_bottom);
    EXPECT_EQ(tall.panes[VIEW_PANE_CODE].columns, 132 - VIEW_RIGHT_WIDTH - 1);
    EXPECT_EQ(tall.panes[VIEW_PANE_REGISTERS].rows, 20);
    EXPECT_EQ(tall.panes[VIEW_PANE_WATCHES].rows, tall.area_bottom - tall.area_top + 1 - 20);
    EXPECT_EQ(tall.command_row, 48);
}

TEST(view_layout, ZoomedPaneTakesTheWholeArea)
{
    view_layout l;

    ASSERT_TRUE(view_layout_make(80, 25, VIEW_PANE_MEMORY, &l));
    EXPECT_TRUE(l.panes[VIEW_PANE_MEMORY].shown);
    EXPECT_EQ(l.panes[VIEW_PANE_MEMORY].row, 1);
    EXPECT_EQ(l.panes[VIEW_PANE_MEMORY].rows, 22);
    EXPECT_EQ(l.panes[VIEW_PANE_MEMORY].columns, 80);
    EXPECT_EQ(l.divider, -1);

    for(int p = 0; p < VIEW_PANES; p++)
        if(p != VIEW_PANE_MEMORY) EXPECT_FALSE(l.panes[p].shown);
}

TEST(view_layout, RefusesSmallScreens)
{
    view_layout l;

    EXPECT_FALSE(view_layout_make(40, 25, VIEW_PANES, &l));
    EXPECT_FALSE(view_layout_make(80, 24, VIEW_PANES, &l));
}

TEST(view_line, Kinds)
{
    EXPECT_EQ(view_line_classify(""), VIEW_LINE_EMPTY);
    EXPECT_EQ(view_line_classify("   "), VIEW_LINE_EMPTY);
    EXPECT_EQ(view_line_classify("G"), VIEW_LINE_RUNS);
    EXPECT_EQ(view_line_classify("g =100 200"), VIEW_LINE_RUNS);
    EXPECT_EQ(view_line_classify("t 3"), VIEW_LINE_RUNS);
    EXPECT_EQ(view_line_classify("P"), VIEW_LINE_RUNS);
    EXPECT_EQ(view_line_classify(".S"), VIEW_LINE_RUNS);
    EXPECT_EQ(view_line_classify(" .n 2"), VIEW_LINE_RUNS);
    EXPECT_EQ(view_line_classify(".O"), VIEW_LINE_RUNS);
    EXPECT_EQ(view_line_classify(".SYM main"), VIEW_LINE_PLAIN);
    EXPECT_EQ(view_line_classify(".view"), VIEW_LINE_VIEW);
    EXPECT_EQ(view_line_classify(".VIEWS"), VIEW_LINE_PLAIN);
    EXPECT_EQ(view_line_classify("D 100"), VIEW_LINE_PLAIN);
    EXPECT_EQ(view_line_classify("R"), VIEW_LINE_PLAIN);
    EXPECT_EQ(view_line_classify("R RAX"), VIEW_LINE_ASKS);
    EXPECT_EQ(view_line_classify("rf"), VIEW_LINE_ASKS);
    EXPECT_EQ(view_line_classify("A"), VIEW_LINE_ASKS);
    EXPECT_EQ(view_line_classify("E 100"), VIEW_LINE_ASKS);
    EXPECT_EQ(view_line_classify("E @dbgsrc_release"), VIEW_LINE_ASKS);
    EXPECT_EQ(view_line_classify("E @dbgsrc_release 1"), VIEW_LINE_PLAIN);
    EXPECT_EQ(view_line_classify("e 100,1"), VIEW_LINE_PLAIN);
    EXPECT_EQ(view_line_classify("Q"), VIEW_LINE_QUIT);
    EXPECT_EQ(view_line_classify("q x"), VIEW_LINE_PLAIN);
}

std::string typed(view_edit &e, const char *keys)
{
    for(const char *k = keys; *k; k++) view_edit_key(&e, (uint16_t)(unsigned char)*k);

    return std::string(e.text, e.length);
}

TEST(view_edit, TypesMovesAndDeletes)
{
    view_edit e{};

    EXPECT_EQ(typed(e, ".P x"), ".P x");
    EXPECT_EQ(e.cursor, 4u);
    EXPECT_EQ(view_edit_key(&e, TUI_KEY_HOME), VIEW_EDIT_CHANGED);
    EXPECT_EQ(view_edit_key(&e, TUI_KEY_DELETE), VIEW_EDIT_CHANGED);
    EXPECT_EQ(std::string(e.text), "P x");
    view_edit_key(&e, TUI_KEY_RIGHT);
    EXPECT_EQ(typed(e, "Q"), "PQ x");
    view_edit_key(&e, 8);
    view_edit_key(&e, TUI_KEY_END);
    EXPECT_EQ(typed(e, "yz"), "P xyz");
    view_edit_key(&e, 8);
    EXPECT_EQ(std::string(e.text), "P xy");
    EXPECT_EQ(view_edit_key(&e, '\r'), VIEW_EDIT_ENTER);
    EXPECT_EQ(view_edit_key(&e, TUI_KEY_F1 + 6), VIEW_EDIT_NOT_MINE);
    EXPECT_EQ(view_edit_key(&e, TUI_KEY_UP), VIEW_EDIT_NOT_MINE);
    view_edit_key(&e, 27);
    EXPECT_EQ(e.length, 0u);
    EXPECT_EQ(e.text[0], '\0');
}

TEST(view_edit, KeepsWithinItsBuffer)
{
    view_edit e{};

    for(int i = 0; i < VIEW_LINE_SIZE + 10; i++) view_edit_key(&e, 'x');

    EXPECT_EQ(e.length, (size_t)VIEW_LINE_SIZE - 1);
    EXPECT_EQ(strlen(e.text), e.length);
}

std::string row(const view_log &log, int width, size_t index)
{
    char text[VIEW_LOG_WIDTH];

    return view_log_row(&log, width, index, text, sizeof(text)) ? text : "<none>";
}

TEST(view_log, LinesWrapsAndTabs)
{
    auto log = std::make_unique<view_log>();

    view_log_clear(log.get());
    view_log_add(log.get(), "one\r\ntwo ", 10);
    view_log_add(log.get(), "halves\n", 7);
    view_log_add(log.get(), "a\tb\n", 4);
    view_log_add(log.get(), "0123456789", 10);

    ASSERT_EQ(log->count, 4u);
    EXPECT_EQ(row(*log, 0, 0), "one");
    EXPECT_EQ(row(*log, 0, 1), "two halves");
    EXPECT_EQ(row(*log, 0, 2), "a       b");
    EXPECT_EQ(row(*log, 0, 3), "0123456789");
    EXPECT_EQ(view_log_rows(log.get(), 0), 4u);

    // Wrapped to 4: "two halves" takes 3 rows, "a       b" 3, "0123456789" 3.
    EXPECT_EQ(view_log_rows(log.get(), 4), 10u);
    EXPECT_EQ(row(*log, 4, 1), "two ");
    EXPECT_EQ(row(*log, 4, 2), "halv");
    EXPECT_EQ(row(*log, 4, 3), "es");
    EXPECT_EQ(row(*log, 4, 9), "89");
    EXPECT_EQ(row(*log, 4, 10), "<none>");
}

TEST(view_log, ForgetsTheOldestLines)
{
    auto log = std::make_unique<view_log>();

    view_log_clear(log.get());

    for(int i = 0; i < VIEW_LOG_LINES + 5; i++)
    {
        std::string line = std::to_string(i) + "\n";

        view_log_add(log.get(), line.c_str(), line.size());
    }

    EXPECT_EQ(log->count, (unsigned)VIEW_LOG_LINES);
    EXPECT_EQ(row(*log, 0, 0), "5");
    EXPECT_EQ(row(*log, 0, VIEW_LOG_LINES - 1), std::to_string(VIEW_LOG_LINES + 4));
}

TEST(view_log, SplitsLinesLongerThanAnEntry)
{
    auto        log = std::make_unique<view_log>();
    std::string longer(VIEW_LOG_WIDTH + 20, 'x');

    view_log_clear(log.get());
    view_log_add(log.get(), longer.c_str(), longer.size());

    EXPECT_EQ(log->count, 2u);
    EXPECT_EQ(row(*log, 0, 0).size(), (size_t)VIEW_LOG_WIDTH - 1);
    EXPECT_EQ(row(*log, 0, 1).size(), longer.size() - (VIEW_LOG_WIDTH - 1));
}

TEST(view_flags, AsDebugShowsThem)
{
    char text[32];

    view_flags_text(0x202, text, sizeof(text));
    EXPECT_STREQ(text, "NV UP EI PL NZ NA PO NC");
    EXPECT_EQ(strlen(text), (size_t)VIEW_RIGHT_WIDTH);
    view_flags_text(0xED5, text, sizeof(text));
    EXPECT_STREQ(text, "OV DN EI NG ZR AC PE CY");
}

TEST(view_frame, LosesItsAddress)
{
    char frame[] = ">1  0000000100791683  main(argc=1)  C:\\TESTS\\HELLO.C:9";
    char other[] = ">1  main  but not a frame";

    view_frame_brief(frame);
    EXPECT_STREQ(frame, ">1  main(argc=1)  C:\\TESTS\\HELLO.C:9");
    view_frame_brief(other);
    EXPECT_STREQ(other, ">1  main  but not a frame");
}

TEST(view_scroll, ScrollsAsLittleAsNeeded)
{
    EXPECT_EQ(view_scroll(10, 12, 5), 10u);
    EXPECT_EQ(view_scroll(10, 15, 5), 11u);
    EXPECT_EQ(view_scroll(10, 3, 5), 3u);
    EXPECT_EQ(view_scroll(0, 0, 5), 0u);
}

}  // namespace