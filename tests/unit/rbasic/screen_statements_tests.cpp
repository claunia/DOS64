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
 * @file screen_statements_tests.cpp
 * @brief The console's statements in SCREEN 0: what they take and refuse, the pages, and the function keys' line.
 *
 * Every expected value was measured on QBasic 1.1 by qbasic/SCREEN1.BAS, SCREEN2.BAS and SCREEN4.BAS.
 */

#include <gtest/gtest.h>

#include "screen_helpers.h"

namespace
{
constexpr int ILLEGAL = RB_ERR_ILLEGAL_FUNCTION_CALL;

int locate_all(Console &t, bool hr, long r, bool hc, long c, bool hv, long v, bool hs, long s, bool he, long e)
{ return rbs_locate(&t.c, hr, r, hc, c, hv, v, hs, s, he, e); }
}  // namespace

TEST(RbasicScreen, LocateTakesWhatQBasicTakes)
{
    Console t;
    EXPECT_EQ(locate_all(t, true, 0, false, 0, false, 0, false, 0, false, 0), ILLEGAL);
    EXPECT_EQ(locate_all(t, true, 26, false, 0, false, 0, false, 0, false, 0), ILLEGAL);
    EXPECT_EQ(locate_all(t, false, 0, true, 0, false, 0, false, 0, false, 0), ILLEGAL);
    EXPECT_EQ(locate_all(t, false, 0, true, 81, false, 0, false, 0, false, 0), ILLEGAL);
    EXPECT_EQ(locate_all(t, false, 0, false, 0, true, 2, false, 0, false, 0), ILLEGAL);
    EXPECT_EQ(locate_all(t, false, 0, false, 0, true, -1, false, 0, false, 0), ILLEGAL);
    EXPECT_EQ(locate_all(t, false, 0, false, 0, false, 0, true, 32, false, 0), ILLEGAL);
    EXPECT_EQ(locate_all(t, false, 0, false, 0, false, 0, true, 31, false, 0), 0);
    EXPECT_EQ(locate_all(t, false, 0, false, 0, false, 0, true, 31, true, 31), 0);
    EXPECT_EQ(locate_all(t, false, 0, false, 0, false, 0, true, 0, true, 32), ILLEGAL);
    EXPECT_EQ(locate_all(t, false, 0, false, 0, false, 0, true, -1, false, 0), ILLEGAL);
    EXPECT_EQ(locate_all(t, true, 3, true, 4, true, 1, true, 6, true, 7), 0);
    EXPECT_EQ(rbs_csrlin(&t.c), 3);
    EXPECT_EQ(rbs_pos(&t.c), 4);
    EXPECT_TRUE(t.c.cursor_visible);
    EXPECT_EQ(t.c.cursor_start, 6);
    EXPECT_EQ(t.c.cursor_stop, 7);
    EXPECT_EQ(locate_all(t, true, 5, false, 0, false, 0, false, 0, false, 0), 0);
    EXPECT_EQ(rbs_pos(&t.c), 4);
    EXPECT_EQ(locate_all(t, false, 0, true, 9, false, 0, false, 0, false, 0), 0);
    EXPECT_EQ(rbs_csrlin(&t.c), 5);
    EXPECT_EQ(locate_all(t, false, 0, false, 0, false, 0, false, 0, false, 0), 0);
    EXPECT_EQ(rbs_csrlin(&t.c), 5);
    EXPECT_EQ(rbs_pos(&t.c), 9);
    /* The last row, outside VIEW PRINT 1 TO 24, but only while the function keys' line is off. */
    EXPECT_EQ(t.locate(25, 80), 0);
    rbs_key_line(&t.c, true);
    EXPECT_EQ(t.locate(25, 1), ILLEGAL);
    EXPECT_EQ(t.locate(24, 1), 0);
    rbs_key_line(&t.c, false);
    EXPECT_EQ(t.locate(25, 1), 0);
    /* Within VIEW PRINT's rows. */
    rbs_view_print(&t.c, true, 5, 10);
    EXPECT_EQ(rbs_csrlin(&t.c), 5);
    EXPECT_EQ(t.locate(4, 1), ILLEGAL);
    EXPECT_EQ(t.locate(11, 1), ILLEGAL);
    EXPECT_EQ(t.locate(10, 1), 0);
    EXPECT_EQ(t.locate(1, 1), ILLEGAL);
    EXPECT_EQ(rbs_csrlin(&t.c), 10);
}

