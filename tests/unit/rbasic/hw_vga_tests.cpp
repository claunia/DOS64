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
 * @file hw_vga_tests.cpp
 * @brief The hardware model's VGA: its registers and DAC in each mode, the planar memory and its write modes, the CGA
 *        and linear layouts, the colours a program sets with OUT, and the retrace, against what QBasic 1.1 gave
 *        (qbasic/HW1.BAS, HW3.BAS).
 */

#include <gtest/gtest.h>

#include "hw_helpers.h"

namespace
{
#include "hw_vga_expected.inc"

/** Sets one of HW1.BAS's scenes up. */
void scene(HwMachine &m, const std::string &name)
{
    if(name == "MODE 0 W40")
    {
        m.screen(0);
        ASSERT_EQ(rbs_width(&m.c, 40, 25), RB_OK);
    }
    else if(name == "MODE 0 W80x43")
    {
        m.screen(0);
        ASSERT_EQ(rbs_width(&m.c, 80, 43), RB_OK);
    }
    else if(name == "MODE 12 PALETTE 6,63 1,&H3F0000")
    {
        m.screen(12);
        ASSERT_EQ(rbg_palette(&m.g, 6, 63), RB_OK);
        ASSERT_EQ(rbg_palette(&m.g, 1, 0x3F0000), RB_OK);
    }
    else if(name == "MODE 7 PALETTE 1,4 9,60")
    {
        m.screen(7);
        ASSERT_EQ(rbg_palette(&m.g, 1, 4), RB_OK);
        EXPECT_EQ(rbg_palette(&m.g, 9, 60), RB_ERR_ILLEGAL_FUNCTION_CALL);
    }
    else if(name == "MODE 13 PALETTE 20")
    {
        m.screen(13);
        ASSERT_EQ(rbg_palette(&m.g, 20, 0x3F0000), RB_OK);
    }
    else if(name == "MODE 1 COLOR 1,0")
    {
        m.screen(1);
        ASSERT_EQ(rbs_color(&m.c, true, 1, true, 0, false, 0), RB_OK);
    }
    else
    {
        if(m.c.mode == 0 && m.c.cols != 80) ASSERT_EQ(rbs_width(&m.c, 80, 25), RB_OK);
        m.screen(std::stoi(name.substr(5)));
    }
}
}  // namespace

TEST(HwVga, RegistersAndDacInEachMode)
{
    for(const VgaScene &s : vga_scenes)
    {
        HwMachine m;
        scene(m, s.name);
        for(int i = 0; i < 5; i++)
        {
            m.out(0x3C4, i);
            EXPECT_EQ(m.inp(0x3C5), s.seq[i]) << s.name << " sequencer " << i;
        }
        for(int i = 0; i < 9; i++)
        {
            m.out(0x3CE, i);
            EXPECT_EQ(m.inp(0x3CF), s.gc[i]) << s.name << " graphics controller " << i;
        }
        for(int i = 0; i < 25; i++)
        {
            if(i == 0x0E || i == 0x0F) continue; /* The cursor's place. */
            m.out(0x3D4, i);
            EXPECT_EQ(m.inp(0x3D5), s.crtc[i]) << s.name << " CRTC " << i;
        }
        for(int i = 0; i < 21; i++)
        {
            m.inp(0x3DA);
            m.out(0x3C0, i | 0x20);
            EXPECT_EQ(m.inp(0x3C1), s.ac[i]) << s.name << " attribute " << i;
        }
        m.inp(0x3DA);
        for(int i = 0; i < 256; i++)
        {
            m.out(0x3C7, i);
            for(int k = 0; k < 3; k++) EXPECT_EQ(m.inp(0x3C9), s.dac[i][k]) << s.name << " DAC " << i << "," << k;
        }
    }
}

