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
 * @file words_tests.cpp
 * @brief Tests of BLUETOOTH's words and lists: versions, makers, states, kinds, types and connections in words,
 * addresses written and read, signals, the lists of devices heard and paired, and the key bar's items under the mouse.
 */

extern "C"
{
#include "words.h"
}

#include <gtest/gtest.h>

#include <cstring>

namespace
{
dos64_bluetooth_device device(uint8_t last, uint16_t flags)
{
    dos64_bluetooth_device d{};

    const uint8_t address[6] = {0x00, 0x11, 0x22, 0x33, 0x44, last};

    memcpy(d.address, address, 6);
    d.flags  = flags;
    d.signal = DOS64_BLUETOOTH_NO_SIGNAL;
    return d;
}
}  // namespace

TEST(BluetoothWords, Versions)
{
    EXPECT_STREQ(bt_version_name(0), "1.0b");
    EXPECT_STREQ(bt_version_name(6), "4.0");
    EXPECT_STREQ(bt_version_name(13), "5.4");
    EXPECT_STREQ(bt_version_name(14), "6.0");
    EXPECT_STREQ(bt_version_name(15), "?");
}

TEST(BluetoothWords, Makers)
{
    EXPECT_STREQ(bt_manufacturer_name(10), "CSR");
    EXPECT_STREQ(bt_manufacturer_name(2), "Intel");
    EXPECT_STREQ(bt_manufacturer_name(93), "Realtek");
    EXPECT_EQ(bt_manufacturer_name(4242), nullptr);
}

TEST(BluetoothWords, StatesAndKinds)
{
    EXPECT_STREQ(bt_state_name(DOS64_BLUETOOTH_OFF), "Off");
    EXPECT_STREQ(bt_state_name(DOS64_BLUETOOTH_STARTING), "Starting");
    EXPECT_STREQ(bt_state_name(DOS64_BLUETOOTH_ON), "On");
    EXPECT_STREQ(bt_state_name(DOS64_BLUETOOTH_FAILED), "Failed");
    EXPECT_STREQ(bt_kind_name(DOS64_BLUETOOTH_KIND_UNKNOWN), "-");
    EXPECT_STREQ(bt_kind_name(DOS64_BLUETOOTH_KIND_HEADSET), "Headset");
    EXPECT_STREQ(bt_kind_name(DOS64_BLUETOOTH_KIND_OTHER), "Other");
    EXPECT_STREQ(bt_kind_name(200), "Other");
}

TEST(BluetoothWords, Types)
{
    EXPECT_STREQ(bt_type_name(DOS64_BLUETOOTH_DEVICE_BREDR), "BR/EDR");
    EXPECT_STREQ(bt_type_name(DOS64_BLUETOOTH_DEVICE_LE), "LE");
    EXPECT_STREQ(bt_type_name(DOS64_BLUETOOTH_DEVICE_LE | DOS64_BLUETOOTH_DEVICE_RANDOM), "LE random");
    EXPECT_STREQ(bt_type_name(DOS64_BLUETOOTH_DEVICE_BREDR | DOS64_BLUETOOTH_DEVICE_LE), "BR/EDR, LE");
}

TEST(BluetoothWords, Connections)
{
    EXPECT_STREQ(bt_connection_name(DOS64_BLUETOOTH_DEVICE_PAIRED), "Not connected");
    EXPECT_STREQ(bt_connection_name(DOS64_BLUETOOTH_DEVICE_CONNECTED), "Connected");
    EXPECT_STREQ(bt_connection_name(DOS64_BLUETOOTH_DEVICE_CONNECTED | DOS64_BLUETOOTH_DEVICE_ENCRYPTED),
                 "Connected, encrypted");
    EXPECT_STREQ(bt_failure_text(DOS64_BLUETOOTH_FAILURE_AUTHENTICATION), "the numbers or the passkey did not match");
    EXPECT_STREQ(bt_failure_text(DOS64_BLUETOOTH_FAILURE_NONE), "for no reason told");
}