TEST(RbasicScreen, ViewPrintTakesRowsOfTheScreen)
{
    Console t;
    EXPECT_EQ(rbs_view_print(&t.c, true, 0, 5), ILLEGAL);
    EXPECT_EQ(rbs_view_print(&t.c, true, 5, 26), ILLEGAL);
    EXPECT_EQ(rbs_view_print(&t.c, true, 6, 5), ILLEGAL);
    EXPECT_EQ(rbs_view_print(&t.c, true, 5, 5), 0);
    EXPECT_EQ(rbs_view_print(&t.c, true, 1, 25), 0);
    EXPECT_EQ(rbs_view_print(&t.c, true, 25, 25), 0);
    EXPECT_EQ(rbs_view_print(&t.c, false, 0, 0), 0);
    EXPECT_EQ(t.c.view_top, 1);
    EXPECT_EQ(t.c.view_bottom, 25);
}

TEST(RbasicScreen, ScreenFunctionReadsCharactersAndAttributes)
{
    Console t;
    t.color(14, 1);
    t.item("Q");
    t.color(7, 0);
    EXPECT_EQ(t.scr(1, 1), 81);
    EXPECT_EQ(t.scr(1, 1, true), 30);
    int v;
    EXPECT_EQ(rbs_screen_fn(&t.c, 1, 1, true, 0, &v), 0);
    EXPECT_EQ(v, 81);
    EXPECT_EQ(rbs_screen_fn(&t.c, 1, 1, true, 5, &v), 0);
    EXPECT_EQ(v, 30);
    EXPECT_EQ(rbs_screen_fn(&t.c, 1, 1, true, -1, &v), 0);
    EXPECT_EQ(v, 30);
    EXPECT_EQ(t.scr(2, 2), 32);
    EXPECT_EQ(t.scr(2, 2, true), 7);
    EXPECT_EQ(t.scr(25, 80), 32);
    EXPECT_EQ(t.scr(0, 1), -1);
    EXPECT_EQ(t.scr(26, 1), -1);
    EXPECT_EQ(t.scr(1, 0), -1);
    EXPECT_EQ(t.scr(1, 81), -1);
    /* CHR$(0) is kept as 0 in the text memory, and reads as a space; so does a cell POKE made 0. */
    rbs_cls(&t.c, -1);
    t.item(std::string("\0\x08\xFF", 3));
    EXPECT_EQ(t.c.vram[0], 0);
    EXPECT_EQ(t.c.vram[1], 7);
    EXPECT_EQ(t.c.vram[2], 8);
    EXPECT_EQ(t.c.vram[4], 255);
    EXPECT_EQ(t.scr(1, 1), 32);
    EXPECT_EQ(t.scr(1, 2), 8);
    EXPECT_EQ(t.scr(1, 3), 255);
    t.c.vram[1] = 0;
    EXPECT_EQ(t.scr(1, 1, true), 0);
    /* POS's argument is not looked at. */
    t.locate(25, 80);
    EXPECT_EQ(rbs_pos(&t.c), 80);
}

TEST(RbasicScreen, ColorInScreen0)
{
    Console t;
    for(int f = 0; f <= 33; f++)
    {
        int err = rbs_color(&t.c, true, f, false, 0, false, 0);
        EXPECT_EQ(err, f <= 31 ? 0 : ILLEGAL) << f;
        if(f <= 31) EXPECT_EQ(t.c.attribute, f < 16 ? f : 128 + f - 16) << f;
    }
    t.color(7, 0);
    for(int b = 0; b <= 17; b++)
    {
        int err = rbs_color(&t.c, true, 7, true, b, false, 0);
        EXPECT_EQ(err, b <= 15 ? 0 : ILLEGAL) << b;
        if(b <= 15) EXPECT_EQ(t.c.attribute, 16 * (b & 7) + 7) << b;
    }
    t.color(7, 0);
    for(int b = 0; b <= 17; b++) EXPECT_EQ(rbs_color(&t.c, false, 0, false, 0, true, b), b <= 15 ? 0 : ILLEGAL) << b;
    EXPECT_EQ(rbs_color(&t.c, true, -1, false, 0, false, 0), ILLEGAL);
    EXPECT_EQ(rbs_color(&t.c, false, 0, true, -1, false, 0), ILLEGAL);
    EXPECT_EQ(rbs_color(&t.c, false, 0, false, 0, false, 0), ILLEGAL);
    t.color(4, 2);
    EXPECT_EQ(rbs_color(&t.c, false, 0, true, 3, false, 0), 0);
    EXPECT_EQ(t.c.attribute, 0x34);
    EXPECT_EQ(rbs_color(&t.c, true, 5, false, 0, false, 0), 0);
    EXPECT_EQ(t.c.attribute, 0x35);
}

