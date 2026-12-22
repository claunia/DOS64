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
 * @file hw_ports_tests.cpp
 * @brief The hardware model's ports and devices: the timer and the speaker, the keyboard controller, the joystick,
 *        STICK, STRIG and PEN, INP, OUT and WAIT's ranges, against what QBasic 1.1 gave (qbasic/HW1.BAS, HW2.BAS).
 */

#include <gtest/gtest.h>

#include "hw_helpers.h"

TEST(HwPorts, SpeakerThroughTheTimer)
{
    HwMachine m;
    /* The usual way: channel 2 in mode 3, its divisor, then the gate and the speaker on. */
    m.out(0x43, 0xB6);
    m.out(0x42, 0xA9);
    m.out(0x42, 0x04);
    EXPECT_TRUE(m.tones.empty());
    m.out(0x61, m.inp(0x61) | 3);
    ASSERT_EQ(m.tones.size(), 1u);
    EXPECT_EQ(m.tones[0], 0x04A9);
    /* A new divisor while it sounds changes the tone. */
    m.out(0x42, 0x54);
    m.out(0x42, 0x02);
    ASSERT_EQ(m.tones.size(), 2u);
    EXPECT_EQ(m.tones[1], 0x0254);
    m.out(0x61, m.inp(0x61) & 0xFC);
    ASSERT_EQ(m.tones.size(), 3u);
    EXPECT_EQ(m.tones[2], -1);
    /* The gate alone does not sound. */
    m.out(0x61, 1);
    EXPECT_EQ(m.tones.size(), 3u);
}

TEST(HwPorts, TimerCountsDown)
{
    HwMachine m;
    m.step = 0;
    m.us   = 1000;
    /* Channel 0 latched: 65536 counts a cycle, 1193 a millisecond. */
    m.out(0x43, 0x00);
    int first = m.inp(0x40) | m.inp(0x40) << 8;
    m.us += 1000;
    m.out(0x43, 0x00);
    int second = m.inp(0x40) | m.inp(0x40) << 8;
    EXPECT_EQ((first - second + 65536) % 65536, 1193);
}

TEST(HwPorts, RefreshAndKeyboardController)
{
    HwMachine m;
    /* QBasic read 10h, 0, 10h, 0 from port 61h. */
    int       a = m.inp(0x61), b = m.inp(0x61);
    EXPECT_EQ(a ^ b, 0x10);
    m.scan = 0x9E;
    EXPECT_EQ(m.inp(0x60), 0x9E);
    EXPECT_EQ(m.inp(0x64), 0x1C);
    EXPECT_EQ(m.inp(0x21), 0xB8);
    /* Nothing there: FFh, and writes go nowhere. */
    for(int port : {0x300, 0x3BA, 0x3D8, 0x3D9, 0x201}) EXPECT_EQ(m.inp((uint16_t)port), 0xFF) << port;
    m.out(0x300, 5);
    EXPECT_EQ(m.inp(0x300), 0xFF);
}

TEST(HwPorts, Ranges)
{
    HwMachine  m;
    rb_integer v;
    EXPECT_EQ(rbhw_inp(m.hw, -1, &v), RB_OK);
    EXPECT_EQ(v, 255);
    EXPECT_EQ(rbhw_inp(m.hw, 65535, &v), RB_OK);
    EXPECT_EQ(rbhw_out(m.hw, 65536, 1), RB_ERR_OVERFLOW);
    EXPECT_EQ(rbhw_out(m.hw, 0x80, 256), RB_OK);
    EXPECT_EQ(rbhw_wait(m.hw, 65536, 1, 0), RB_ERR_OVERFLOW);
}

TEST(HwPorts, WaitStopsOnCtrlBreak)
{
    HwMachine m;
    m.break_after = true;
    EXPECT_EQ(rbhw_wait(m.hw, 0x300, 0, 0), RBHW_BREAK);
    EXPECT_GE(m.break_calls, 1);
}

