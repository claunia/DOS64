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
 * @file xbox_tests.cpp
 * @brief Unit tests for the Xbox controllers' protocols (drivers/usb/xboxpad.c): Xbox 360 reports, and GIP's input,
 * Xbox button, announcement and acknowledgements.
 */

#include <gtest/gtest.h>

#include "xboxpad.h"

TEST(Xbox, Hat)
{
    EXPECT_EQ(xbox_hat(false, false, false, false), XBOX_HAT_CENTERED);
    EXPECT_EQ(xbox_hat(true, false, false, false), 0);
    EXPECT_EQ(xbox_hat(true, false, false, true), 1);
    EXPECT_EQ(xbox_hat(false, true, false, true), 3);
    EXPECT_EQ(xbox_hat(false, true, true, false), 5);
    EXPECT_EQ(xbox_hat(false, false, true, false), 6);
    EXPECT_EQ(xbox_hat(true, true, false, true), 2);  // Up and down cancel out.
}

TEST(Xbox, Xbox360Report)
{
    // Up and left on the pad, Start, the right stick pressed; A, LB and the Xbox button; the left trigger half,
    // the right one full; the left stick full right and full up, the right one full left and full down.
    const uint8_t report[20] = {
        0x00, 0x14, 0x01 | 0x04 | 0x10 | 0x80, 0x10 | 0x01 | 0x04, 0x80, 0xFF, 0xFF, 0x7F, 0xFF, 0x7F, 0x00, 0x80,
        0x00, 0x80};
    xbox_pad pad{};

    ASSERT_TRUE(xbox360_decode(report, sizeof(report), &pad));
    EXPECT_EQ(pad.hat, 7);
    EXPECT_EQ(pad.buttons, unsigned(XBOX_MENU | XBOX_RS | XBOX_A | XBOX_LB | XBOX_GUIDE));
    EXPECT_EQ(pad.axes[0], 32767);
    EXPECT_EQ(pad.axes[1], -32768);  // Up, turned over.
    EXPECT_EQ(pad.axes[2], -32768);
    EXPECT_EQ(pad.axes[3], 32767);  // Down.
    EXPECT_EQ(pad.axes[4], 0x80);
    EXPECT_EQ(pad.axes[5], 0xFF);
}

TEST(Xbox, Xbox360OtherMessages)
{
    // The LED's state (type 1) and the rumble's (type 3) are not input.
    const uint8_t led[3] = {0x01, 0x03, 0x06}, rumble[3] = {0x03, 0x03, 0x00};
    xbox_pad      pad{};

    EXPECT_FALSE(xbox360_decode(led, sizeof(led), &pad));
    EXPECT_FALSE(xbox360_decode(rumble, sizeof(rumble), &pad));
}

TEST(Xbox, Xbox360Led)
{
    uint8_t out[3];

    ASSERT_EQ(xbox360_led(1, out), 3u);
    EXPECT_EQ(out[0], 0x01);
    EXPECT_EQ(out[1], 0x03);
    EXPECT_EQ(out[2], 0x06);
}

TEST(Xbox, GipAnnounceTurnsOn)
{
    const uint8_t announce[] = {0x02, 0x20, 0x01, 0x1C, 0x7E, 0xED, 0x8B, 0x11, 0x22, 0x33};
    xbox_pad      pad{};
    uint8_t       sequence = 1, reply[GIP_REPLY_MAX];
    size_t        length;

    EXPECT_FALSE(gip_packet(announce, sizeof(announce), &pad, &sequence, reply, &length));
    ASSERT_EQ(length, 5u);

    const uint8_t on[] = {0x05, 0x20, 0x01, 0x01, 0x00};

    EXPECT_EQ(memcmp(reply, on, sizeof(on)), 0);
    EXPECT_EQ(sequence, 2);
}

TEST(Xbox, GipInput)
{
    // Menu and A, B; down and right on the pad, RB and the left stick pressed; the triggers at 1023 and 512; the
    // left stick full left and up, the right one at rest.
    const uint8_t input[18] = {0x20,
                               0x00,
                               0x05,
                               0x0E,
                               0x04 | 0x10 | 0x20,
                               0x02 | 0x08 | 0x20 | 0x40,
                               0xFF,
                               0x03,
                               0x00,
                               0x02,
                               0x00,
                               0x80,
                               0xFF,
                               0x7F,
                               0x00,
                               0x00,
                               0x00,
                               0x00};
    xbox_pad      pad{};
    uint8_t       sequence = 1, reply[GIP_REPLY_MAX];
    size_t        length;

    ASSERT_TRUE(gip_packet(input, sizeof(input), &pad, &sequence, reply, &length));
    EXPECT_EQ(length, 0u);
    EXPECT_EQ(pad.hat, 3);
    EXPECT_EQ(pad.buttons, unsigned(XBOX_MENU | XBOX_A | XBOX_B | XBOX_RB | XBOX_LS));
    EXPECT_EQ(pad.axes[4], 1023);
    EXPECT_EQ(pad.axes[5], 512);
    EXPECT_EQ(pad.axes[0], -32768);
    EXPECT_EQ(pad.axes[1], -32768);
    EXPECT_EQ(pad.axes[2], 0);
    EXPECT_EQ(pad.axes[3], -1);  // At rest, turned over.
}

TEST(Xbox, GipGuideIsAcknowledgedAndKept)
{
    const uint8_t guide[] = {0x07, 0x30, 0x09, 0x02, 0x01, 0x5B};
    xbox_pad      pad{};
    uint8_t       sequence = 1, reply[GIP_REPLY_MAX];
    size_t        length;

    ASSERT_TRUE(gip_packet(guide, sizeof(guide), &pad, &sequence, reply, &length));
    EXPECT_EQ(pad.buttons, unsigned(XBOX_GUIDE));
    ASSERT_EQ(length, 13u);

    const uint8_t expected[13] = {0x01, 0x20, 0x09, 0x09, 0x00, 0x07, 0x20, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00};

    EXPECT_EQ(memcmp(reply, expected, sizeof(expected)), 0);

    // An input report keeps the Xbox button held.
    const uint8_t input[18] = {0x20, 0x00, 0x06, 0x0E, 0x10};

    ASSERT_TRUE(gip_packet(input, sizeof(input), &pad, &sequence, reply, &length));
    EXPECT_EQ(pad.buttons, unsigned(XBOX_GUIDE | XBOX_A));

    const uint8_t released[] = {0x07, 0x20, 0x0A, 0x02, 0x00, 0x5B};

    ASSERT_TRUE(gip_packet(released, sizeof(released), &pad, &sequence, reply, &length));
    EXPECT_EQ(length, 0u);
    EXPECT_EQ(pad.buttons, unsigned(XBOX_A));
}

TEST(Xbox, GipShortMessagesIgnored)
{
    const uint8_t shortened[] = {0x20, 0x00, 0x01};
    xbox_pad      pad{};
    uint8_t       sequence = 1, reply[GIP_REPLY_MAX];
    size_t        length;

    EXPECT_FALSE(gip_packet(shortened, sizeof(shortened), &pad, &sequence, reply, &length));
    EXPECT_EQ(length, 0u);
}