TEST(RbasicScreen, ClsAndWidthRefuseWhatQBasicRefuses)
{
    Console t;
    EXPECT_EQ(rbs_cls(&t.c, 3), ILLEGAL);
    EXPECT_EQ(rbs_cls(&t.c, -2), ILLEGAL);
    EXPECT_EQ(rbs_cls(&t.c, 32767), ILLEGAL);
    EXPECT_EQ(rbs_width(&t.c, 60, -1), ILLEGAL);
    EXPECT_EQ(rbs_width(&t.c, 80, 30), ILLEGAL);
    EXPECT_EQ(rbs_width(&t.c, 80, 24), ILLEGAL);
    EXPECT_EQ(rbs_width(&t.c, 0, -1), ILLEGAL);
    EXPECT_EQ(rbs_width(&t.c, 255, -1), ILLEGAL);
    EXPECT_EQ(rbs_width(&t.c, 256, -1), ILLEGAL);
    EXPECT_EQ(rbs_width(&t.c, -1, 25), 0);
    EXPECT_EQ(rbs_width(&t.c, 40, 50), 0);
    EXPECT_EQ(t.c.cols, 40);
    EXPECT_EQ(t.c.rows, 50);
    /* WIDTH 40 keeps the rows. */
    rbs_width(&t.c, 80, 50);
    rbs_width(&t.c, 40, -1);
    EXPECT_EQ(t.c.rows, 50);
    rbs_width(&t.c, 80, 43);
    rbs_width(&t.c, 40, -1);
    EXPECT_EQ(t.c.rows, 43);
}

TEST(RbasicScreen, TextPagesHaveTheirOwnCursors)
{
    Console   t;
    const int sizes[][3] = {
        {80, 25, 8},
        {40, 25, 8},
        {80, 43, 4},
        {80, 50, 4},
    };
    for(const auto &s : sizes)
    {
        rbs_width(&t.c, s[0], s[1]);
        int pages = 0;
        for(int p = 0; p <= 9; p++)
            if(rbs_screen(&t.c, 0, p, 0) == 0) pages = p + 1;
        rbs_screen(&t.c, 0, 0, 0);
        EXPECT_EQ(pages, s[2]) << s[0] << "x" << s[1];
    }
    rbs_width(&t.c, 80, 25);
    rbs_cls(&t.c, -1);
    t.locate(5, 5);
    t.item("P0");
    rbs_screen(&t.c, 0, 1, 0);
    EXPECT_EQ(rbs_csrlin(&t.c), 1);
    EXPECT_EQ(rbs_pos(&t.c), 1);
    EXPECT_EQ(t.scr(5, 5), 32);
    t.locate(7, 7);
    t.item("P1");
    rbs_screen(&t.c, 0, 0, 0);
    EXPECT_EQ(rbs_csrlin(&t.c), 5);
    EXPECT_EQ(rbs_pos(&t.c), 7);
    EXPECT_EQ(t.scr(5, 5), 80);
    EXPECT_EQ(t.scr(7, 7), 32);
    rbs_screen(&t.c, 0, 1, 1);
    EXPECT_EQ(rbs_csrlin(&t.c), 7);
    EXPECT_EQ(rbs_pos(&t.c), 9);
    EXPECT_EQ(t.scr(7, 7), 80);
    EXPECT_EQ(rbs_pcopy(&t.c, 1, 0), 0);
    rbs_screen(&t.c, 0, 0, 0);
    EXPECT_EQ(t.scr(7, 7), 80);
    EXPECT_EQ(t.scr(5, 5), 32);
    EXPECT_EQ(rbs_csrlin(&t.c), 5);
    EXPECT_EQ(rbs_pos(&t.c), 7);
    EXPECT_EQ(rbs_pcopy(&t.c, 0, 8), ILLEGAL);
    rbs_screen(&t.c, 0, 2, -1);
    EXPECT_EQ(rbs_csrlin(&t.c), 1);
    EXPECT_EQ(rbs_pos(&t.c), 1);
}