namespace
{
/** What HW3.BAS found in a 16-colour mode. */
struct PlanarCase
{
    int     mode, colors, last_page, bytes_per_line;
    long    page_bytes;
    uint8_t row0_page0[4][2], row0[4][2], row1[4][2];
    int     map_mask[8], set_reset[8], bit_mask[8], write_mode1[8], write_mode2[8], xor_function[8];
    int     read_mode1_3, read_mode1_0;
};

const PlanarCase planar_cases[] = {
    { 7,
     16, 7,
     40,  8192,
     {{0, 0}, {0, 0}, {0, 0}, {0, 0}},
     {{0x55, 0x55}, {0x33, 0x33}, {0x0F, 0x0F}, {0x00, 0xFF}},
     {{0xAA, 0xAA}, {0xCC, 0xCC}, {0xF0, 0xF0}, {0xFF, 0x00}},
     {5, 5, 5, 5, 0, 0, 0, 0},
     {3, 3, 3, 3, 3, 3, 3, 3},
     {3, 3, 3, 3, 0, 0, 0, 0},
     {3, 3, 3, 3, 0, 0, 0, 0},
     {9, 9, 0, 0, 0, 0, 9, 9},
     {5, 5, 5, 5, 6, 6, 6, 6},
     0xF0, 0},
    { 8,
     16, 3,
     80, 16384,
     {{0, 0}, {0, 0}, {0, 0}, {0, 0}},
     {{0x55, 0x55}, {0x33, 0x33}, {0x0F, 0x0F}, {0x00, 0xFF}},
     {{0xAA, 0xAA}, {0xCC, 0xCC}, {0xF0, 0xF0}, {0xFF, 0x00}},
     {5, 5, 5, 5, 0, 0, 0, 0},
     {3, 3, 3, 3, 3, 3, 3, 3},
     {3, 3, 3, 3, 0, 0, 0, 0},
     {3, 3, 3, 3, 0, 0, 0, 0},
     {9, 9, 0, 0, 0, 0, 9, 9},
     {5, 5, 5, 5, 6, 6, 6, 6},
     0xF0, 0},
    { 9,
     16, 1,
     80, 32768,
     {{0, 0}, {0, 0}, {0, 0}, {0, 0}},
     {{0x55, 0x55}, {0x33, 0x33}, {0x0F, 0x0F}, {0x00, 0xFF}},
     {{0xAA, 0xAA}, {0xCC, 0xCC}, {0xF0, 0xF0}, {0xFF, 0x00}},
     {5, 5, 5, 5, 0, 0, 0, 0},
     {3, 3, 3, 3, 3, 3, 3, 3},
     {3, 3, 3, 3, 0, 0, 0, 0},
     {3, 3, 3, 3, 0, 0, 0, 0},
     {9, 9, 0, 0, 0, 0, 9, 9},
     {5, 5, 5, 5, 6, 6, 6, 6},
     0xF0, 0},
    {10,
     4, 1,
     80, 32768,
     {{0, 0}, {0, 0}, {0, 0}, {0, 0}},
     {{0x55, 0x55}, {0x55, 0x55}, {0x33, 0x33}, {0x33, 0x33}},
     {{0xAA, 0xAA}, {0xAA, 0xAA}, {0xCC, 0xCC}, {0xCC, 0xCC}},
     {3, 3, 3, 3, 0, 0, 0, 0},
     {1, 1, 1, 1, 1, 1, 1, 1},
     {1, 1, 1, 1, 0, 0, 0, 0},
     {1, 1, 1, 1, 0, 0, 0, 0},
     {1, 1, 0, 0, 0, 0, 1, 1},
     {3, 3, 3, 3, 2, 2, 2, 2},
     0xF0, 0},
    {11,
     2, 0,
     80,     0,
     {{0x55, 0x55}, {0x55, 0x55}, {0x55, 0x55}, {0x55, 0x55}},
     {{0x55, 0x55}, {0x55, 0x55}, {0x55, 0x55}, {0x55, 0x55}},
     {{0xAA, 0xAA}, {0xAA, 0xAA}, {0xAA, 0xAA}, {0xAA, 0xAA}},
     {1, 1, 1, 1, 0, 0, 0, 0},
     {1, 1, 1, 1, 1, 1, 1, 1},
     {1, 1, 1, 1, 1, 1, 1, 1},
     {1, 1, 1, 1, 1, 1, 1, 1},
     {1, 1, 0, 0, 0, 0, 1, 1},
     {1, 1, 1, 1, 1, 1, 1, 1},
     0xF0, 0},
    {12,
     16, 0,
     80,     0,
     {{0x55, 0x55}, {0x33, 0x33}, {0x0F, 0x0F}, {0x00, 0xFF}},
     {{0x55, 0x55}, {0x33, 0x33}, {0x0F, 0x0F}, {0x00, 0xFF}},
     {{0xAA, 0xAA}, {0xCC, 0xCC}, {0xF0, 0xF0}, {0xFF, 0x00}},
     {5, 5, 5, 5, 0, 0, 0, 0},
     {3, 3, 3, 3, 3, 3, 3, 3},
     {3, 3, 3, 3, 0, 0, 0, 0},
     {3, 3, 3, 3, 0, 0, 0, 0},
     {9, 9, 0, 0, 0, 0, 9, 9},
     {5, 5, 5, 5, 6, 6, 6, 6},
     0xF0, 4},
};

void expect_planes(HwMachine &m, uint16_t off, const uint8_t expected[4][2], const char *what, int mode)
{
    for(int p = 0; p < 4; p++)
    {
        m.gc(4, p);
        for(int i = 0; i < 2; i++)
            EXPECT_EQ(m.peek(0xA000, (uint16_t)(off + i)), expected[p][i])
                << "SCREEN " << mode << " " << what << " plane " << p << " byte " << i;
    }
    m.gc(4, 0);
}

void expect_points(HwMachine &m, int x0, const int expected[8], const char *what, int mode)
{
    for(int i = 0; i < 8; i++) EXPECT_EQ(m.point(x0 + i, 0), expected[i]) << "SCREEN " << mode << " " << what << i;
}
}  // namespace