TEST(HwPorts, StickStrigAndPenWithoutDevices)
{
    HwMachine  m;
    rb_integer v;
    for(int i = 0; i < 4; i++)
    {
        ASSERT_EQ(rbhw_stick(m.hw, i, &v), RB_OK);
        EXPECT_EQ(v, 0);
    }
    for(int i = 0; i < 8; i++)
    {
        ASSERT_EQ(rbhw_strig(m.hw, i, &v), RB_OK);
        EXPECT_EQ(v, 0);
    }
    EXPECT_EQ(rbhw_stick(m.hw, 4, &v), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(rbhw_strig(m.hw, 8, &v), RB_ERR_ILLEGAL_FUNCTION_CALL);
    /* QBasic without a light pen: 0 for PEN(0) to PEN(5), 1 for the rows and columns. */
    const int pen[10] = {0, 0, 0, 0, 0, 0, 1, 1, 1, 1};
    for(int i = 0; i < 10; i++)
    {
        ASSERT_EQ(rbhw_pen(i, &v), RB_OK);
        EXPECT_EQ(v, pen[i]) << i;
    }
    EXPECT_EQ(rbhw_pen(10, &v), RB_ERR_ILLEGAL_FUNCTION_CALL);
}

TEST(HwPorts, Joystick)
{
    HwMachine  m;
    rb_integer v;
    m.joystick  = true;
    int axes[4] = {50, 120, 7, 200};
    memcpy(m.axes, axes, sizeof(axes));
    /* STICK(0) reads them all; STICK(1) to 3 give what it read. */
    ASSERT_EQ(rbhw_stick(m.hw, 0, &v), RB_OK);
    EXPECT_EQ(v, 50);
    m.axes[1] = 1;
    ASSERT_EQ(rbhw_stick(m.hw, 1, &v), RB_OK);
    EXPECT_EQ(v, 120);
    ASSERT_EQ(rbhw_stick(m.hw, 3, &v), RB_OK);
    EXPECT_EQ(v, 200);
    /* B's first button held: STRIG(3). Pressed since: STRIG(2), once. */
    m.buttons = 2;
    m.pressed = 2;
    ASSERT_EQ(rbhw_strig(m.hw, 3, &v), RB_OK);
    EXPECT_EQ(v, -1);
    ASSERT_EQ(rbhw_strig(m.hw, 1, &v), RB_OK);
    EXPECT_EQ(v, 0);
    ASSERT_EQ(rbhw_strig(m.hw, 2, &v), RB_OK);
    EXPECT_EQ(v, -1);
    ASSERT_EQ(rbhw_strig(m.hw, 2, &v), RB_OK);
    EXPECT_EQ(v, 0);
    /* ON STRIG's events keep their own count: B's press is still there for ON STRIG(2), once. */
    EXPECT_TRUE(rbhw_strig_event(m.hw, 2));
    EXPECT_FALSE(rbhw_strig_event(m.hw, 2));
    /* A's press, seen at a statement's mark. */
    m.pressed = 1;
    rbhw_poll(m.hw);
    EXPECT_TRUE(rbhw_strig_event(m.hw, 0));
    EXPECT_FALSE(rbhw_strig_event(m.hw, 0));
    EXPECT_FALSE(rbhw_strig_event(m.hw, 2));
    /* The port: buttons low when held, each axis's one-shot set for as many reads as its position. */
    m.out(0x201, 0);
    int count[4] = {0, 0, 0, 0};
    for(int n = 0; n < 300; n++)
    {
        int b = m.inp(0x201);
        EXPECT_EQ(b & 0xF0, 0xD0);
        for(int i = 0; i < 4; i++)
            if(b & (1 << i)) count[i]++;
    }
    EXPECT_EQ(count[0], 50);
    EXPECT_EQ(count[1], 1);
    EXPECT_EQ(count[2], 7);
    EXPECT_EQ(count[3], 200);
}