TEST(RbasicScreen, ScreenModesCarryTheirTextSize)
{
    Console t;
    rbs_width(&t.c, 40, -1);
    rbs_screen(&t.c, 13, -1, -1);
    rbs_screen(&t.c, 0, -1, -1);
    EXPECT_EQ(t.c.cols, 40);
    rbs_screen(&t.c, 12, -1, -1);
    rbs_screen(&t.c, 0, -1, -1);
    EXPECT_EQ(t.c.cols, 80);
    rbs_width(&t.c, 80, 43);
    rbs_screen(&t.c, 9, -1, -1);
    EXPECT_EQ(t.c.rows, 43);
    rbs_screen(&t.c, 0, -1, -1);
    EXPECT_EQ(t.c.rows, 43);
    rbs_width(&t.c, 80, 50);
    rbs_screen(&t.c, 12, -1, -1);
    EXPECT_EQ(t.c.rows, 30);
    rbs_screen(&t.c, 0, -1, -1);
    EXPECT_EQ(t.c.rows, 25);
    rbs_screen(&t.c, 11, -1, -1);
    rbs_width(&t.c, -1, 60);
    rbs_screen(&t.c, 13, -1, -1);
    rbs_screen(&t.c, 12, -1, -1);
    EXPECT_EQ(t.c.rows, 30);
    rbs_screen(&t.c, 11, -1, -1);
    rbs_width(&t.c, -1, 60);
    rbs_screen(&t.c, 12, -1, -1);
    EXPECT_EQ(t.c.rows, 60);
    rbs_screen(&t.c, 11, -1, -1);
    EXPECT_EQ(t.c.rows, 60);
    rbs_screen(&t.c, 0, -1, -1);
    rbs_screen(&t.c, 12, -1, -1);
    EXPECT_EQ(t.c.rows, 30);
    rbs_screen(&t.c, 9, -1, -1);
    rbs_width(&t.c, -1, 43);
    rbs_screen(&t.c, 10, -1, -1);
    EXPECT_EQ(t.c.rows, 43);
    rbs_screen(&t.c, 9, -1, -1);
    EXPECT_EQ(t.c.rows, 43);
}

TEST(RbasicScreen, WidthInTheGraphicsModes)
{
    /* Each mode's answer to WIDTH 40, WIDTH 80, WIDTH , 25, , 30, , 43, , 50, , 60 and 80, 60: the error, then the
     * mode and the text size it left, as QBasic's BIOS mode and LOCATE's limits showed them. */
    struct Case
    {
        int mode;
        int result[8][4];
    };

    const Case cases[] = {
        { 1,
         {{0, 1, 40, 25},
         {0, 2, 80, 25},
         {0, 1, 40, 25},
         {ILLEGAL, 1, 40, 25},
         {0, 0, 40, 43},
         {0, 0, 40, 50},
         {ILLEGAL, 1, 40, 25},
         {ILLEGAL, 1, 40, 25}} },
        { 2,
         {{0, 1, 40, 25},
         {0, 2, 80, 25},
         {0, 2, 80, 25},
         {ILLEGAL, 2, 80, 25},
         {0, 0, 80, 43},
         {0, 0, 80, 50},
         {ILLEGAL, 2, 80, 25},
         {ILLEGAL, 2, 80, 25}} },
        { 7,
         {{0, 7, 40, 25},
         {0, 8, 80, 25},
         {0, 7, 40, 25},
         {ILLEGAL, 7, 40, 25},
         {0, 0, 40, 43},
         {0, 0, 40, 50},
         {ILLEGAL, 7, 40, 25},
         {ILLEGAL, 7, 40, 25}} },
        { 8,
         {{0, 7, 40, 25},
         {0, 8, 80, 25},
         {0, 8, 80, 25},
         {ILLEGAL, 8, 80, 25},
         {0, 0, 80, 43},
         {0, 0, 80, 50},
         {ILLEGAL, 8, 80, 25},
         {ILLEGAL, 8, 80, 25}} },
        { 9,
         {{0, 7, 40, 25},
         {0, 9, 80, 25},
         {0, 9, 80, 25},
         {ILLEGAL, 9, 80, 25},
         {0, 9, 80, 43},
         {0, 0, 80, 50},
         {ILLEGAL, 9, 80, 25},
         {ILLEGAL, 9, 80, 25}} },
        {10,
         {{0, 10, 80, 25},
         {0, 10, 80, 25},
         {0, 10, 80, 25},
         {ILLEGAL, 10, 80, 25},
         {0, 10, 80, 43},
         {0, 0, 80, 50},
         {ILLEGAL, 10, 80, 25},
         {ILLEGAL, 10, 80, 25}}},
        {11,
         {{ILLEGAL, 11, 80, 30},
         {0, 11, 80, 30},
         {0, 0, 80, 25},
         {0, 11, 80, 30},
         {0, 0, 80, 43},
         {0, 0, 80, 50},
         {0, 11, 80, 60},
         {0, 11, 80, 60}}      },
        {12,
         {{ILLEGAL, 12, 80, 30},
         {0, 12, 80, 30},
         {0, 0, 80, 25},
         {0, 12, 80, 30},
         {0, 0, 80, 43},
         {0, 0, 80, 50},
         {0, 12, 80, 60},
         {0, 12, 80, 60}}      },
        {13,
         {{0, 13, 40, 25},
         {0, 0, 80, 25},
         {0, 13, 40, 25},
         {ILLEGAL, 13, 40, 25},
         {0, 0, 40, 43},
         {0, 0, 40, 50},
         {ILLEGAL, 13, 40, 25},
         {ILLEGAL, 13, 40, 25}}},
    };
    const long widths[8][2] = {
        {40, -1},
        {80, -1},
        {-1, 25},
        {-1, 30},
        {-1, 43},
        {-1, 50},
        {-1, 60},
        {80, 60}
    };
    for(const Case &k : cases)
        for(int w = 0; w < 8; w++)
        {
            Console t;
            rbs_screen(&t.c, k.mode, -1, -1);
            SCOPED_TRACE("SCREEN " + std::to_string(k.mode) + " WIDTH " + std::to_string(widths[w][0]) + ", " +
                         std::to_string(widths[w][1]));
            EXPECT_EQ(rbs_width(&t.c, widths[w][0], widths[w][1]), k.result[w][0]);
            EXPECT_EQ(t.c.mode, k.result[w][1]);
            EXPECT_EQ(t.c.cols, k.result[w][2]);
            EXPECT_EQ(t.c.rows, k.result[w][3]);
        }
}