TEST(HwVga, PlanarMemoryAsQBasicsVga)
{
    for(const PlanarCase &k : planar_cases)
    {
        HwMachine m;
        m.screen(k.mode, k.last_page, 0);
        for(int x = 0; x < 16; x++)
        {
            m.pset(x, 0, x % k.colors);
            m.pset(x, 1, (15 - x) % k.colors);
        }
        expect_planes(m, 0, k.row0_page0, "page 0", k.mode);
        expect_planes(m, (uint16_t)(k.page_bytes * k.last_page), k.row0, "row 0", k.mode);
        expect_planes(m, (uint16_t)(k.page_bytes * k.last_page + k.bytes_per_line), k.row1, "row 1", k.mode);
        m.screen(k.mode, 0, 0);
        /* The map mask. */
        m.gc(5, 0);
        m.gc(8, 0xFF);
        m.gc(1, 0);
        m.gc(3, 0);
        m.out(0x3C4, 2);
        m.out(0x3C5, 5);
        m.poke(0xA000, 2, 0xF0);
        m.out(0x3C4, 2);
        m.out(0x3C5, 15);
        expect_points(m, 16, k.map_mask, "map mask ", k.mode);
        /* Set/reset. */
        m.gc(0, 3);
        m.gc(1, 15);
        m.poke(0xA000, 3, 0xFF);
        expect_points(m, 24, k.set_reset, "set/reset ", k.mode);
        /* The bit mask over the latches: POINT has turned set/reset off, but in SCREEN 11. */
        m.gc(0, 5);
        m.gc(8, 0x0F);
        m.peek(0xA000, 3);
        m.poke(0xA000, 3, 0);
        expect_points(m, 24, k.bit_mask, "bit mask ", k.mode);
        /* Write mode 1 copies the latches. */
        m.gc(1, 0);
        m.gc(8, 0xFF);
        m.gc(5, 1);
        m.peek(0xA000, 3);
        m.poke(0xA000, 5, 0);
        expect_points(m, 40, k.write_mode1, "write mode 1 ", k.mode);
        /* Write mode 2: a colour, through the bit mask. */
        m.gc(5, 2);
        m.gc(8, 0xC3);
        m.peek(0xA000, 6);
        m.poke(0xA000, 6, 9);
        expect_points(m, 48, k.write_mode2, "write mode 2 ", k.mode);
        /* XOR with the latches. */
        m.gc(5, 0);
        m.gc(8, 0xFF);
        m.gc(0, 6);
        m.gc(1, 15);
        m.gc(3, 0x18);
        m.peek(0xA000, 3);
        m.poke(0xA000, 3, 0);
        expect_points(m, 24, k.xor_function, "XOR ", k.mode);
        /* Read mode 1: colour compare. */
        m.gc(3, 0);
        m.gc(1, 0);
        m.gc(5, 8);
        m.gc(2, 5);
        m.gc(7, 15);
        EXPECT_EQ(m.peek(0xA000, 3), k.read_mode1_3) << "SCREEN " << k.mode;
        EXPECT_EQ(m.peek(0xA000, 0), k.read_mode1_0) << "SCREEN " << k.mode;
        m.gc(5, 0);
        m.pset(60, 0, 1);
        const int after[9] = {6, 0, 5, 0, 0, 0, 5, 15, 255};
        for(int i = 0; i < 9; i++)
        {
            m.out(0x3CE, i);
            EXPECT_EQ(m.inp(0x3CF), after[i]) << "SCREEN " << k.mode << " after PSET " << i;
        }
    }
}

