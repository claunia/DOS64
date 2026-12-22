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
 * @file screen_graphics_tests.cpp
 * @brief Text in the graphics modes: where characters go, how they are drawn, scrolled, cleared and read back.
 *
 * The rules were measured on QBasic 1.1 by qbasic/SCREEN3.BAS and SCREEN7.BAS, which drew characters over filled
 * screens and read their cells back with POINT; QBasic draws with the VGA's font, these tests with one of their own
 * whose glyphs all differ, so that what they check is where and in what colours a glyph goes.
 */

#include <gtest/gtest.h>

#include "screen_helpers.h"

namespace
{
constexpr int ILLEGAL = RB_ERR_ILLEGAL_FUNCTION_CALL;

const int all_modes[] = {1, 2, 7, 8, 9, 10, 11, 12, 13};

int point(const Console &t, int x, int y)
{
    const rbg_mode *m = t.g.mode;
    return t.g.page[t.g.active_page][(size_t)y * (size_t)m->width + (size_t)x];
}

void fill(Console &t, int color)
{
    const rbg_mode *m = t.g.mode;
    memset(t.g.page[t.g.active_page], color, (size_t)m->width * (size_t)m->height);
}

/** Whether a cell holds a character's glyph in a colour on colour 0. */
bool cell_is(const Console &t, int row, int col, int ch, int color)
{
    int                         h = t.c.char_height;
    const std::vector<uint8_t> &f = h == 8 ? t.font.f8 : h == 14 ? t.font.f14 : t.font.f16;
    for(int y = 0; y < h; y++)
        for(int x = 0; x < 8; x++)
        {
            bool on = f[(size_t)ch * (size_t)h + (size_t)y] & (0x80 >> x);
            if(point(t, (col - 1) * 8 + x, (row - 1) * h + y) != (on ? color : 0)) return false;
        }
    return true;
}
}  // namespace

TEST(RbasicScreenGraphics, ModesTextSizeAndScrolling)
{
    /* Each mode's text, and the row the cursor is on after 70 lines: the view is all rows but the last. */
    const int sizes[][4] = {
        { 1, 40, 25,  8},
        { 2, 80, 25,  8},
        { 7, 40, 25,  8},
        { 8, 80, 25,  8},
        { 9, 80, 25, 14},
        {10, 80, 25, 14},
        {11, 80, 30, 16},
        {12, 80, 30, 16},
        {13, 40, 25,  8},
    };
    for(const auto &s : sizes)
    {
        Console t;
        ASSERT_EQ(rbs_screen(&t.c, s[0], -1, -1), 0);
        EXPECT_EQ(t.c.cols, s[1]);
        EXPECT_EQ(t.c.rows, s[2]);
        EXPECT_EQ(t.c.char_height, s[3]);
        EXPECT_EQ(t.locate(s[2], s[1]), 0);
        EXPECT_EQ(t.locate(s[2] + 1, 1), ILLEGAL);
        rbs_cls(&t.c, -1);
        for(int i = 1; i <= 70; i++) t.item("L").item(" " + std::to_string(i) + " ").end();
        EXPECT_EQ(rbs_csrlin(&t.c), s[2] - 1) << s[0];
        EXPECT_EQ(rbs_pos(&t.c), 1);
    }
}

