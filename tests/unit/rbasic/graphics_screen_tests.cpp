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
 * @file graphics_screen_tests.cpp
 * @brief The modes as QBasic 1.1 sets them up: pages, palettes, COLOR, PALETTE, PCOPY, SCREEN, VIEW and WINDOW.
 *
 * The values are what qbasic/INFO.BAS and MODES2.BAS found on QBasic, which read the VGA's attribute controller and
 * DAC after each statement: a palette here holds the colour PALETTE took, which the VGA's registers showed.
 */

#include <gtest/gtest.h>

#include "graphics_scene.h"

namespace
{

TEST(RbasicGraphicsScreen, ModesAndPages)
{
    struct
    {
        int mode, width, height, pages, attributes, cx, cy;
    } modes[] = {
        { 1, 320, 200, 1,   4, 160, 100},
        { 2, 640, 200, 1,   2, 320, 100},
        { 7, 320, 200, 8,  16, 160, 100},
        { 8, 640, 200, 4,  16, 320, 100},
        { 9, 640, 350, 2,  16, 320, 175},
        {10, 640, 350, 2,   4, 320, 175},
        {11, 640, 480, 1,   2, 320, 240},
        {12, 640, 480, 1,  16, 320, 240},
        {13, 320, 200, 1, 256, 160, 100}
    };

    for(const auto &m : modes)
    {
        Screen      scr(m.mode);
        rbg_screen *s = &scr.s;
        ASSERT_NE(s->mode, nullptr);
        EXPECT_EQ(s->mode->width, m.width);
        EXPECT_EQ(s->mode->height, m.height);
        EXPECT_EQ(s->mode->pages, m.pages);
        EXPECT_EQ(s->mode->attributes, m.attributes);
        EXPECT_EQ(Cursor(s, 0), m.cx);
        EXPECT_EQ(Cursor(s, 1), m.cy);
        EXPECT_EQ(rbg_screen_set(s, m.mode, m.pages - 1, 0), 0) << m.mode;
        EXPECT_EQ(rbg_screen_set(s, m.mode, m.pages, 0), 5) << m.mode;
        EXPECT_EQ(rbg_screen_set(s, m.mode, 0, m.pages), 5) << m.mode;
        EXPECT_EQ(rbg_pcopy(s, 0, m.pages - 1), 0);
        EXPECT_EQ(rbg_pcopy(s, 0, m.pages), 5);
    }
    EXPECT_EQ(rbg_mode_info(3), nullptr);
    rbg_screen s;
    rbg_init(&s);
    EXPECT_EQ(rbg_pset(&s, At(0, 0), false, 0, false), 5);
    EXPECT_EQ(rbg_screen_set(&s, 5, -1, -1), 5);
    rbg_free(&s);
}

TEST(RbasicGraphicsScreen, DefaultPalettes)
{
    struct
    {
        int     mode;
        int32_t colors[16];
    } defaults[] = {
        { 1,                               {0, 11, 13, 15}            },
        { 2,                                                   {0, 15}},
        { 7,    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}},
        { 9, {0, 1, 2, 3, 4, 5, 20, 7, 56, 57, 58, 59, 60, 61, 62, 63}},
        {10,                                              {0, 4, 6, 8}},
        {11,                                             {0, 0x3F3F3F}},
        {12,
         {0x000000, 0x2A0000, 0x002A00, 0x2A2A00, 0x00002A, 0x2A002A, 0x00152A, 0x2A2A2A, 0x151515, 0x3F1515, 0x153F15,
         0x3F3F15, 0x15153F, 0x3F153F, 0x153F3F, 0x3F3F3F}            },
    };

    for(const auto &d : defaults)
    {
        Screen scr(d.mode);
        for(int i = 0; i < scr.s.mode->attributes && i < 16; i++)
            EXPECT_EQ(scr.s.palette[i], d.colors[i]) << "SCREEN " << d.mode << ", attribute " << i;
    }
    Screen v(13);
    EXPECT_EQ(v.s.palette[16], 0x000000);
    EXPECT_EQ(v.s.palette[17], 0x050505);
    EXPECT_EQ(v.s.palette[32], 0x3F0000);
    EXPECT_EQ(v.s.palette[255], 0x000000);
    EXPECT_EQ(rbg_rgb(&v.s, 15, false), 0xFFFFFFu);
    EXPECT_EQ(rbg_rgb(&v.s, 6, false), 0xAA5500u);
    EXPECT_EQ(rbg_rgb(&v.s, 1, false), 0x0000AAu);
}