TEST(HwVga, CgaAndLinearMemory)
{
    HwMachine m;
    m.screen(1);
    for(int x = 0; x < 8; x++)
    {
        m.pset(x, 0, x % 4);
        m.pset(x, 1, 3 - x % 4);
        m.pset(x, 2, 1);
    }
    const int s1[6] = {27, 27, 228, 228, 85, 85};
    const int o1[6] = {0, 1, 0x2000, 0x2001, 80, 81};
    for(int i = 0; i < 6; i++) EXPECT_EQ(m.peek(0xB800, (uint16_t)o1[i]), s1[i]);
    m.poke(0xB800, 82, 0x1B);
    for(int x = 4; x < 8; x++) EXPECT_EQ(m.point(x, 2), 1);
    for(int i = 0; i < 4; i++) EXPECT_EQ(m.point(8 + i, 2), i);
    m.poke(0xB800, 0x2050, 0xE4);
    for(int x = 0; x < 4; x++) EXPECT_EQ(m.point(x, 3), 3 - x);
    EXPECT_EQ(m.peek(0xA000, 0), 255);

    m.screen(2);
    for(int x = 0; x < 16; x++)
    {
        m.pset(x, 0, x % 2);
        m.pset(x, 1, 1);
    }
    EXPECT_EQ(m.peek(0xB800, 0), 85);
    EXPECT_EQ(m.peek(0xB800, 1), 85);
    EXPECT_EQ(m.peek(0xB800, 0x2000), 255);
    EXPECT_EQ(m.peek(0xB800, 0x2001), 255);
    m.poke(0xB800, 81, 0xA5);
    const int a5[8] = {1, 0, 1, 0, 0, 1, 0, 1};
    for(int i = 0; i < 8; i++) EXPECT_EQ(m.point(8 + i, 2), a5[i]);

    m.screen(13);
    for(int x = 0; x < 16; x++) m.pset(x, 1, x + 100);
    EXPECT_EQ(m.peek(0xA000, 320), 100);
    EXPECT_EQ(m.peek(0xA000, 321), 101);
    EXPECT_EQ(m.peek(0xA000, 335), 115);
    m.poke(0xA000, 650, 77);
    EXPECT_EQ(m.point(10, 2), 77);
    EXPECT_EQ(m.peek(0xB800, 0), 255);
    /* Past the 64,000 pixels: memory that keeps what is written. */
    m.poke(0xA000, 64500, 12);
    EXPECT_EQ(m.peek(0xA000, 64500), 12);
}