TEST(RbasicScreen, KeyTakesFunctionKeysAndTrappedKeys)
{
    Console t;
    EXPECT_EQ(t.key(13, "x"), ILLEGAL);
    EXPECT_EQ(t.key(0, "x"), ILLEGAL);
    EXPECT_EQ(t.key(15, "x"), ILLEGAL);
    EXPECT_EQ(t.key(11, "x"), ILLEGAL);
    EXPECT_EQ(t.key(12, "abc"), ILLEGAL);
    const std::string def("\0\x10", 2);
    EXPECT_EQ(t.key(15, def), 0);
    EXPECT_EQ(t.key(25, def), 0);
    EXPECT_EQ(t.key(26, def), 0);
    EXPECT_EQ(t.key(14, def), ILLEGAL);
    EXPECT_EQ(t.key(15, def + "x"), ILLEGAL);
    for(int k = 27; k <= 33; k++)
        if(k != 30 && k != 31) EXPECT_EQ(t.key(k, def), ILLEGAL) << k;
    EXPECT_EQ(t.key(30, "eleven"), 0);
    EXPECT_EQ(t.key(31, "twelve"), 0);
    EXPECT_EQ(t.key(30, ""), 0);
    EXPECT_EQ(t.key(1, ""), 0);
    EXPECT_TRUE(t.c.key_trap_set[0]);
    EXPECT_EQ(t.c.key_trap[0][1], 0x10);
}

TEST(RbasicScreen, KeyLineColours)
{
    /* COLOR foreground, background; then the attributes of the line's first ten cells, the key's number, its text
     * "ab" and the rest of its field, and the next key's number and space. */
    const int cases[][4] = {
        { 7, 0, 0x07, 0x70},
        {14, 1, 0x1E, 0x07},
        { 2, 4, 0x42, 0x07},
        { 0, 7, 0x70, 0x07},
        {15, 0, 0x0F, 0x70},
        { 7, 1, 0x17, 0x07},
        { 1, 0, 0x01, 0x70},
        {23, 0, 0x87, 0x70},
        { 7, 8, 0x07, 0x07},
        {31, 6, 0xEF, 0x07},
        { 8, 3, 0x38, 0x07},
    };
    const int chars[10] = {49, 97, 98, 32, 32, 32, 32, 32, 50, 32};
    for(const auto &k : cases)
    {
        Console t;
        t.color(k[0], k[1]);
        t.key(1, "ab");
        rbs_key_line(&t.c, true);
        for(int col = 1; col <= 10; col++)
        {
            EXPECT_EQ(t.scr(25, col), chars[col - 1]);
            EXPECT_EQ(t.scr(25, col, true), col >= 2 && col <= 7 ? k[3] : k[2]) << k[0] << "," << k[1] << " " << col;
        }
        rbs_key_line(&t.c, false);
        for(int col = 1; col <= 3; col++)
        {
            EXPECT_EQ(t.scr(25, col), 32);
            EXPECT_EQ(t.scr(25, col, true), k[2]);
        }
    }
}

