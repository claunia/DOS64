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
 * @file graphics_rounds_tests.cpp
 * @brief The scenes of qbasic/ROUND2.BAS to ROUND5.BAS and MODES2.BAS, compared with what QBasic 1.1 drew.
 *
 * ROUND2.BAS tries lines of every slope, styled boxes drawn every way round, circles of many radii and aspects and
 * their arcs, PAINT's corner cases, rounding of coordinates, and GET at the screen's edges, in SCREEN 13. MODES2.BAS
 * draws circles in the other modes. ROUND3.BAS clips lines to a VIEW, draws circles in a WINDOW and works with VIEW
 * SCREEN. ROUND4.BAS tries arcs whose ends are near the diagonals, ROUND5.BAS DRAW and PUT in a VIEW. The values
 * the programs printed are checked here too.
 */

#include <gtest/gtest.h>

#include <cmath>
#include <cstring>

#include "graphics_rounds_expected.inc"
#include "graphics_scene.h"

namespace
{

/** A number as the programs read it into a SINGLE. */
double Single(double v) { return (double)(float)v; }

/** CINT, for the rectangles the programs computed into INTEGERs. */
int Cint(double v) { return (int)std::nearbyint(v); }

TEST(RbasicGraphicsRound2, LinesOfEverySlope)
{
    static const int lines[][5] = {
        { 10,  30,   4,  12, 1},
        { 60,   1,  42,  26, 2},
        { 97,   3,  91,  18, 3},
        {121,  29, 136,   6, 4},
        {161,   2, 173,  13, 1},
        {202,   7, 202,  17, 2},
        {253,   1, 266,  18, 3},
        {283,  30, 287,  20, 4},
        { 20,  51,  30,  34, 1},
        { 58,  51,  52,  34, 2},
        { 87,  34,  97,  60, 3},
        {124,  42, 133,  37, 4},
        {177,  36, 178,  42, 1},
        {217,  59, 221,  38, 2},
        {243,  51, 258,  53, 3},
        {286,  44, 283,  50, 4},
        { 22,  68,  18,  67, 1},
        { 59,  72,  55,  87, 2},
        { 97,  79, 104,  76, 3},
        {134,  84, 149,  80, 4},
        {171,  75, 167,  91, 1},
        {205,  88, 224,  73, 2},
        {242,  84, 249,  82, 3},
        {295,  94, 290,  89, 4},
        { 14, 108,  19, 101, 1},
        { 43, 115,  53, 104, 2},
        {104, 109,  84, 128, 3},
        {135, 112, 121, 129, 4},
        {181, 101, 184, 116, 1},
        {218, 124, 228, 125, 2},
        {250, 109, 262, 110, 3},
        {299, 114, 298, 124, 4},
        { 14, 134,  26, 134, 1},
        { 70, 140,  55, 154, 2},
        {101, 134,  81, 155, 3},
        {142, 141, 140, 150, 4},
        {181, 158, 174, 141, 1},
        {222, 144, 228, 153, 2},
        {251, 132, 270, 146, 3},
        {291, 137, 299, 135, 4},
        { 15, 166,   6, 189, 1},
        { 49, 169,  63, 172, 2},
        { 92, 177, 109, 192, 3},
        {135, 167, 125, 179, 4},
        {172, 182, 168, 193, 1},
        {204, 191, 213, 192, 2},
        {257, 173, 262, 178, 3},
        {291, 186, 308, 177, 4},
    };
    Screen      scr(13);
    rbg_screen *s = &scr.s;
    for(const auto &l : lines) Line(s, l[0], l[1], l[2], l[3], l[4]);
    EXPECT_EQ(TakeDump(s, 0, 0, 319, 199, "r2_lines2").Hash(), R2_LINES2);
}

TEST(RbasicGraphicsRound2, StyledBoxesEveryWayRound)
{
    Screen      scr(13);
    rbg_screen *s = &scr.s;
    Line(s, 10, 5, 0, 15, 1, RBG_BOX, 0xE000), Line(s, 20, 15, 30, 5, 2, RBG_BOX, 0xE000);
    Line(s, 50, 15, 40, 5, 3, RBG_BOX, 0xE000);
    Line(s, 60, 5, 75, 12, 4, RBG_BOX, 0x8001), Line(s, 80, 5, 80, 15, 5, RBG_BOX, 0xE000);
    Line(s, 90, 5, 100, 5, 6, RBG_LINE, 0xE000), LineTo(s, 100, 15, 6, RBG_LINE, 0xE000);
    Line(s, 110, 15, 110, 5, 7, RBG_LINE, 0xE000), Line(s, 120, 5, 120, 15, 8, RBG_LINE, 0xE000);
    Line(s, 140, 15, 130, 5, 9, RBG_LINE, 0xE000), Line(s, 150, 15, 160, 5, 10, RBG_LINE, 0xE000);
    Line(s, 170, 5, 185, 5, 11, RBG_LINE, 0xE000), Line(s, 185, 7, 170, 7, 12, RBG_LINE, 0xE000);
    Line(s, 170, 9, 185, 15, 13, RBG_LINE, 0xE000), Line(s, 185, 9, 170, 15, 14, RBG_LINE, 0xE000);
    EXPECT_EQ(TakeDump(s, 0, 0, 190, 16, "r2_style2").Hash(), R2_STYLE2);
}

struct CircleCase
{
    double   r, aspect, start, end;
    int      args, err, x1, y1, x2, y2;
    uint64_t hash;
};

const CircleCase circles[] = {R2_CIRCLES};

TEST(RbasicGraphicsRound2, CirclesAndArcs)
{
    Screen      scr(13);
    rbg_screen *s = &scr.s;
    int         n = 0;
    for(const CircleCase &c : circles)
    {
        rbg_cls(s);
        double r = Single(c.r), a = Single(c.aspect), st = Single(c.start), en = Single(c.end);
        bool   angles = c.args == 3 || c.args == 4, aspect = c.args == 2 || c.args == 4;
        int    err = rbg_circle(s, At(160, 100), r, true, 15, angles, st, angles, en, aspect, a);
        EXPECT_EQ(err, c.err) << "circle " << n;
        EXPECT_EQ(Cursor(s, 0), 160);
        EXPECT_EQ(Cursor(s, 1), 100);
        std::string name = "r2_circle" + std::to_string(n);
        EXPECT_EQ(TakeDump(s, c.x1, c.y1, c.x2, c.y2, name.c_str()).Hash(), c.hash)
            << "circle " << n << ": radius " << c.r << ", aspect " << c.aspect << ", " << c.start << " to " << c.end;
        n++;
    }
}

TEST(RbasicGraphicsRound2, Paint)
{
    Screen      scr(13);
    rbg_screen *s = &scr.s;
    Line(s, 5, 5, 60, 40, 2, RBG_BOX), Paint(s, 20, 20, 4, 2);
    Line(s, 70, 5, 130, 40, 6, RBG_BOX), Line(s, 80, 5, 80, 30, 6), Line(s, 90, 15, 90, 40, 6);
    Line(s, 100, 5, 100, 30, 6), Line(s, 110, 15, 110, 40, 6), Line(s, 120, 5, 120, 30, 6);
    Circle(s, 85, 20, 3, 6), rbg_pset(s, At(95, 10), true, 9, false);
    Paint(s, 75, 10, 7, 6);
    Line(s, 140, 5, 190, 40, 1, RBG_BOX), Line(s, 150, 10, 180, 35, 9, RBG_BOX_FILLED), Paint(s, 145, 8, 3, 1);
    Paint(s, 140, 5, 5, 1);
    Line(s, 200, 5, 240, 40, 1, RBG_BOX), Line(s, 205, 10, 235, 35, 3, RBG_BOX_FILLED);
    Line(s, 215, 15, 225, 25, 8, RBG_BOX_FILLED), Paint(s, 220, 20, 3, 1);
    Line(s, 250, 5, 300, 40, 1, RBG_BOX), Circle(s, 275, 22, 10, 1), Paint(s, 252, 7, 12, 1);
    Line(s, 5, 50, 60, 90, 2, RBG_BOX), PaintTile(s, 20, 60, "\x01\x02", 2), PaintTile(s, 30, 70, "\x01\x02", 2);
    Line(s, 70, 50, 130, 90, 2, RBG_BOX), Line(s, 80, 60, 120, 80, 5, RBG_BOX_FILLED);
    std::string bg5 = "\x05";
    EXPECT_EQ(PaintTile(s, 75, 55, "\x05\x06", 2, &bg5), 0);
    Line(s, 140, 50, 200, 90, 2, RBG_BOX), Line(s, 150, 60, 190, 80, 5, RBG_BOX_FILLED);
    EXPECT_EQ(PaintTile(s, 145, 55, "\x05\x06", 2), 0);
    EXPECT_EQ(PaintTile(s, 5, 95, "", 2), 5);
    EXPECT_EQ(PaintTile(s, 5, 95, std::string(65, '\x01'), 2), 5);
    PaintTile(s, 5, 95, std::string(64, '\0'), 2); /* QBasic ran out of memory here, painting nothing. */
    std::string bg1 = "\x01";
    EXPECT_EQ(PaintTile(s, 5, 95, "\x01\x01", 2, &bg1), 5);
    EXPECT_EQ(PaintTile(s, 5, 95, "\x01\x02", 2, &bg1), 0);
    rbg_view(s, true, false, 210, 50, 260, 90, false, 0, false, 0), Paint(s, 5, 5, 4);
    rbg_view(s, false, false, 0, 0, 0, 0, false, 0, false, 0);
    Line(s, 270, 50, 310, 90, 3, RBG_BOX), Line(s, 280, 50, 280, 90, 3), Paint(s, 275, 70, 9, 3);
    Paint(s, 275, 70, 11, 3);
    EXPECT_EQ(TakeDump(s, 0, 0, 319, 99, "r2_paint2").Hash(), R2_PAINT2);
}

TEST(RbasicGraphicsRound2, RoundingHalfToEven)
{
    Screen      scr(13);
    rbg_screen *s = &scr.s;
    double      v;
    rbg_window(s, true, true, 0, 0, 638, 398);
    static const int expect_w[] = {-2, -1, 0, 0, 0, 1, 2, 2, 2, 3, 4, 4, 4};
    for(int i = -3; i <= 9; i++)
    {
        rbg_pset(s, At(i, i), true, 1, false);
        EXPECT_EQ(Cursor(s, 0), expect_w[i + 3]) << i;
        EXPECT_EQ(Cursor(s, 1), expect_w[i + 3]) << i;
        rbg_pmap(s, i, 0, &v);
        EXPECT_EQ(v, expect_w[i + 3]);
        rbg_pmap(s, i, 1, &v);
        EXPECT_EQ(v, expect_w[i + 3]);
    }
    rbg_window(s, false, false, 0, 0, 0, 0);
    static const int expect_p[] = {18, 19, 20, 20, 20, 21, 22, 22, 22, 23, 24, 24, 24};
    for(int i = -3; i <= 9; i++)
    {
        double x = i / 2.0 + 20;
        rbg_pset(s, At(x, x), true, 1, false);
        EXPECT_EQ(Cursor(s, 0), expect_p[i + 3]);
        EXPECT_EQ(Cursor(s, 2), expect_p[i + 3]);
    }
    EXPECT_EQ(Point(s, 20.4, 20.4), 1);
    EXPECT_EQ(Point(s, 20.6, 20.6), 1);
    EXPECT_EQ(Point(s, -.4, 0), 1);
    EXPECT_EQ(Point(s, -.6, 0), -1);
    rbg_window(s, true, false, 0, 0, 3, 3);
    const double pmw[][3] = {
        {   1, 0,          106},
        {   1, 1,          133},
        { 1.5, 0,          159},
        { 1.5, 1,           99},
        {  .5, 0,           53},
        {  .5, 1,          166},
        {   1, 2, 9.404388E-03},
        {   1, 3,     2.984925},
        {   2, 2, 1.880878E-02},
        {   2, 3,     2.969849},
        {1000, 2,     9.404388}
    };
    for(const auto &p : pmw)
    {
        ASSERT_EQ(rbg_pmap(s, p[0], (long)p[1], &v), 0);
        EXPECT_FLOAT_EQ((float)v, (float)p[2]) << "PMAP(" << p[0] << ", " << p[1] << ")";
    }
    rbg_window(s, true, false, 0, 0, 5, 5);
    Line(s, 1, 1, 4, 3, 2), Circle(s, 2.5, 2.5, 1, 3), Ellipse(s, 2.5, 2.5, 1.5, 4, 1);
    Draw(s, "BM5,5 C5 R10 D3");
    EXPECT_EQ(Cursor(s, 0), 15);
    EXPECT_EQ(Cursor(s, 1), 8);
    EXPECT_EQ(Cursor(s, 2), 2.5);
    EXPECT_EQ(Cursor(s, 3), 2.5);
    EXPECT_EQ(TakeDump(s, 0, 0, 319, 199, "r2_round").Hash(), R2_ROUND);
}

std::string Hex(const uint8_t *b, int words)
{
    std::string out;
    char        buf[8];
    for(int i = 0; i < words; i++)
    {
        std::snprintf(buf, sizeof buf, " %X", b[i * 2] | b[i * 2 + 1] << 8);
        out += buf;
    }
    return out;
}

TEST(RbasicGraphicsRound2, GetAndPutAtTheEdges)
{
    Screen      scr(13);
    rbg_screen *s = &scr.s;
    uint8_t     a[6002];
    for(int x = 0; x <= 7; x++)
        rbg_pset(s, At(x, 0), true, x + 1, false), rbg_pset(s, At(319 - x, 0), true, x + 9, false);
    std::memset(a, 0, 18);
    EXPECT_EQ(rbg_get(s, At(316, 0), At(321, 0), a, sizeof a), 0);
    EXPECT_EQ(Hex(a, 9), " 30 1 B0C 90A 0 0 0 0 0");
    std::memset(a, 0, 18);
    EXPECT_EQ(rbg_get(s, At(-1, 0), At(2, 0), a, sizeof a), 5);
    EXPECT_EQ(rbg_get(s, At(4, 1), At(1, 0), a, sizeof a), 0);
    EXPECT_EQ(Hex(a, 9), " 20 2 302 504 0 0 0 0 0");
    std::memset(a, 0, 18);
    EXPECT_EQ(rbg_get(s, At(0, 0), At(3, 0), a + 4, sizeof a - 4), 0);
    EXPECT_EQ(Hex(a, 9), " 0 0 20 1 201 403 0 0 0");
    rbg_view(s, true, false, 100, 100, 150, 150, false, 0, false, 0);
    std::memset(a, 0, 18);
    rbg_pset(s, At(0, 0), true, 7, false), rbg_pset(s, At(1, 0), true, 8, false);
    EXPECT_EQ(rbg_get(s, At(0, 0), At(3, 0), a, sizeof a), 0);
    EXPECT_EQ(Hex(a, 9), " 20 1 807 0 0 0 0 0 0");
    EXPECT_EQ(rbg_put(s, At(48, 10), a, sizeof a, RBG_PUT_XOR), 5);
    EXPECT_EQ(rbg_put(s, At(-2, 10), a, sizeof a, RBG_PUT_XOR), 0);
    EXPECT_EQ(rbg_put(s, At(10, 10), a, sizeof a, RBG_PUT_XOR), 0);
    EXPECT_EQ(rbg_get(s, At(45, 0), At(55, 0), a, sizeof a), 0);
    rbg_view(s, false, false, 0, 0, 0, 0, false, 0, false, 0);
    EXPECT_EQ(rbg_get(s, At(0, 0), At(3, 0), a, sizeof a), 0);
    EXPECT_EQ(rbg_put(s, At(316, 5), a, sizeof a, RBG_PUT_XOR), 0);
    EXPECT_EQ(rbg_put(s, At(317, 5), a, sizeof a, RBG_PUT_XOR), 5);
    EXPECT_EQ(rbg_put(s, At(0, 199), a, sizeof a, RBG_PUT_XOR), 0);
    EXPECT_EQ(rbg_put(s, At(0, 0), a, sizeof a, RBG_PUT_PSET), 0);
    EXPECT_EQ(rbg_put(s, At(0, 1), a, sizeof a, RBG_PUT_PRESET), 0);
    EXPECT_EQ(TakeDump(s, 0, 0, 319, 12, "r2_getedge").Hash(), R2_GETEDGE);
}

TEST(RbasicGraphicsRound2, DrawErrors)
{
    Screen      scr(13);
    rbg_screen *s = &scr.s;

    struct
    {
        const char *commands;
        int         err;
    } cases[] = {
        {"BM10,10", 0},
        {  "TA400", 5},
        { "TA-360", 0},
        {  "TA360", 0},
        {     "A4", 5},
        {      "Z", 5},
        {   "S256", 5},
        {   "S255", 0},
        {   "C256", 0},
        {   "C255", 0},
        {     "M5", 5},
        {     "P1", 5},
        {      "X", 5}
    };

    for(const auto &c : cases) EXPECT_EQ(Draw(s, c.commands), c.err) << c.commands;
    EXPECT_EQ(Cursor(s, 0), 10);
    EXPECT_EQ(Cursor(s, 1), 10);
}

struct ModeCircle
{
    int      mode;
    double   r;
    int      x1, y1, x2, y2;
    uint64_t hash;
};

const ModeCircle mode_circles[] = {R2M_CIRCLES};

TEST(RbasicGraphicsRound2, CirclesInEveryMode)
{
    int n = 0;
    for(const ModeCircle &c : mode_circles)
    {
        Screen      scr(c.mode);
        rbg_screen *s      = &scr.s;
        bool        narrow = c.mode == 1 || c.mode == 7 || c.mode == 13;
        Circle(s, narrow ? 160 : 320, 100, Single(c.r), 1);
        std::string name = "r2m_circle" + std::to_string(n++);
        EXPECT_EQ(TakeDump(s, c.x1, c.y1, c.x2, c.y2, name.c_str()).Hash(), c.hash)
            << "SCREEN " << c.mode << ", radius " << c.r;
    }
}

TEST(RbasicGraphicsRound3, ColoursBeyondTheMode)
{
    {
        Screen      scr(13);
        rbg_screen *s = &scr.s;
        rbg_pset(s, At(1, 1), true, 256, false), rbg_pset(s, At(2, 1), true, -1, false);
        EXPECT_EQ(Point(s, 1, 1), 0);
        EXPECT_EQ(Point(s, 2, 1), 255);
        Line(s, 4, 1, 5, 1, 300);
        EXPECT_EQ(Point(s, 4, 1), 44);
        Draw(s, "BM10,10 C256 R3"), Draw(s, "BM10,12 C257 R3"), Draw(s, "BM10,14 C-1 R3");
        EXPECT_EQ(Point(s, 11, 10), 0);
        EXPECT_EQ(Point(s, 11, 12), 1);
        EXPECT_EQ(Point(s, 11, 14), 255);
    }
    {
        Screen      scr(12);
        rbg_screen *s = &scr.s;
        rbg_pset(s, At(1, 1), true, 16, false), Draw(s, "BM10,12 C17 R3");
        EXPECT_EQ(Point(s, 1, 1), 15);
        EXPECT_EQ(Point(s, 11, 12), 15);
    }
    {
        Screen      scr(1);
        rbg_screen *s = &scr.s;
        rbg_pset(s, At(1, 1), true, 4, false), rbg_pset(s, At(2, 1), true, 7, false);
        EXPECT_EQ(Point(s, 1, 1), 3);
        EXPECT_EQ(Point(s, 2, 1), 3);
        rbg_pset(s, At(2, 1), false, 0, true);
        EXPECT_EQ(Point(s, 2, 1), 0);
        EXPECT_EQ(rbg_color(s, true, 2, true, 0), 0);
        rbg_pset(s, At(3, 1), false, 0, false), rbg_pset(s, At(4, 1), true, 3, true);
        EXPECT_EQ(Point(s, 3, 1), 3);
        EXPECT_EQ(Point(s, 4, 1), 3);
    }
    {
        Screen      scr(7);
        rbg_screen *s = &scr.s;
        rbg_color(s, true, 4, true, 2);
        rbg_pset(s, At(3, 1), false, 0, false), rbg_pset(s, At(3, 2), false, 0, true);
        EXPECT_EQ(Point(s, 3, 1), 4);
        EXPECT_EQ(Point(s, 3, 2), 0);
        rbg_line(s, nullptr, At(10, 10), false, 0, RBG_LINE, false, 0);
        Line(s, 10, 10, 20, 20, -1, RBG_BOX);
        EXPECT_EQ(Point(s, 10, 10), 4);
        Circle(s, 50, 50, 5, -1);
        rbg_circle(s, At(50, 50), 5, false, 0, false, 0, false, 0, false, 0);
        EXPECT_EQ(Point(s, 55, 50), 4);
        Line(s, 60, 60, 70, 70, 1, RBG_BOX);
        rbg_paint(s, At(65, 65), false, 0, nullptr, 0, false, 0, nullptr, 0);
        EXPECT_EQ(Point(s, 65, 65), 4);
        Paint(s, 65, 65, 2);
        EXPECT_EQ(Point(s, 65, 65), 2);
        EXPECT_EQ(Point(s, 60, 60), 2);
    }
}

TEST(RbasicGraphicsRound3, DrawMoves)
{
    Screen      scr(13);
    rbg_screen *s = &scr.s;

    struct
    {
        const char *commands;
        int         err, x, y;
    } cases[] = {
        {       "BM100,100 TA90 M+10,+0", 0, 100,  92},
        {     "BM100,100 TA0 S8 M+10,+0", 0, 120, 100},
        {      "BM100,100 S4 A1 M+10,+0", 0, 100,  92},
        {    "BM100,100 A0 S4 TA30 BU10", 0,  94,  91},
        {"BM100,100 TA30 BU10 BU10 BU10", 0,  82,  74},
        {          "BM100,100 TA30 BU30", 0,  82,  74},
        {    "BM100,100 TA0 A1 TA0 BU10", 0, 100,  90},
        {       "BM100,100 TA10 A1 BU10", 0,  88, 100},
        {       "BM100,100 A1 TA10 BU10", 0,  98,  90},
        {      "BM100,100 TA0 A0 S7 BU3", 0, 100,  95},
        {         "BM100,100 S4 BE3 BR1", 0, 104,  97},
        {             "BM100,100 S6 BE3", 0, 104,  96},
        {            "BM100,100 S0 BU10", 5, 100, 100},
        {              "BM100,100 S4 U0", 0, 100, 100},
        {            "BM100,100 S4 BU-5", 0, 100, 105},
        {               "BM100,100 S4 B", 0, 100, 100},
        {         "BM100,100 S4 M 5 , 6", 0,   5,   6},
        {                             "", 0,   5,   6},
    };

    for(const auto &c : cases)
    {
        EXPECT_EQ(Draw(s, c.commands), c.err) << c.commands;
        EXPECT_EQ(Cursor(s, 0), c.x) << c.commands;
        EXPECT_EQ(Cursor(s, 1), c.y) << c.commands;
    }
}

TEST(RbasicGraphicsRound3, Scenes)
{
    Screen      scr(13);
    rbg_screen *s = &scr.s;
    uint8_t     a[64];

    rbg_view(s, true, false, 100, 100, 150, 150, false, 0, false, 0);
    Line(s, 0, 0, 3, 0, 9, RBG_BOX_FILLED), rbg_get(s, At(0, 0), At(3, 0), a, sizeof a);
    EXPECT_EQ(rbg_put(s, At(-2, 10), a, sizeof a, RBG_PUT_PSET), 0);
    rbg_view(s, false, false, 0, 0, 0, 0, false, 0, false, 0);
    EXPECT_EQ(Point(s, 98, 110), 9);
    EXPECT_EQ(Point(s, 101, 110), 9);
    rbg_cls(s);
    Line(s, 10, 10, 40, 40, 15, RBG_BOX), PaintTile(s, 20, 20, "\x03");
    EXPECT_EQ(Point(s, 20, 20), 3);
    EXPECT_EQ(Point(s, 5, 5), 0);
    EXPECT_EQ(Point(s, 10, 10), 15);

    rbg_cls(s);
    rbg_view(s, true, false, 100, 50, 200, 150, false, 0, false, 0);
    Line(s, -37, -11, 150, 73, 1), Line(s, -37, -1, 150, 93, 2, RBG_LINE, 0xF0F0), Line(s, 60, -20, -20, 60, 3);
    Line(s, 90, -30, 130, 20, 4), Line(s, -5, 5, 110, 5, 5, RBG_LINE, 0xE000);
    EXPECT_EQ(TakeDump(s, 90, 40, 210, 160, "r3_clip").Hash(), R3_CLIP);

    rbg_cls(s);
    rbg_window(s, true, false, 0, 0, 100, 100);
    Circle(s, 50, 50, 20, 1), Ellipse(s, 50, 50, 10, 2, 2);
    EXPECT_EQ(Cursor(s, 0), 159);
    EXPECT_EQ(Cursor(s, 1), 99);
    EXPECT_EQ(TakeDump(s, 80, 0, 240, 199, "r3_wcirc").Hash(), R3_WCIRC);

    rbg_cls(s);
    rbg_pset(s, At(0, 1), true, 5, false), rbg_pset(s, At(318, 0), true, 6, false);
    rbg_pset(s, At(319, 0), true, 7, false);
    std::memset(a, 0, sizeof a);
    EXPECT_EQ(rbg_get(s, At(318, 0), At(321, 0), a, sizeof a), 0);
    EXPECT_EQ(Hex(a, 5), " 20 1 706 5 0");
    EXPECT_EQ(rbg_get(s, At(318, 199), At(321, 199), a, sizeof a), 0);
    EXPECT_EQ(rbg_get(s, At(0, 199), At(3, 200), a, sizeof a), 0);
    double       v;
    const double pmn[][3] = {
        {2.5, 0, 2},
        {3.5, 0, 4},
        {2.5, 2, 2},
        {2.5, 1, 2},
        {3.5, 3, 4}
    };
    for(const auto &p : pmn)
    {
        ASSERT_EQ(rbg_pmap(s, p[0], (long)p[1], &v), 0);
        EXPECT_EQ(v, p[2]) << "PMAP(" << p[0] << ", " << p[1] << ")";
    }
    EXPECT_EQ(rbg_pmap(s, 1, 4, &v), 5);
    rbg_view(s, true, true, 100, 50, 200, 150, false, 0, false, 0);
    EXPECT_EQ(Cursor(s, 0), 160);
    EXPECT_EQ(Cursor(s, 1), 100);
    rbg_window(s, true, false, 0, 0, 10, 10);
    rbg_pset(s, At(0, 10), true, 3, false), rbg_pset(s, At(10, 0), true, 4, false);
    EXPECT_EQ(Cursor(s, 0), 319);
    EXPECT_EQ(Cursor(s, 1), 199);
    rbg_pmap(s, 0, 0, &v);
    EXPECT_EQ(v, 0);
    rbg_pmap(s, 10, 1, &v);
    EXPECT_EQ(v, 0);
    rbg_window(s, false, false, 0, 0, 0, 0);
    Draw(s, "BM0,0 C5 R5"), Draw(s, "BM110,60 C6 R5");
    rbg_view(s, true, false, 100, 50, 200, 150, false, 0, false, 0);
    EXPECT_EQ(Cursor(s, 0), 50);
    EXPECT_EQ(Cursor(s, 1), 50);
    Draw(s, "BM0,0 C7 R5");
    EXPECT_EQ(TakeDump(s, 95, 45, 205, 155, "r3_vscr").Hash(), R3_VSCR);
}

struct DiagonalArc
{
    int      r;
    double   angle;
    int      end, x1, y1, x2, y2;
    uint64_t hash;
};

const DiagonalArc diagonal_arcs[] = {R4_ARCS};

TEST(RbasicGraphicsRound4, ArcEndsNearTheDiagonals)
{
    Screen      scr(13);
    rbg_screen *s = &scr.s;
    int         n = 0;
    for(const DiagonalArc &c : diagonal_arcs)
    {
        rbg_cls(s);
        float t = (float)c.angle;
        if(c.end == 1)
            rbg_circle(s, At(160, 100), c.r, true, 15, true, -t, true, (float)(t + .5f), false, 0);
        else
            rbg_circle(s, At(160, 100), c.r, true, 15, true, (float)(t - .5f), true, -t, false, 0);
        std::string name = "r4_arc" + std::to_string(n++);
        EXPECT_EQ(TakeDump(s, c.x1, c.y1, c.x2, c.y2, name.c_str()).Hash(), c.hash)
            << "radius " << c.r << ", angle " << c.angle << (c.end == 1 ? " as start" : " as end");
    }
}

TEST(RbasicGraphicsRound4, DrawPaintAndPages)
{
    {
        Screen      scr(13);
        rbg_screen *s = &scr.s;
        EXPECT_EQ(Draw(s, "BM10,10 C5 r3"), 0);
        EXPECT_EQ(Point(s, 11, 10), 5);
        EXPECT_EQ(Draw(s, "BM10,12 C5 R3 bm20,20"), 0);
        EXPECT_EQ(Cursor(s, 0), 20);
        EXPECT_EQ(Draw(s, "BM10,14 C5 ta0 R3"), 0);
        EXPECT_EQ(Draw(s, "BM10,16 C5 R3;;"), 5);
        EXPECT_EQ(Point(s, 11, 16), 5);
        EXPECT_EQ(Draw(s, "BM10,18 C5 R3 ;; R3"), 5);
        EXPECT_EQ(Point(s, 14, 18), 0);
        EXPECT_EQ(Cursor(s, 0), 13);
        EXPECT_EQ(Draw(s, "BM10,20 C5 R3; R3"), 0);
        EXPECT_EQ(Point(s, 15, 20), 5);
        rbg_cls(s);
        Line(s, 10, 10, 40, 40, 5, RBG_BOX);
        EXPECT_EQ(PaintTile(s, 20, 20, "\x05\x06", 5), 0);
        EXPECT_EQ(Point(s, 20, 20), 5);
        EXPECT_EQ(Point(s, 20, 21), 6);
        EXPECT_EQ(Point(s, 20, 22), 5);
        Line(s, 50, 10, 80, 40, 5, RBG_BOX);
        EXPECT_EQ(PaintTile(s, 60, 20, "\x06\x05\x07", 5), 0);
        EXPECT_EQ(Point(s, 60, 20), 7);
        EXPECT_EQ(Point(s, 60, 21), 6);
        EXPECT_EQ(Point(s, 60, 22), 5);
        EXPECT_EQ(Point(s, 60, 23), 7);
    }
    {
        Screen      scr(1);
        rbg_screen *s = &scr.s;
        Line(s, 10, 10, 40, 40, 2, RBG_BOX);
        EXPECT_EQ(PaintTile(s, 20, 20, "\x81", 2), 0);
        EXPECT_EQ(Point(s, 20, 20), 2);
        EXPECT_EQ(Point(s, 16, 20), 2);
        EXPECT_EQ(Point(s, 17, 20), 0);
        EXPECT_EQ(Point(s, 23, 20), 1);
        Line(s, 50, 10, 80, 40, 2, RBG_BOX);
        EXPECT_EQ(PaintTile(s, 60, 20, "\x44", 2), 0);
        EXPECT_EQ(Point(s, 60, 20), 1);
        EXPECT_EQ(Point(s, 61, 20), 0);
    }
    {
        /* DRAW's colour is the last one drawn with, which COLOR leaves alone. */
        Screen      scr(7);
        rbg_screen *s     = &scr.s;
        auto        drawn = [s](int y)
        {
            Draw(s, "BM10," + std::to_string(y) + " R3");
            return Point(s, 11, y);
        };
        EXPECT_EQ(drawn(10), 15);
        rbg_color(s, true, 4, false, 0);
        EXPECT_EQ(drawn(12), 15);
        rbg_pset(s, At(0, 0), true, 9, false);
        EXPECT_EQ(drawn(14), 9);
        Line(s, 0, 1, 1, 1, 10);
        EXPECT_EQ(drawn(16), 10);
        Circle(s, 100, 100, 3, 12);
        EXPECT_EQ(drawn(18), 12);
        Line(s, 200, 100, 210, 110, 1, RBG_BOX), Paint(s, 205, 105, 11, 1);
        EXPECT_EQ(drawn(20), 11);
        Draw(s, "C5 BM10,22 R3"), rbg_pset(s, At(12, 24), false, 0, false);
        EXPECT_EQ(Point(s, 11, 22), 5);
        EXPECT_EQ(Point(s, 12, 24), 4);
        rbg_color(s, true, 6, false, 0);
        EXPECT_EQ(drawn(26), 4);
        /* SCREEN's visual page follows the active one when only that is given. */
        EXPECT_EQ(rbg_screen_set(s, 7, 2, -1), 0);
        EXPECT_EQ(s->visual_page, 2);
        EXPECT_EQ(rbg_screen_set(s, 7, 3, 1), 0);
        EXPECT_EQ(s->visual_page, 1);
        EXPECT_EQ(rbg_screen_set(s, -1, 4, -1), 0);
        EXPECT_EQ(s->active_page, 4);
        EXPECT_EQ(s->visual_page, 4);
    }
}

TEST(RbasicGraphicsRound5, DrawAndPutInAView)
{
    Screen      scr(13);
    rbg_screen *s = &scr.s;
    uint8_t     a[64];
    rbg_view(s, true, false, 100, 50, 200, 150, false, 0, false, 0);

    const struct
    {
        const char *commands;
        int         x, y;
    } steps[] = {
        {        "C5 R5",  55,  50},
        {"BM10,10 C6 R5", -85, -40},
        {        "C7 R5", -80, -40}
    };

    for(const auto &st : steps)
    {
        EXPECT_EQ(Draw(s, st.commands), 0);
        EXPECT_EQ(Cursor(s, 0), st.x) << st.commands;
        EXPECT_EQ(Cursor(s, 1), st.y) << st.commands;
    }
    rbg_pset(s, Step(0, 1), true, 8, false);
    EXPECT_EQ(Cursor(s, 0), -80);
    EXPECT_EQ(Cursor(s, 1), -39);
    Draw(s, "C9 D5");
    EXPECT_EQ(Cursor(s, 1), -34);
    Draw(s, "BM-20,5 C10 R30");
    EXPECT_EQ(Cursor(s, 0), -70);
    EXPECT_EQ(Cursor(s, 1), -29);
    Line(s, 0, 0, 3, 0, 11, RBG_BOX_FILLED), rbg_get(s, At(0, 0), At(3, 0), a, sizeof a);
    EXPECT_EQ(rbg_put(s, At(10, -2), a, sizeof a, RBG_PUT_PSET), 5);
    EXPECT_EQ(rbg_put(s, At(10, 99), a, sizeof a, RBG_PUT_PSET), 0);
    EXPECT_EQ(TakeDump(s, 70, 40, 220, 80, "r5_v").Hash(), R5_V);
}

}  // namespace