TEST(HwVga, ColoursSetWithOut)
{
    HwMachine m;
    /* SCREEN 0: the VGA's own colours, which the DAC changes. */
    EXPECT_EQ(rbhw_rgb(m.hw, 1, false), 0x0000AAu);
    EXPECT_EQ(rbhw_rgb(m.hw, 6, false), 0xAA5500u);
    m.out(0x3C8, 1);
    m.out(0x3C9, 63);
    m.out(0x3C9, 0);
    m.out(0x3C9, 0);
    EXPECT_EQ(rbhw_rgb(m.hw, 1, false), 0xFF0000u);
    EXPECT_TRUE(rbhw_blink(m.hw));

    /* SCREEN 13: a colour written to the DAC, and read back. */
    m.screen(13);
    EXPECT_EQ(rbhw_rgb(m.hw, 20, false), rbg_rgb(&m.g, 20, false));
    m.out(0x3C8, 20);
    m.out(0x3C9, 0);
    m.out(0x3C9, 63);
    m.out(0x3C9, 0);
    EXPECT_EQ(rbhw_rgb(m.hw, 20, false), 0x00FF00u);
    m.out(0x3C7, 20);
    EXPECT_EQ(m.inp(0x3C9), 0);
    EXPECT_EQ(m.inp(0x3C9), 63);
    EXPECT_EQ(m.inp(0x3C9), 0);
    /* PALETTE afterwards still counts. */
    ASSERT_EQ(rbg_palette(&m.g, 20, 0x3F), RB_OK);
    EXPECT_EQ(rbhw_rgb(m.hw, 20, false), 0xFF0000u);

    /* SCREEN 12: through the attribute controller, whose registers QBasic leaves as 0 to 15. */
    m.screen(12);
    EXPECT_EQ(rbhw_rgb(m.hw, 6, false), rbg_rgb(&m.g, 6, false));
    m.out(0x3C8, 6);
    for(int v : {10, 20, 30}) m.out(0x3C9, v);
    EXPECT_EQ(rbhw_rgb(m.hw, 6, false),
              (uint32_t)((10 * 255 + 31) / 63 << 16 | (20 * 255 + 31) / 63 << 8 | (30 * 255 + 31) / 63));
    /* SCREEN 9: an attribute's register pointed at another of the 64 colours. */
    m.screen(9);
    m.inp(0x3DA);
    m.out(0x3C0, 1);
    m.out(0x3C0, 0x3F);
    m.out(0x3C0, 0x20);
    EXPECT_EQ(rbhw_rgb(m.hw, 1, false), 0xFFFFFFu);
    /* SCREEN 10 keeps its blinking, until a program changes the DAC. */
    m.screen(10);
    EXPECT_EQ(rbhw_rgb(m.hw, 2, true), rbg_rgb(&m.g, 2, true));
    EXPECT_EQ(rbhw_rgb(m.hw, 2, false), rbg_rgb(&m.g, 2, false));
}

TEST(HwVga, RetraceSeventyTimesASecond)
{
    HwMachine m;
    m.step      = 100; /* Each reading of the clock is 100 microseconds later. */
    int  starts = 0;
    bool was    = true;
    m.us        = 0;
    while(m.us < 1000000)
    {
        bool now = (m.inp(0x3DA) & 8) != 0;
        if(now && !was) starts++;
        was = now;
    }
    EXPECT_GE(starts, 69);
    EXPECT_LE(starts, 71);
    /* WAIT &H3DA, 8: WAIT &H3DA, 8, 8 returns, even when the clock moves in steps longer than the retrace. */
    m.step = 5000;
    EXPECT_EQ(rbhw_wait(m.hw, 0x3DA, 8, 0), RB_OK);
    EXPECT_EQ(rbhw_wait(m.hw, 0x3DA, 8, 8), RB_OK);
    EXPECT_EQ(rbhw_wait(m.hw, 0x3DA, 8, 0), RB_OK);
    /* Reading 3DAh sets the attribute controller's flip-flop to its index. */
    m.out(0x3C0, 0x30);
    m.inp(0x3DA);
    m.out(0x3C0, 0x32);
    EXPECT_EQ(m.inp(0x3C0), 0x32);
}