TEST(RbasicScreen, KeyLineAndKeyListShowControlCharacters)
{
    /* KEY 1, CHR$(n) + "z": the line's second cell; then KEY LIST's first row, its first eight cells. */
    struct Case
    { int c, line, list[8]; };

    const Case cases[] = {
        {  0,  32,   {70, 49, 32, 32, 32, 32, 32, 32}},
        {  1,   1,   {70, 49, 32, 32, 1, 122, 32, 32}},
        {  2,   2,   {70, 49, 32, 32, 2, 122, 32, 32}},
        {  3,   3,   {70, 49, 32, 32, 3, 122, 32, 32}},
        {  4,   4,   {70, 49, 32, 32, 4, 122, 32, 32}},
        {  5,   5,   {70, 49, 32, 32, 5, 122, 32, 32}},
        {  6,   6,   {70, 49, 32, 32, 6, 122, 32, 32}},
        {  7,  14,  {70, 49, 32, 32, 122, 32, 32, 32}},
        {  8, 254,   {70, 49, 32, 32, 8, 122, 32, 32}},
        {  9,  26,   {70, 49, 32, 32, 32, 32, 32, 32}},
        { 10,  60,   {70, 49, 32, 32, 32, 32, 32, 32}},
        { 11, 127,  {122, 49, 32, 32, 32, 32, 32, 32}},
        { 12,  22,  {122, 32, 32, 32, 32, 32, 32, 32}},
        { 13,  27,  {70, 49, 32, 32, 32, 122, 32, 32}},
        { 14,  14,  {70, 49, 32, 32, 14, 122, 32, 32}},
        { 15,  15,  {70, 49, 32, 32, 15, 122, 32, 32}},
        { 16,  16,  {70, 49, 32, 32, 16, 122, 32, 32}},
        { 17,  17,  {70, 49, 32, 32, 17, 122, 32, 32}},
        { 18,  18,  {70, 49, 32, 32, 18, 122, 32, 32}},
        { 19,  19,  {70, 49, 32, 32, 19, 122, 32, 32}},
        { 20,  20,  {70, 49, 32, 32, 20, 122, 32, 32}},
        { 21,  21,  {70, 49, 32, 32, 21, 122, 32, 32}},
        { 22,  22,  {70, 49, 32, 32, 22, 122, 32, 32}},
        { 23,  23,  {70, 49, 32, 32, 23, 122, 32, 32}},
        { 24,  24,  {70, 49, 32, 32, 24, 122, 32, 32}},
        { 25,  25,  {70, 49, 32, 32, 25, 122, 32, 32}},
        { 26,  26,  {70, 49, 32, 32, 26, 122, 32, 32}},
        { 27,  27,  {70, 49, 32, 32, 27, 122, 32, 32}},
        { 28,  16,  {70, 49, 32, 32, 32, 122, 32, 32}},
        { 29,  17,  {70, 49, 32, 122, 32, 32, 32, 32}},
        { 30,  24,  {70, 49, 32, 32, 122, 32, 32, 32}},
        { 31,  25,   {70, 49, 32, 32, 32, 32, 32, 32}},
        {127, 127, {70, 49, 32, 32, 127, 122, 32, 32}},
        {255, 255, {70, 49, 32, 32, 255, 122, 32, 32}},
    };
    for(const Case &k : cases)
    {
        Console t;
        rbs_view_print(&t.c, false, 0, 0);
        t.key(1, std::string(1, (char)k.c) + "z");
        rbs_key_line(&t.c, true);
        EXPECT_EQ(t.scr(25, 2), k.line) << k.c;
        EXPECT_EQ(t.scr(25, 3), 'z') << k.c;
        rbs_key_line(&t.c, false);
        rbs_cls(&t.c, -1);
        rbs_key_list(&t.c);
        for(int col = 1; col <= 8; col++) EXPECT_EQ(t.scr(1, col), k.list[col - 1]) << k.c << " " << col;
    }
    Console t;
    t.key(1, "ABCDEFGHIJKLMNOPQRSTUVWXYZ");
    rbs_key_list(&t.c);
    EXPECT_EQ(t.row(1), "1:F1  ABCDEFGHIJKLMNO");
}