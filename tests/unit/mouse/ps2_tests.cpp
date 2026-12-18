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
 * @file ps2_tests.cpp
 * @brief Unit tests for decoding PS/2 mouse packets.
 */

#include <gtest/gtest.h>

#include "dev/mouse_state.h"
#include "dev/ps2_packet.h"

namespace
{

/** Feeds @p bytes at @p now; the number of packets decoded, the last in @p packet. */
int feed(mouse_ps2 *decoder, std::initializer_list<uint8_t> bytes, mouse_packet *packet, uint64_t now = 1000)
{
    int packets = 0;

    for(uint8_t byte : bytes)
        if(mouse_ps2_byte(decoder, byte, now, packet)) packets++;

    return packets;
}

}  // namespace

TEST(MousePs2, StandardPacket)
{
    mouse_ps2    decoder;
    mouse_packet packet{};

    mouse_ps2_init(&decoder, MOUSE_PS2_STANDARD);

    // Left button, 5 right, 3 up.
    ASSERT_EQ(feed(&decoder, {0x09, 5, 3}, &packet), 1);
    EXPECT_EQ(packet.buttons, MOUSE_LEFT);
    EXPECT_EQ(packet.dx, 5);
    EXPECT_EQ(packet.dy, -3);
    EXPECT_EQ(packet.dz, 0);

    // Right and middle, 2 left, 4 down: both signs set.
    ASSERT_EQ(feed(&decoder, {0x3E, 0xFE, 0xFC}, &packet), 1);
    EXPECT_EQ(packet.buttons, MOUSE_RIGHT | MOUSE_MIDDLE);
    EXPECT_EQ(packet.dx, -2);
    EXPECT_EQ(packet.dy, 4);
}

TEST(MousePs2, OverflowIsNoMovement)
{
    mouse_ps2    decoder;
    mouse_packet packet{};

    mouse_ps2_init(&decoder, MOUSE_PS2_STANDARD);
    ASSERT_EQ(feed(&decoder, {0xC9, 0x80, 0x80}, &packet), 1);
    EXPECT_EQ(packet.buttons, MOUSE_LEFT);
    EXPECT_EQ(packet.dx, 0);
    EXPECT_EQ(packet.dy, 0);
}

TEST(MousePs2, IntelliMouseWheel)
{
    mouse_ps2    decoder;
    mouse_packet packet{};

    mouse_ps2_init(&decoder, MOUSE_PS2_INTELLIMOUSE);
    EXPECT_EQ(feed(&decoder, {0x08, 0, 0}, &packet), 0);
    ASSERT_EQ(feed(&decoder, {0xFF}, &packet), 1);
    EXPECT_EQ(packet.dz, -1);

    ASSERT_EQ(feed(&decoder, {0x08, 0, 0, 0x02}, &packet), 1);
    EXPECT_EQ(packet.dz, 2);
}

TEST(MousePs2, ExplorerButtons)
{
    mouse_ps2    decoder;
    mouse_packet packet{};

    mouse_ps2_init(&decoder, MOUSE_PS2_EXPLORER);

    // Wheel one step away from the user, and button 4.
    ASSERT_EQ(feed(&decoder, {0x08, 0, 0, 0x1F}, &packet), 1);
    EXPECT_EQ(packet.dz, -1);
    EXPECT_EQ(packet.buttons, MOUSE_BUTTON4);

    ASSERT_EQ(feed(&decoder, {0x0C, 0, 0, 0x21}, &packet), 1);
    EXPECT_EQ(packet.dz, 1);
    EXPECT_EQ(packet.buttons, MOUSE_MIDDLE | MOUSE_BUTTON5);
}

TEST(MousePs2, DropsBytesThatCannotStartAPacket)
{
    mouse_ps2    decoder;
    mouse_packet packet{};

    mouse_ps2_init(&decoder, MOUSE_PS2_STANDARD);

    // The tail of a packet whose start was lost, then a whole one.
    ASSERT_EQ(feed(&decoder, {0x05, 0x03, 0x08, 1, 2}, &packet), 1);
    EXPECT_EQ(packet.dx, 1);
    EXPECT_EQ(packet.dy, -2);
    EXPECT_EQ(decoder.dropped, 2u);
}

TEST(MousePs2, StartsAgainAfterAGap)
{
    mouse_ps2    decoder;
    mouse_packet packet{};

    mouse_ps2_init(&decoder, MOUSE_PS2_STANDARD);

    // Two bytes of a packet, then a long wait: the third byte that came was the first of the next packet.
    EXPECT_EQ(feed(&decoder, {0x08, 7}, &packet, 1000), 0);
    ASSERT_EQ(feed(&decoder, {0x09, 1, 1}, &packet, 1000 + MOUSE_PS2_GAP + 1), 1);
    EXPECT_EQ(packet.buttons, MOUSE_LEFT);
    EXPECT_EQ(packet.dx, 1);
    EXPECT_EQ(packet.dy, -1);
}