TEST(RbasicScreenGraphics, CharactersFillTheirCells)
{
    for(int mode : all_modes)
    {
        Console t;
        rbs_screen(&t.c, mode, -1, -1);
        int fc = mode == 2 || mode == 11 ? 1 : 2;
        int tc = mode == 2 || mode == 11 ? 1 : 3;
        fill(t, fc);
        if(mode != 1 && mode != 2 && mode != 11) EXPECT_EQ(rbs_color(&t.c, true, tc, false, 0, false, 0), 0);
        t.locate(2, 3);
        t.item("A");
        EXPECT_EQ(rbs_csrlin(&t.c), 2);
        EXPECT_EQ(rbs_pos(&t.c), 4);
        /* The glyph in the text colour, the rest of its cell 0, the next cell as it was. */
        EXPECT_TRUE(cell_is(t, 2, 3, 'A', tc)) << mode;
        EXPECT_EQ(point(t, 3 * 8, 1 * t.c.char_height), fc);
        EXPECT_EQ(t.scr(2, 3), 'A');
        EXPECT_EQ(t.scr(2, 3, true), mode == 10 ? 15 : tc) << mode;
        /* A cell all lit reads as the full block, one with nothing lit as a space. */
        EXPECT_EQ(t.scr(2, 4), 219);
        EXPECT_EQ(t.scr(1, 1), 219);
        t.locate(3, 3);
        t.item(std::string("\xDB\0 ", 3));
        EXPECT_TRUE(cell_is(t, 3, 3, 219, tc));
        EXPECT_TRUE(cell_is(t, 3, 4, 0, tc));
        EXPECT_EQ(t.scr(3, 3), 219);
        EXPECT_EQ(t.scr(3, 4), 32);
        EXPECT_EQ(t.scr(3, 4, true), 0);
        EXPECT_EQ(t.scr(3, 5), 32);
    }
}

TEST(RbasicScreenGraphics, ScreenFunctionReadsColours)
{
    /* Cells of an 8-line mode: blank, all colour 1, all 2, half 1 and half 2, two pixels, two pixels, one pixel; then
     * "A" in colour 1 and in 2 and "g" in 3, as COLOR gives them. */
    const int modes[] = {1, 2, 7, 13};
    for(int mode : modes)
    {
        Console t;
        rbs_screen(&t.c, mode, -1, -1);
        int      w   = t.g.mode->width;
        uint8_t *p   = t.g.page[0];
        int      two = mode == 2 ? 1 : 2;
        for(int y = 0; y < 8; y++)
        {
            for(int x = 8; x < 16; x++) p[y * w + x] = 1;
            for(int x = 16; x < 24; x++) p[y * w + x] = (uint8_t)two;
            for(int x = 24; x < 28; x++) p[y * w + x] = 1;
            for(int x = 28; x < 32; x++) p[y * w + x] = (uint8_t)two;
        }
        p[3 * w + 35]           = (uint8_t)two;
        p[3 * w + 36]           = 1;
        p[3 * w + 44]           = 1;
        p[3 * w + 45]           = (uint8_t)two;
        p[7 * w + 54]           = 3;
        const int attributes[7] = {0, 1, two, two, 0, 0, 0};
        const int chars[7]      = {32, 219, 219, 219, 32, 32, 32};
        for(int col = 1; col <= 7; col++)
        {
            EXPECT_EQ(t.scr(1, col), chars[col - 1]) << mode << " " << col;
            EXPECT_EQ(t.scr(1, col, true), attributes[col - 1]) << mode << " " << col;
        }
    }
    /* What COLOR made the text: SCREEN 10 reads its colours 1, 2 and 3 as 3, 12 and 15. */
    const int colours[][4] = {
        { 7, 1,  2,  3},
        { 9, 1,  2,  3},
        {10, 3, 12, 15},
        {12, 1,  2,  3},
        {13, 1,  2,  3},
    };
    for(const auto &k : colours)
    {
        Console t;
        rbs_screen(&t.c, k[0], -1, -1);
        rbs_color(&t.c, true, 1, false, 0, false, 0);
        t.item("A");
        rbs_color(&t.c, true, 2, false, 0, false, 0);
        t.item("A");
        rbs_color(&t.c, true, 3, false, 0, false, 0);
        t.item("g");
        EXPECT_EQ(t.scr(1, 1), 'A');
        EXPECT_EQ(t.scr(1, 1, true), k[1]) << k[0];
        EXPECT_EQ(t.scr(1, 2, true), k[2]) << k[0];
        EXPECT_EQ(t.scr(1, 3), 'g');
        EXPECT_EQ(t.scr(1, 3, true), k[3]) << k[0];
    }
}