TEST(RbasicGraphicsScreen, ColoursShown)
{
    Screen one(1);
    EXPECT_EQ(rbg_rgb(&one.s, 1, false), 0x55FFFFu);
    EXPECT_EQ(rbg_rgb(&one.s, 3, false), 0xFFFFFFu);
    Screen nine(9);
    EXPECT_EQ(rbg_rgb(&nine.s, 6, false), 0xAA5500u);
    EXPECT_EQ(rbg_rgb(&nine.s, 9, false), 0x5555FFu);
    EXPECT_EQ(rbg_palette(&nine.s, 1, 36), 0);
    EXPECT_EQ(rbg_rgb(&nine.s, 1, false), 0xFF0000u);
    Screen ten(10);
    EXPECT_EQ(rbg_rgb(&ten.s, 1, false), 0xAAAAAAu);
    EXPECT_EQ(rbg_rgb(&ten.s, 2, false), 0xFFFFFFu);
    EXPECT_EQ(rbg_rgb(&ten.s, 2, true), 0x000000u);
    EXPECT_EQ(rbg_rgb(&ten.s, 3, true), 0xFFFFFFu);
    Screen twelve(12);
    EXPECT_EQ(rbg_palette(&twelve.s, 4, 65536L * 10 + 256 * 20 + 30), 0);
    EXPECT_EQ(rbg_rgb(&twelve.s, 4, false),
              (uint32_t)(((30 * 255 + 31) / 63) << 16 | ((20 * 255 + 31) / 63) << 8 | ((10 * 255 + 31) / 63)));
}

TEST(RbasicGraphicsScreen, PaletteAndColorTakeWhatQBasicTakes)
{
    /* PALETTE 1,2: 3,5: 2,63: 3,64: 4,(10,20,30): 5,-1: 16,1: 6,65536*64, and COLOR 1,2: 3: 9,1: 1,0: 2,9: 300:
     * 15: 16: ,5 in each mode, as INFO.BAS ran them. */
    struct
    {
        int mode;
        int palette[8];
        int color[9];
    } modes[] = {
        { 1, {0, 0, 5, 5, 5, 0, 5, 5}, {0, 0, 0, 0, 0, 5, 0, 0, 0}},
        { 2, {0, 5, 5, 5, 5, 0, 5, 5}, {5, 5, 5, 5, 5, 5, 5, 5, 5}},
        { 7, {0, 0, 5, 5, 5, 0, 5, 5}, {0, 0, 0, 0, 0, 5, 0, 5, 0}},
        { 8, {0, 0, 5, 5, 5, 0, 5, 5}, {0, 0, 0, 0, 0, 5, 0, 5, 0}},
        { 9, {0, 0, 0, 5, 5, 0, 5, 5}, {0, 0, 0, 0, 0, 5, 0, 5, 0}},
        {10, {0, 0, 5, 5, 5, 0, 5, 5}, {0, 0, 5, 0, 5, 5, 5, 5, 0}},
        {11, {0, 5, 5, 5, 5, 0, 5, 5}, {5, 5, 5, 5, 5, 5, 5, 5, 5}},
        {12, {0, 0, 0, 5, 0, 0, 5, 5}, {5, 0, 5, 5, 5, 5, 0, 5, 5}},
        {13, {0, 0, 0, 5, 0, 0, 0, 5}, {5, 0, 5, 5, 5, 5, 0, 0, 5}},
    };

    for(const auto &m : modes)
    {
        Screen      scr(m.mode);
        rbg_screen *s       = &scr.s;
        const long  p[8][2] = {
            { 1,                           2},
            { 3,                           5},
            { 2,                          63},
            { 3,                          64},
            { 4, 65536L * 10 + 256 * 20 + 30},
            { 5,                          -1},
            {16,                           1},
            { 6,                 65536L * 64}
        };
        for(int i = 0; i < 8; i++)
            EXPECT_EQ(rbg_palette(s, p[i][0], p[i][1]), m.palette[i]) << "SCREEN " << m.mode << ", PALETTE " << i;
        rbg_palette_reset(s);

        const struct
        {
            bool fg;
            long f;
            bool bg;
            long b;
        } c[9] = {
            { true,   1,  true, 2},
            { true,   3, false, 0},
            { true,   9,  true, 1},
            { true,   1,  true, 0},
            { true,   2,  true, 9},
            { true, 300, false, 0},
            { true,  15, false, 0},
            { true,  16, false, 0},
            {false,   0,  true, 5}
        };

        for(int i = 0; i < 9; i++)
            EXPECT_EQ(rbg_color(s, c[i].fg, c[i].f, c[i].bg, c[i].b), m.color[i])
                << "SCREEN " << m.mode << ", COLOR " << i;
    }
}