TEST(BluetoothWords, Addresses)
{
    const uint8_t a[6] = {0x00, 0x1A, 0x7D, 0xDA, 0x71, 0x0B};
    char          text[BT_ADDRESS_TEXT];
    uint8_t       read[6];

    bt_address_text(a, text);
    EXPECT_STREQ(text, "00:1A:7D:DA:71:0B");
    ASSERT_TRUE(bt_parse_address(text, read));
    EXPECT_EQ(memcmp(read, a, 6), 0);
    ASSERT_TRUE(bt_parse_address("00-1a-7d-da-71-0b", read));
    EXPECT_EQ(memcmp(read, a, 6), 0);
    EXPECT_FALSE(bt_parse_address("00:1A:7D:DA:71", read));
    EXPECT_FALSE(bt_parse_address("00:1A:7D:DA:71:0B:", read));
    EXPECT_FALSE(bt_parse_address("00:1A:7D:DA:71:0G", read));
    EXPECT_FALSE(bt_parse_address("001A7DDA710B", read));
}

TEST(BluetoothWords, Signals)
{
    char text[16];

    bt_signal_text(-52, text, sizeof(text));
    EXPECT_STREQ(text, "-52 dBm");
    bt_signal_text(DOS64_BLUETOOTH_NO_SIGNAL, text, sizeof(text));
    EXPECT_STREQ(text, "-");
}

TEST(BluetoothWords, Battery)
{
    char                   text[8];
    dos64_bluetooth_device d = {};

    bt_battery_text(&d, text, sizeof(text));
    EXPECT_STREQ(text, "-");

    // The level holds only with its flag: 0 % is a level too.
    d.flags = DOS64_BLUETOOTH_DEVICE_BATTERY;
    bt_battery_text(&d, text, sizeof(text));
    EXPECT_STREQ(text, "0%");
    d.battery = 100;
    bt_battery_text(&d, text, sizeof(text));
    EXPECT_STREQ(text, "100%");
}

TEST(BluetoothWords, HeardAndPaired)
{
    const uint16_t         heard = DOS64_BLUETOOTH_DEVICE_HEARD, paired = DOS64_BLUETOOTH_DEVICE_PAIRED;
    dos64_bluetooth_device list[] = {device(1, heard), device(2, heard | paired), device(3, heard), device(4, paired)};
    unsigned               items[4];

    ASSERT_EQ(bt_pick(list, 4, BT_HEARD, items), 3u);
    EXPECT_EQ(items[0], 0u);
    EXPECT_EQ(items[1], 1u);
    EXPECT_EQ(items[2], 2u);
    ASSERT_EQ(bt_pick(list, 4, BT_PAIRED, items), 2u);
    EXPECT_EQ(items[0], 1u);
    EXPECT_EQ(items[1], 3u);
    EXPECT_EQ(bt_find(list, items, 2, list[3].address), 1);
    EXPECT_EQ(bt_find(list, items, 2, list[0].address), -1);
    EXPECT_EQ(bt_pick(list, 0, BT_HEARD, items), 0u);
}

TEST(BluetoothWords, BarItems)
{
    const char *const items[] = {"F1=Help", "S=Scan", "Esc=Exit"};

    // "F1=Help  S=Scan  Esc=Exit" from column 1.
    EXPECT_EQ(bt_bar_item(items, 3, 1, 0), -1);
    EXPECT_EQ(bt_bar_item(items, 3, 1, 1), 0);
    EXPECT_EQ(bt_bar_item(items, 3, 1, 7), 0);
    EXPECT_EQ(bt_bar_item(items, 3, 1, 8), -1);
    EXPECT_EQ(bt_bar_item(items, 3, 1, 10), 1);
    EXPECT_EQ(bt_bar_item(items, 3, 1, 15), 1);
    EXPECT_EQ(bt_bar_item(items, 3, 1, 18), 2);
    EXPECT_EQ(bt_bar_item(items, 3, 1, 25), 2);
    EXPECT_EQ(bt_bar_item(items, 3, 1, 26), -1);
}