TEST(RbasicScreenGraphics, ScrollingMovesRowsOfPixels)
{
    Console t;
    rbs_screen(&t.c, 13, -1, -1);
    fill(t, 2);
    t.locate(1, 1);
    t.item("Z");
    t.locate(25, 1);
    t.item("Y").end().end();
    EXPECT_EQ(rbs_csrlin(&t.c), 24);
    /* Rows 1 and 2 scrolled away, rows 23 and 24 blank across the whole width, row 25 kept. */
    for(int y = 0; y < 176; y++) EXPECT_EQ(point(t, 0, y), 2) << y;
    for(int y = 176; y < 192; y++)
        for(int x = 0; x < 320; x += 37) EXPECT_EQ(point(t, x, y), 0);
    EXPECT_TRUE(cell_is(t, 25, 1, 'Y', 15));
    EXPECT_EQ(point(t, 8, 195), 2);
    /* Within VIEW PRINT's rows. */
    fill(t, 2);
    rbs_view_print(&t.c, true, 5, 10);
    t.locate(10, 1);
    t.line("X").item("Y");
    EXPECT_EQ(rbs_csrlin(&t.c), 10);
    EXPECT_EQ(rbs_pos(&t.c), 2);
    EXPECT_TRUE(cell_is(t, 9, 1, 'X', 15));
    EXPECT_TRUE(cell_is(t, 10, 1, 'Y', 15));
    EXPECT_EQ(point(t, 100, 76), 0);
    EXPECT_EQ(point(t, 100, 68), 2);
    EXPECT_EQ(point(t, 100, 84), 2);
}

TEST(RbasicScreenGraphics, ClsInTheGraphicsModes)
{
    Console t;
    rbs_screen(&t.c, 13, -1, -1);
    /* CLS 2: the view's rows, 1 to 24, and the cursor to the view's top. */
    fill(t, 2);
    rbs_cls(&t.c, 2);
    EXPECT_EQ(point(t, 4, 188), 0);
    EXPECT_EQ(point(t, 4, 196), 2);
    EXPECT_EQ(rbs_csrlin(&t.c), 1);
    /* CLS 1 without a VIEW: everything, the cursor home. */
    fill(t, 2);
    t.locate(5, 5);
    rbs_cls(&t.c, 1);
    EXPECT_EQ(point(t, 4, 196), 0);
    EXPECT_EQ(rbs_csrlin(&t.c), 1);
    EXPECT_EQ(rbs_pos(&t.c), 1);
    /* CLS with a VIEW: the viewport alone, the text cursor where it was, the graphics cursor in the viewport's
     * middle. */
    fill(t, 2);
    rbg_view(&t.g, true, false, 16, 16, 160, 100, false, 0, false, 0);
    t.locate(5, 5);
    rbs_cls(&t.c, -1);
    EXPECT_EQ(point(t, 20, 20), 0);
    EXPECT_EQ(point(t, 4, 4), 2);
    EXPECT_EQ(point(t, 170, 20), 2);
    EXPECT_EQ(rbs_csrlin(&t.c), 5);
    EXPECT_EQ(rbs_pos(&t.c), 5);
    double x, y;
    rbg_point_cursor(&t.g, 0, &x);
    rbg_point_cursor(&t.g, 1, &y);
    EXPECT_EQ(x, 72);
    EXPECT_EQ(y, 42);
    /* CLS 2 with VIEW PRINT 5 TO 10: those rows, across the whole width. */
    rbg_view(&t.g, false, false, 0, 0, 0, 0, false, 0, false, 0);
    fill(t, 2);
    rbg_view(&t.g, true, false, 16, 16, 160, 100, false, 0, false, 0);
    rbs_view_print(&t.c, true, 5, 10);
    rbs_cls(&t.c, 2);
    EXPECT_EQ(point(t, 4, 36), 0);
    EXPECT_EQ(point(t, 300, 76), 0);
    EXPECT_EQ(point(t, 300, 28), 2);
    EXPECT_EQ(point(t, 300, 84), 2);
    EXPECT_EQ(rbs_csrlin(&t.c), 5);
    /* CLS with VIEW PRINT and no VIEW, and CLS 0: everything, the cursor to the view's top. */
    rbg_view(&t.g, false, false, 0, 0, 0, 0, false, 0, false, 0);
    fill(t, 2);
    rbs_cls(&t.c, -1);
    EXPECT_EQ(point(t, 300, 196), 0);
    EXPECT_EQ(rbs_csrlin(&t.c), 5);
    fill(t, 2);
    rbs_cls(&t.c, 0);
    EXPECT_EQ(point(t, 300, 196), 0);
    EXPECT_EQ(point(t, 0, 0), 0);
}