TEST(RbasicGraphicsScreen, Screen1ColorAndPalette)
{
    Screen      scr(1);
    rbg_screen *s = &scr.s;
    for(int p = 0; p <= 1; p++)
        for(int b = 0; b <= 17; b++)
        {
            ASSERT_EQ(rbg_color(s, true, b, true, p), 0);
            EXPECT_EQ(s->palette[0], b & 15);
            EXPECT_EQ(s->palette[1], p ? 11 : 10);
            EXPECT_EQ(s->palette[2], p ? 13 : 12);
            EXPECT_EQ(s->palette[3], p ? 15 : 14);
        }
    rbg_color(s, true, 0, true, 1);
    for(int c = 0; c <= 15; c++)
    {
        EXPECT_EQ(rbg_palette(s, 1, c), 0);
        EXPECT_EQ(s->palette[1], c);
    }
    EXPECT_EQ(rbg_palette(s, 1, 16), 5);
    /* A colour PALETTE gave stays through COLOR's change of palette. */
    rbg_palette_reset(s);
    rbg_color(s, false, 0, true, 0), rbg_palette(s, 2, 9), rbg_color(s, false, 0, true, 1);
    EXPECT_EQ(s->palette[1], 11);
    EXPECT_EQ(s->palette[2], 9);
    EXPECT_EQ(s->palette[3], 15);
}

TEST(RbasicGraphicsScreen, PaletteUsing)
{
    int32_t colors[256];
    for(int i = 0; i < 256; i++) colors[i] = i < 16 ? i : 0;
    colors[2] = -1;
    colors[3] = 7;
    Screen seven(7);
    EXPECT_EQ(rbg_palette_using(&seven.s, colors, 256), 0);
    EXPECT_EQ(seven.s.palette[2], 2);
    EXPECT_EQ(seven.s.palette[3], 7);
    EXPECT_EQ(seven.s.palette[8], 8);
    EXPECT_EQ(rbg_palette_using(&seven.s, colors + 250, 6), 5);
    Screen one(1);
    EXPECT_EQ(rbg_palette_using(&one.s, colors + 250, 6), 0);
    for(int i = 0; i < 16; i++) colors[i] = i * 4096 / 4096;
    Screen thirteen(13);
    EXPECT_EQ(rbg_palette_using(&thirteen.s, colors + 250, 6), 5);
    EXPECT_EQ(rbg_palette_using(&thirteen.s, colors, 256), 0);
    EXPECT_EQ(thirteen.s.palette[20], 0);
}

TEST(RbasicGraphicsScreen, ScreenSwitching)
{
    /* The same mode again changes nothing; another clears the pages and resets the rest. */
    Screen      scr(7);
    rbg_screen *s = &scr.s;
    rbg_color(s, true, 2, false, 0);
    rbg_palette(s, 1, 0);
    rbg_view(s, true, false, 10, 20, 50, 60, false, 0, false, 0);
    rbg_window(s, true, false, 0, 0, 10, 10);
    rbg_pset(s, At(7, 9), false, 0, false);
    EXPECT_EQ(rbg_screen_set(s, 7, -1, -1), 0);
    EXPECT_EQ(Cursor(s, 0), 28);
    EXPECT_EQ(Cursor(s, 1), 4);
    EXPECT_EQ(Cursor(s, 2), 7);
    EXPECT_EQ(Cursor(s, 3), 9);
    EXPECT_EQ(s->palette[1], 0);
    EXPECT_EQ(s->foreground, 2);
    rbg_cls(s);
    EXPECT_EQ(Cursor(s, 0), 20);
    EXPECT_EQ(Cursor(s, 2), 5);
    rbg_screen_set(s, 7, 1, 0), rbg_pset(s, At(1, 1), true, 1, false);
    rbg_screen_set(s, 13, -1, -1), rbg_screen_set(s, 7, 1, 0);
    EXPECT_EQ(Point(s, 1, 1), 0);
    EXPECT_EQ(s->foreground, 15);
    EXPECT_EQ(s->palette[1], 1);
    EXPECT_FALSE(s->view_set);
    EXPECT_FALSE(s->window_set);
    /* PCOPY and CLS on pages. */
    rbg_screen_set(s, 7, 0, 0), rbg_pset(s, At(5, 5), true, 3, false);
    rbg_screen_set(s, 7, 2, 0), rbg_pset(s, At(6, 6), true, 4, false);
    rbg_pcopy(s, 2, 5), rbg_screen_set(s, 7, 5, 0);
    EXPECT_EQ(Point(s, 5, 5), 0);
    EXPECT_EQ(Point(s, 6, 6), 4);
    rbg_cls(s), rbg_screen_set(s, 7, 2, 0);
    EXPECT_EQ(Point(s, 6, 6), 4);
}

