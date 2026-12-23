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
 * @file hidsession_tests.cpp
 * @brief Unit tests for a BR/EDR HID device's session (drivers/bluetooth/hidsession.c): a device DOS64 connected to,
 * one that called and opened its channels, one that called and did not, a device without HID, and devices that go.
 */

#include <gtest/gtest.h>

#include "hidsession.h"

TEST(BluetoothHidSession, HostConnects)
{
    hid_session s;

    hids_init(&s, false);
    EXPECT_FALSE(hids_ready(&s));
    EXPECT_TRUE(hids_holds(&s));
    EXPECT_EQ(hids_encrypted(&s, 100), (uint32_t)HIDS_DO_QUERY);
    EXPECT_EQ(hids_encrypted(&s, 200), 0u);  // A key refresh changes nothing.
    EXPECT_EQ(hids_queried(&s, true, 300), (uint32_t)HIDS_DO_OPEN_CONTROL);
    EXPECT_EQ(hids_tick(&s, 400), 0u);  // The control channel is being opened.
    EXPECT_EQ(hids_opened(&s, false, 500), (uint32_t)HIDS_DO_OPEN_INTERRUPT);
    EXPECT_EQ(hids_opened(&s, true, 600), (uint32_t)HIDS_DO_ATTACH);
    EXPECT_TRUE(hids_ready(&s));
    EXPECT_EQ(hids_tick(&s, 100000), 0u);
}

TEST(BluetoothHidSession, DeviceCallsAndOpensItsChannels)
{
    hid_session s;

    hids_init(&s, true);

    // A keyboard that reconnects opens both channels as soon as it has authenticated.
    EXPECT_EQ(hids_opened(&s, false, 10), 0u);
    EXPECT_EQ(hids_opened(&s, true, 20), 0u);
    EXPECT_FALSE(hids_ready(&s));
    EXPECT_EQ(hids_encrypted(&s, 30), (uint32_t)HIDS_DO_QUERY);
    EXPECT_EQ(hids_queried(&s, true, 40), (uint32_t)HIDS_DO_ATTACH);
    EXPECT_TRUE(hids_ready(&s));
}

TEST(BluetoothHidSession, DeviceCallsAndOpensOneLate)
{
    hid_session s;

    hids_init(&s, true);
    hids_encrypted(&s, 0);
    EXPECT_EQ(hids_queried(&s, true, 1000), 0u);  // Waiting for the device.
    EXPECT_EQ(hids_opened(&s, false, 1500), 0u);
    EXPECT_EQ(hids_tick(&s, 1000 + HIDS_WAIT_MS - 1), 0u);
    EXPECT_EQ(hids_opened(&s, true, 2000), (uint32_t)HIDS_DO_ATTACH);
}

TEST(BluetoothHidSession, DeviceCallsButOpensNothing)
{
    hid_session s;

    hids_init(&s, true);
    hids_encrypted(&s, 0);
    EXPECT_EQ(hids_queried(&s, true, 1000), 0u);
    EXPECT_EQ(hids_tick(&s, 1000 + HIDS_WAIT_MS), (uint32_t)HIDS_DO_OPEN_CONTROL);
    EXPECT_EQ(hids_opened(&s, false, 5000), (uint32_t)HIDS_DO_OPEN_INTERRUPT);
    EXPECT_EQ(hids_opened(&s, true, 5100), (uint32_t)HIDS_DO_ATTACH);
}

TEST(BluetoothHidSession, NoHidRecord)
{
    hid_session s;

    // A device DOS64 connected to keeps its connection for whoever made it.
    hids_init(&s, false);
    hids_encrypted(&s, 0);
    EXPECT_EQ(hids_queried(&s, false, 10), 0u);
    EXPECT_FALSE(hids_holds(&s));

    // One that called, and opened a channel, is let go.
    hids_init(&s, true);
    hids_opened(&s, false, 0);
    hids_encrypted(&s, 0);
    EXPECT_EQ(hids_queried(&s, false, 10), (uint32_t)(HIDS_DO_CLOSE | HIDS_DO_DISCONNECT));
    EXPECT_FALSE(hids_holds(&s));
    EXPECT_EQ(hids_opened(&s, true, 20), 0u);
}

TEST(BluetoothHidSession, DeviceGoesAway)
{
    hid_session s;

    hids_init(&s, false);
    hids_encrypted(&s, 0);
    hids_queried(&s, true, 0);
    hids_opened(&s, false, 0);
    hids_opened(&s, true, 0);
    ASSERT_TRUE(hids_ready(&s));

    // The interrupt channel closes first: the keys go up, the control channel closes, the link goes.
    EXPECT_EQ(hids_closed(&s, true), (uint32_t)(HIDS_DO_DETACH | HIDS_DO_CLOSE | HIDS_DO_DISCONNECT));
    EXPECT_FALSE(hids_ready(&s));
    EXPECT_FALSE(hids_holds(&s));
    EXPECT_EQ(hids_closed(&s, false), 0u);
}

TEST(BluetoothHidSession, ChannelRefused)
{
    hid_session s;

    hids_init(&s, false);
    hids_encrypted(&s, 0);
    ASSERT_EQ(hids_queried(&s, true, 0), (uint32_t)HIDS_DO_OPEN_CONTROL);
    EXPECT_EQ(hids_closed(&s, false), (uint32_t)HIDS_DO_DISCONNECT);
    EXPECT_FALSE(hids_holds(&s));
}

TEST(BluetoothHidSession, ChannelsComeAndGoBeforeTheRecord)
{
    hid_session s;

    hids_init(&s, true);
    hids_opened(&s, false, 0);
    EXPECT_EQ(hids_closed(&s, false), 0u);
    EXPECT_TRUE(hids_holds(&s));
    hids_encrypted(&s, 0);
    EXPECT_EQ(hids_queried(&s, true, 100), 0u);
    EXPECT_EQ(hids_tick(&s, 100 + HIDS_WAIT_MS), (uint32_t)HIDS_DO_OPEN_CONTROL);
}