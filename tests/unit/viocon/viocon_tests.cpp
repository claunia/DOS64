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
 * @file viocon_tests.cpp
 * @brief Tests of VIOCON.SYS's ports: the names of their devices, their rings and the control messages.
 */

#include <cstring>

#include <gtest/gtest.h>

extern "C"
{
#include "port.h"
}

TEST(VioconTest, ParsesAControlMessageWithItsName)
{
    const uint8_t  message[] = {1, 0, 0, 0, 7, 0, 1, 0, 'o', 'r', 'g', '.', 'q', 'e', 'm', 'u', 0};
    viocon_control m;

    ASSERT_TRUE(viocon_control_parse(message, sizeof(message), &m));
    EXPECT_EQ(m.id, 1u);
    EXPECT_EQ(m.event, VIOCON_PORT_NAME);
    EXPECT_EQ(m.value, 1);
    EXPECT_EQ(std::string(m.name, m.name_length), "org.qemu");
}

TEST(VioconTest, ANameWithoutItsZeroEndsWithTheBuffer)
{
    const uint8_t  message[] = {2, 0, 0, 0, 7, 0, 1, 0, 'a', 'b'};
    viocon_control m;

    ASSERT_TRUE(viocon_control_parse(message, sizeof(message), &m));
    EXPECT_EQ(std::string(m.name, m.name_length), "ab");
}

TEST(VioconTest, RefusesAShortMessage)
{
    const uint8_t  message[] = {1, 0, 0, 0, 7, 0, 1};
    viocon_control m;

    EXPECT_FALSE(viocon_control_parse(message, sizeof(message), &m));
}

TEST(VioconTest, MakesAControlMessage)
{
    uint8_t buffer[VIOCON_CONTROL_SIZE];

    viocon_control_make(buffer, 0x01020304, VIOCON_PORT_OPEN, 1);

    const uint8_t expected[] = {4, 3, 2, 1, 6, 0, 1, 0};

    EXPECT_EQ(std::memcmp(buffer, expected, sizeof(expected)), 0);
}

TEST(VioconTest, NamesTheGuestAgentsPortQemuga)
{
    char device[9];

    ASSERT_TRUE(viocon_device_name(1, VIOCON_AGENT_PORT, std::strlen(VIOCON_AGENT_PORT), device));
    EXPECT_STREQ(device, "QEMUGA$");
}

TEST(VioconTest, NamesOtherPortsByTheirNumber)
{
    char device[9];

    ASSERT_TRUE(viocon_device_name(0, nullptr, 0, device));
    EXPECT_STREQ(device, "VCOM0");
    ASSERT_TRUE(viocon_device_name(3, "com.redhat.spice.0", 18, device));
    EXPECT_STREQ(device, "VCOM3");
    ASSERT_TRUE(viocon_device_name(42, "org.qemu.guest_agent.1", 22, device));
    EXPECT_STREQ(device, "VCOM42");
    EXPECT_FALSE(viocon_device_name(100, nullptr, 0, device));
}

TEST(VioconTest, ANameThatOnlyStartsAsTheAgentsIsNotIt)
{
    char device[9];

    ASSERT_TRUE(viocon_device_name(2, VIOCON_AGENT_PORT, 10, device));
    EXPECT_STREQ(device, "VCOM2");
}

TEST(VioconTest, TheRingTakesOnlyWhatFitsAndWrapsAround)
{
    uint8_t     data[8];
    viocon_ring ring;
    uint8_t     out[8];

    viocon_ring_init(&ring, data, sizeof(data));
    EXPECT_TRUE(viocon_ring_put(&ring, (const uint8_t *)"abcdef", 6));
    EXPECT_FALSE(viocon_ring_put(&ring, (const uint8_t *)"xyz", 3));
    EXPECT_EQ(viocon_ring_room(&ring), 2u);
    EXPECT_EQ(viocon_ring_get(&ring, out, 4), 4u);
    EXPECT_EQ(std::memcmp(out, "abcd", 4), 0);
    EXPECT_TRUE(viocon_ring_put(&ring, (const uint8_t *)"ghijkl", 6));
    EXPECT_EQ(viocon_ring_count(&ring), 8u);
    EXPECT_EQ(viocon_ring_get(&ring, out, 8), 8u);
    EXPECT_EQ(std::memcmp(out, "efghijkl", 8), 0);
    EXPECT_EQ(viocon_ring_get(&ring, out, 8), 0u);
}