TEST(RbasicGraphicsScreen, ViewAndWindow)
{
    Screen      scr(13);
    rbg_screen *s = &scr.s;
    Line(s, 0, 0, 60, 60, 4, RBG_BOX_FILLED);
    rbg_view(s, true, false, 10, 10, 20, 20, true, 2, true, 3);
    EXPECT_EQ(Point(s, -1, -1), -1);
    EXPECT_EQ(Point(s, 0, 0), 2);
    rbg_cls(s);
    rbg_view(s, false, false, 0, 0, 0, 0, false, 0, false, 0);
    EXPECT_EQ(Point(s, 5, 5), 4);
    EXPECT_EQ(Point(s, 9, 9), 3);
    EXPECT_EQ(Point(s, 10, 10), 0);
    EXPECT_EQ(Point(s, 21, 21), 3);
    EXPECT_EQ(Point(s, 22, 22), 4);
    rbg_view(s, true, true, 30, 30, 40, 40, false, 0, true, 6);
    EXPECT_EQ(Point(s, 29, 29), -1);
    EXPECT_EQ(Point(s, 30, 30), 4);
    rbg_view(s, true, false, 0, 0, 319, 199, true, 1, true, 2);
    EXPECT_EQ(Point(s, 0, 0), 1);
    EXPECT_EQ(rbg_view(s, true, false, 10, 10, 320, 20, false, 0, false, 0), 5);
    EXPECT_EQ(rbg_view(s, true, false, 20, 20, 10, 10, false, 0, false, 0), 0);
    EXPECT_EQ(Cursor(s, 0), 5);
    EXPECT_EQ(Cursor(s, 1), 5);
    EXPECT_EQ(rbg_window(s, true, false, 1, 1, 1, 5), 5);
    EXPECT_EQ(rbg_window(s, true, false, 5, 5, 1, 1), 0);
    const double pm[][3] = {
        {1, 0,  0},
        {1, 1, 10},
        {5, 0, 10},
        {5, 1,  0}
    };
    for(const auto &p : pm)
    {
        double v;
        EXPECT_EQ(rbg_pmap(s, p[0], (long)p[1], &v), 0);
        EXPECT_EQ(v, p[2]);
    }
}

}  // namespace

TEST(RbasicGraphicsScreen, PaletteUsingChecksEveryColourFirst)
{
    /* qbasic/PALTEXT2.BAS. SCREEN 9: sixteen 5s but a 64 at the eighth: Illegal function call, and the mode's own
     * colours stay. */
    Screen  nine(9);
    int32_t c[256];
    for(int i = 0; i < 16; i++) c[i] = 5;
    c[7] = 64;
    EXPECT_EQ(rbg_palette_using(&nine.s, c, 16), 5);
    EXPECT_EQ(nine.s.palette[0], 0);
    EXPECT_EQ(nine.s.palette[6], 20);

    /* SCREEN 13: &H3F everywhere but &H400000 at 200: DAC entry 0 stays black, 1 blue. */
    Screen thirteen(13);
    for(int i = 0; i < 256; i++) c[i] = 0x3F;
    c[200] = 0x400000;
    EXPECT_EQ(rbg_palette_using(&thirteen.s, c, 256), 5);
    EXPECT_EQ(thirteen.s.palette[0], 0);
    EXPECT_EQ(thirteen.s.palette[1], 0x2A0000);
}