TEST(RbasicScreenGraphics, KeyLineIsDrawnInTheForeground)
{
    Console t;
    rbs_screen(&t.c, 13, -1, -1);
    fill(t, 2);
    t.key(1, "ab");
    rbs_key_line(&t.c, true);
    EXPECT_TRUE(cell_is(t, 25, 1, '1', 15));
    EXPECT_TRUE(cell_is(t, 25, 2, 'a', 15));
    EXPECT_TRUE(cell_is(t, 25, 3, 'b', 15));
    EXPECT_TRUE(cell_is(t, 25, 4, ' ', 15));
    EXPECT_EQ(t.scr(25, 1), '1');
    EXPECT_EQ(t.scr(25, 1, true), 15);
    EXPECT_EQ(t.scr(25, 4), 32);
    EXPECT_EQ(t.scr(25, 4, true), 0);
    rbs_color(&t.c, true, 5, false, 0, false, 0);
    rbs_key_line(&t.c, false);
    rbs_key_line(&t.c, true);
    EXPECT_TRUE(cell_is(t, 25, 1, '1', 5));
    EXPECT_TRUE(cell_is(t, 25, 2, 'a', 5));
    rbs_key_line(&t.c, false);
    for(int x = 0; x < 320; x += 7) EXPECT_EQ(point(t, x, 196), 0);
}

TEST(RbasicScreenGraphics, StatementsTheGraphicsModesTake)
{
    Console t;
    rbs_screen(&t.c, 13, -1, -1);
    EXPECT_EQ(rbs_locate(&t.c, false, 0, false, 0, true, 1, false, 0, false, 0), 0);
    EXPECT_EQ(rbs_locate(&t.c, false, 0, false, 0, true, 0, true, 3, true, 4), 0);
    EXPECT_EQ(rbs_color(&t.c, true, 1, true, 2, true, 3), ILLEGAL);
    EXPECT_EQ(rbs_color(&t.c, false, 0, false, 0, false, 0), 0);
    rbs_screen(&t.c, 1, -1, -1);
    EXPECT_EQ(rbs_color(&t.c, false, 0, false, 0, true, 1), 0);
    rbs_screen(&t.c, 12, -1, -1);
    EXPECT_EQ(rbs_color(&t.c, true, 1, true, 2, false, 0), ILLEGAL);
    /* A mode's pages: the cursor is each page's. */
    rbs_screen(&t.c, 7, -1, -1);
    t.locate(5, 5);
    rbs_screen(&t.c, 7, 1, 0);
    EXPECT_EQ(rbs_csrlin(&t.c), 1);
    t.item("Q");
    EXPECT_EQ(t.scr(1, 1), 'Q');
    rbs_screen(&t.c, 7, 0, 0);
    EXPECT_EQ(rbs_csrlin(&t.c), 5);
    EXPECT_EQ(t.scr(1, 1), 32);
    EXPECT_EQ(rbs_pcopy(&t.c, 1, 0), 0);
    EXPECT_EQ(t.scr(1, 1), 'Q');
    EXPECT_EQ(rbs_screen(&t.c, 7, 8, 0), ILLEGAL);
    EXPECT_EQ(rbs_screen(&t.c, 14, -1, -1), ILLEGAL);
}