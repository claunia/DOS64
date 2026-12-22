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
 * @file graphics_modes_tests.cpp
 * @brief The scenes of qbasic/MODES.BAS in every graphics mode, compared with what QBasic 1.1 drew.
 *
 * MODES.BAS draws the same scenes in SCREEN 1, 2, 7, 8, 9, 10, 11, 12 and 13, its colours folded into each mode's
 * (FNC), so that each mode's aspect, colours, tiles and GET layout show: lines and their styles, circles and arcs,
 * PAINT with colours and tiles, DRAW, GET and PUT, VIEW and WINDOW.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <map>

#include "graphics_scene.h"

namespace
{

struct ModeCase
{ int mode, colors, width, height; };

const ModeCase mode_cases[] = {
    { 1,   4, 320, 200},
    { 2,   2, 640, 200},
    { 7,  16, 320, 200},
    { 8,  16, 640, 200},
    { 9,  16, 640, 350},
    {10,   4, 640, 350},
    {11,   2, 640, 480},
    {12,  16, 640, 480},
    {13, 256, 320, 200},
};

/** What QBasic drew: each scene's hash, and GET's arrays. */
struct Expected
{
    int         mode;
    uint64_t    lines, style, circle, paint, draw, put, view;
    const char *get7x3, *get9x2, *get1x1;
};

const Expected expected[] = {
#include "graphics_modes_expected.inc"
};

int fnc(int c, int k) { return 1 + (c - 1) % (k - 1); }

int StringVar(void *, const unsigned char ref[3], const char **text, size_t *length)
{
    static const char s[] = "U5R5";
    if(ref[0] != 3) return RBG_ERR_ILLEGAL_FUNCTION_CALL;
    *text   = s;
    *length = 4;
    return RBG_OK;
}

int NumberVar(void *, const unsigned char ref[3], double *value)
{
    if(ref[0] != 2) return RBG_ERR_ILLEGAL_FUNCTION_CALL;
    *value = 7;
    return RBG_OK;
}

/** HEX$ of an INTEGER array's elements, as the program printed them. */
std::string Words(const uint8_t *b, int count)
{
    std::string out;
    char        buf[8];
    for(int i = 0; i < count; i++)
    {
        std::snprintf(buf, sizeof buf, " %X", b[i * 2] | b[i * 2 + 1] << 8);
        out += buf;
    }
    return out;
}

class Modes : public ::testing::TestWithParam<ModeCase>
{
};

TEST_P(Modes, ScenesAreQBasics)
{
    const ModeCase &mc = GetParam();
    const Expected *ex = nullptr;
    for(const Expected &e : expected)
        if(e.mode == mc.mode) ex = &e;
    ASSERT_NE(ex, nullptr);
    Screen      scr(mc.mode);
    rbg_screen *s   = &scr.s;
    int         k   = mc.colors;
    auto        F   = [k](int c) { return fnc(c, k); };
    std::string tag = "modes" + std::to_string(mc.mode) + "_";

    /* Lines. */
    rbg_cls(s);
    Line(s, 0, 0, 7, 3, F(1)), Line(s, 10, 0, 13, 7, F(2)), Line(s, 27, 3, 20, 0, F(3));
    Line(s, 30, 0, 38, 4, F(4)), Line(s, 40, 4, 48, 0, F(5)), Line(s, 50, 7, 53, 0, F(6));
    Line(s, 60, 0, 60, 5, F(7)), Line(s, 70, 2, 64, 2, F(8)), Line(s, 80, 0, 86, 6, F(9));
    Line(s, 100, 0, 90, 5, F(10)), Line(s, 110, 1, 102, 3, F(11)), Line(s, 112, 0, 119, 2, F(12));
    Line(s, 120, 9, 127, 0, F(13)), Line(s, 130, 0, 131, 9, F(14)), Line(s, 140, 5, 140, 5, F(15));
    Line(s, 150, 0, 165, 9, F(1)), Line(s, 170, 9, 185, 1, F(2));
    EXPECT_EQ(TakeDump(s, 0, 0, 186, 9, (tag + "lines").c_str()).Hash(), ex->lines) << "lines";

    /* Styles. */
    rbg_cls(s);
    Line(s, 0, 0, 40, 0, F(15), RBG_LINE, 0xF0F0), Line(s, 0, 2, 40, 2, F(14), RBG_LINE, 0x8421);
    Line(s, 0, 4, 9, 4, F(13), RBG_LINE, 0xFF00), LineTo(s, 20, 4, F(13), RBG_LINE, 0xFF00);
    Line(s, 0, 6, 5, 6, F(12), RBG_LINE, 0xF0F0), Line(s, 0, 7, 5, 7, F(12), RBG_LINE, 0xF0F0);
    Line(s, 40, 6, 30, 6, F(11), RBG_LINE, 0xC000);
    Line(s, 0, 8, 30, 20, F(10), RBG_LINE, 0xCCCC), Line(s, 30, 21, 0, 30, F(9), RBG_LINE, 0xF00F);
    Line(s, 50, 0, 70, 10, F(8), RBG_BOX, 0xF0F0), Line(s, 80, 0, 90, 10, F(7), RBG_BOX_FILLED, 0xAAAA);
    Line(s, 110, 10, 95, 0, F(6), RBG_BOX), Line(s, 120, 0, 130, 10, F(5), RBG_BOX, 0xE000);
    Line(s, 140, 10, 150, 0, F(4), RBG_BOX, 0xE000), Line(s, 160, 3, 160, 3, F(3), RBG_BOX);
    Line(s, 165, 0, 175, 0, F(2), RBG_BOX, 0xAAAA), Line(s, 100, 20, 110, 25, F(1), RBG_LINE, 0);
    EXPECT_EQ(TakeDump(s, 0, 0, 176, 30, (tag + "style").c_str()).Hash(), ex->style) << "style";

    /* Circles. */
    rbg_cls(s);
    Circle(s, 30, 30, 20, F(1)), Ellipse(s, 80, 30, 20, F(2), .5), Ellipse(s, 130, 30, 10, F(3), 2);
    Arc(s, 30, 80, 20, F(4), 0, 1.5708), Arc(s, 80, 80, 20, F(5), -.5, -2);
    Circle(s, 180, 30, 0, F(7)), Circle(s, 180, 60, 1, F(8)), Circle(s, 220, 30, 5, F(9));
    Arc(s, 180, 80, 15, F(10), 3, 1), Ellipse(s, 260, 40, 30, F(11), 1);
    Arc(s, 130, 80, 20, F(12), -6, -1), Ellipse(s, 220, 80, 12, F(13), .1);
    Ellipse(s, 280, 90, 12, F(14), 7);
    EXPECT_EQ(TakeDump(s, 0, 0, 319, 110, (tag + "circle").c_str()).Hash(), ex->circle) << "circle";

    /* PAINT: colours, then tiles. */
    rbg_cls(s);
    Line(s, 10, 10, 60, 40, F(2), RBG_BOX), Paint(s, 20, 20, F(4), F(2));
    Circle(s, 100, 30, 20, F(3)), Paint(s, 100, 30, F(5), F(3));
    Line(s, 130, 5, 130, 40, F(6)), LineTo(s, 170, 40, F(6)), LineTo(s, 170, 5, F(6));
    Line(s, 140, 5, 140, 30, F(6)), LineTo(s, 160, 30, F(6)), LineTo(s, 160, 5, F(6));
    Line(s, 130, 5, 140, 5, F(6)), Line(s, 160, 5, 170, 5, F(6));
    rbg_pset(s, At(150, 20), true, F(9), false), Paint(s, 135, 20, F(7), F(6));
    Line(s, 180, 5, 220, 40, F(1), RBG_BOX), Line(s, 185, 10, 215, 35, F(8), RBG_BOX_FILLED), Paint(s, 182, 7, F(8));
    Line(s, 230, 5, 270, 40, F(1), RBG_BOX), Paint(s, 250, 20, F(1));
    EXPECT_EQ(Cursor(s, 0), 250);
    EXPECT_EQ(Cursor(s, 1), 20);
    std::string t = "\x81\x42\x24\x18";
    Line(s, 10, 50, 60, 90, F(2), RBG_BOX), PaintTile(s, 20, 60, t, F(2));
    std::string u = std::string("\x0F\x33\x55\xAA\xF0\xCC\x01\x80", 8);
    Circle(s, 100, 70, 20, F(3)), PaintTile(s, 100, 70, u, F(3));
    std::string bg(1, '\0');
    Line(s, 130, 50, 170, 90, F(1), RBG_BOX);
    EXPECT_EQ(PaintTile(s, 150, 70, "\x55", F(1), &bg), 0);
    Line(s, 180, 50, 220, 90, F(1), RBG_BOX);
    EXPECT_EQ(PaintTile(s, 200, 70, "\x11\x22\x44", F(1)), 0);
    EXPECT_EQ(TakeDump(s, 0, 0, 271, 91, (tag + "paint").c_str()).Hash(), ex->paint) << "paint";

    /* DRAW. */
    rbg_cls(s);
    rbg_draw_env env = {nullptr, StringVar, NumberVar};
    Draw(s, "BM10,10 C" + Str(F(1)) + " R10 D10 L10 U10");
    Draw(s, "BM30,10 C" + Str(F(2)) + " E5 F5 G5 H5");
    Draw(s, "BM60,20 C" + Str(F(3)) + " NU10 NR10 ND10 NL10 NE5 NF5 NG5 NH5");
    Draw(s, "BM90,20 C" + Str(F(4)) + " A1 U10 A2 R5 A3 U5 A0 U3");
    Draw(s, "BM120,20 C" + Str(F(5)) + " TA45 U10 TA-30 R10 TA0");
    Draw(s, "BM150,20 S8 C" + Str(F(6)) + " U4 R4 S4 U4 S1 R4 S4");
    Draw(s, "BM10,50 C" + Str(F(7)) + " M+10,+5 M-3,8 M40,60");
    Draw(s, "BM60,50 C" + Str(F(8)) + " U10R10D10L10 BM+5,-5 P" + Str(F(9)) + "," + Str(F(8)));
    EXPECT_EQ(Draw(s,
                   "BM90,60 C" + Str(F(10)) + " X" + std::string("\x03\x01\x00", 3) +
                       " D=" + std::string("\x02\x02\x00", 3) + ";",
                   &env),
              0);
    Draw(s, "BM180,20 C" + Str(F(11)) + " U R D L B U");
    Draw(s, "BM200,40 C" + Str(F(12)) + " TA20 U20 TA200 BU20 TA0 ;; r 3");
    Draw(s, "BM230,40 S3 C" + Str(F(13)) + " U5 E3 S5 R3");
    Draw(s, "BM260,40 TA10 S2 C" + Str(F(14)) + " U10 TA0 S4");
    EXPECT_EQ(TakeDump(s, 0, 0, 280, 70, (tag + "draw").c_str()).Hash(), ex->draw) << "draw";

    /* GET and PUT. */
    rbg_cls(s);
    for(int y = 0; y <= 2; y++)
        for(int x = 0; x <= 6; x++) rbg_pset(s, At(x, y), true, F(x + y * 7 + 1), false);
    uint8_t a[6002];
    std::memset(a, 0, sizeof a);
    ASSERT_EQ(rbg_get(s, At(0, 0), At(6, 2), a, sizeof a), 0);
    EXPECT_EQ(Words(a, 21), ex->get7x3) << "GET 7x3";
    std::memset(a, 0, sizeof a);
    ASSERT_EQ(rbg_get(s, At(0, 0), At(8, 1), a, sizeof a), 0);
    EXPECT_EQ(Words(a, 21), ex->get9x2) << "GET 9x2";
    std::memset(a, 0, sizeof a);
    ASSERT_EQ(rbg_get(s, At(2, 1), At(2, 1), a, sizeof a), 0);
    EXPECT_EQ(Words(a, 9), ex->get1x1) << "GET 1x1";
    rbg_get(s, At(0, 0), At(6, 2), a, sizeof a);
    for(int j = 0; j <= 4; j++)
    {
        Line(s, j * 10, 10, j * 10 + 3, 14, F(3), RBG_BOX_FILLED);
        Line(s, j * 10 + 4, 10, j * 10 + 8, 14, F(10), RBG_BOX_FILLED);
    }
    rbg_put(s, At(0, 11), a, sizeof a, RBG_PUT_PSET), rbg_put(s, At(10, 11), a, sizeof a, RBG_PUT_PRESET);
    rbg_put(s, At(20, 11), a, sizeof a, RBG_PUT_AND), rbg_put(s, At(30, 11), a, sizeof a, RBG_PUT_OR);
    rbg_put(s, At(40, 11), a, sizeof a, RBG_PUT_XOR);
    rbg_put(s, At(51, 11), a, sizeof a, RBG_PUT_XOR), rbg_put(s, At(51, 11), a, sizeof a, RBG_PUT_XOR);
    EXPECT_EQ(TakeDump(s, 0, 0, 59, 15, (tag + "put").c_str()).Hash(), ex->put) << "put";
    EXPECT_EQ(rbg_put(s, At(mc.width - 3, 0), a, sizeof a, RBG_PUT_XOR), 5);
    EXPECT_EQ(rbg_put(s, At(0, mc.height - 2), a, sizeof a, RBG_PUT_XOR), 5);
    EXPECT_EQ(rbg_put(s, At(-1, 0), a, sizeof a, RBG_PUT_XOR), 5);
    EXPECT_EQ(rbg_get(s, At(mc.width - 3, 0), At(mc.width, 2), a, sizeof a), 0);
    uint8_t b[4] = {0, 0, 0, 0};
    EXPECT_EQ(rbg_get(s, At(0, 0), At(20, 20), b, sizeof b), 5);
    EXPECT_EQ(rbg_put(s, At(0, 0), b, sizeof b, RBG_PUT_XOR), 5);

    /* VIEW and WINDOW. */
    rbg_cls(s);
    rbg_view(s, true, false, 20, 20, 100, 80, true, F(1), true, F(2));
    EXPECT_EQ(Cursor(s, 0), 40);
    EXPECT_EQ(Cursor(s, 1), 30);
    Line(s, 0, 0, 200, 200, F(3)), Circle(s, 40, 30, 50, F(4));
    rbg_pset(s, At(-5, 5), true, F(5), false), rbg_pset(s, At(5, 5), true, F(5), false);
    EXPECT_EQ(Point(s, 5, 5), F(5));
    EXPECT_EQ(Point(s, -5, 5), -1);
    EXPECT_EQ(Point(s, 100, 5), -1);
    Paint(s, 70, 10, F(6), F(4));
    rbg_view(s, true, true, 120, 20, 200, 80, false, 0, true, F(2));
    Line(s, 0, 0, 300, 200, F(3)), rbg_pset(s, At(125, 25), true, F(5), false);
    EXPECT_EQ(Point(s, 125, 25), F(5));
    EXPECT_EQ(Point(s, 10, 10), -1);
    rbg_view(s, true, false, 220, 20, 300, 80, false, 0, false, 0);
    rbg_window(s, true, false, -1, -1, 1, 1);
    EXPECT_EQ(Cursor(s, 0), 40);
    EXPECT_EQ(Cursor(s, 1), 30);
    EXPECT_FLOAT_EQ((float)Cursor(s, 2), 5.551115e-17f);
    EXPECT_FLOAT_EQ((float)Cursor(s, 3), 1.387779e-17f);
    Line(s, -1, -1, .5, 1, F(7)), Circle(s, 0, 0, .5, F(8)), rbg_pset(s, At(.9, .9), true, F(9), false);
    double       pm;
    const double pms[][3] = {
        { 0, 0,           40},
        {.5, 0,           60},
        { 0, 1,           30},
        {.5, 1,           15},
        {40, 2, 5.551115e-17},
        {20, 3,     .3333333},
        { 0, 2,           -1},
        { 0, 3,            1}
    };
    for(const auto &p : pms)
    {
        ASSERT_EQ(rbg_pmap(s, p[0], (long)p[1], &pm), 0);
        EXPECT_FLOAT_EQ((float)pm, (float)p[2]) << "PMAP(" << p[0] << ", " << p[1] << ")";
    }
    EXPECT_EQ(Point(s, .9, .9), F(9));
    EXPECT_EQ(Point(s, -.99, -.99), F(7));
    EXPECT_EQ(Cursor(s, 0), 76);
    EXPECT_EQ(Cursor(s, 1), 3);
    EXPECT_FLOAT_EQ((float)Cursor(s, 2), .9f);
    rbg_window(s, true, true, -1, -1, 1, 1);
    Line(s, -1, -1, .5, 1, F(10));
    const double pms2[][3] = {
        { 0, 0,        40},
        {.5, 0,        60},
        { 0, 1,        30},
        {.5, 1,        45},
        {20, 3, -.3333333}
    };
    for(const auto &p : pms2)
    {
        ASSERT_EQ(rbg_pmap(s, p[0], (long)p[1], &pm), 0);
        EXPECT_FLOAT_EQ((float)pm, (float)p[2]) << "PMAP SCREEN(" << p[0] << ", " << p[1] << ")";
    }
    EXPECT_EQ(Cursor(s, 0), 60);
    EXPECT_EQ(Cursor(s, 1), 60);
    rbg_window(s, false, false, 0, 0, 0, 0);
    rbg_view(s, false, false, 0, 0, 0, 0, false, 0, false, 0);
    EXPECT_EQ(Cursor(s, 0), mc.width / 2);
    EXPECT_EQ(Cursor(s, 1), mc.height / 2);
    EXPECT_EQ(TakeDump(s, 0, 0, 302, 82, (tag + "view").c_str()).Hash(), ex->view) << "view";
}

INSTANTIATE_TEST_SUITE_P(Rbasic, Modes, ::testing::ValuesIn(mode_cases), [](const ::testing::TestParamInfo<ModeCase> &i)
                         { return "Screen" + std::to_string(i.param.mode); });

}  // namespace