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
 * @file devices_tests.cpp
 * @brief Unit tests for the devices a Bluetooth controller heard (drivers/bluetooth/devices.c): entries merged by
 * address, names, the order by signal, and the kinds from classes of device and appearances. The addresses and names
 * are made up.
 */

#include <gtest/gtest.h>

#include <cstring>

#include "devices.h"

namespace
{
bt_heard heard(uint8_t last, uint8_t type, int8_t rssi)
{
    bt_heard h = {};

    for(int i = 0; i < 5; i++) h.address[i] = (uint8_t)(0x10 + i);

    h.address[5]   = last;
    h.address_type = type;
    h.rssi         = rssi;
    h.flags |= BT_HEARD_RSSI;
    return h;
}
}  // namespace

TEST(BluetoothDevices, Kinds)
{
    // Classes of device: a laptop, a smartphone, headphones, a loudspeaker, a keyboard, a mouse, a combo, a gamepad.
    EXPECT_EQ(bt_kind(0x5A020C, true, 0, false), DOS64_BLUETOOTH_KIND_PHONE);
    EXPECT_EQ(bt_kind(0x02010C, true, 0, false), DOS64_BLUETOOTH_KIND_COMPUTER);
    EXPECT_EQ(bt_kind(0x240418, true, 0, false), DOS64_BLUETOOTH_KIND_HEADSET);
    EXPECT_EQ(bt_kind(0x240414, true, 0, false), DOS64_BLUETOOTH_KIND_SPEAKER);
    EXPECT_EQ(bt_kind(0x002540, true, 0, false), DOS64_BLUETOOTH_KIND_KEYBOARD);
    EXPECT_EQ(bt_kind(0x002580, true, 0, false), DOS64_BLUETOOTH_KIND_MOUSE);
    EXPECT_EQ(bt_kind(0x0025C0, true, 0, false), DOS64_BLUETOOTH_KIND_COMBO);
    EXPECT_EQ(bt_kind(0x002508, true, 0, false), DOS64_BLUETOOTH_KIND_GAMEPAD);
    EXPECT_EQ(bt_kind(0x001F00, true, 0, false), DOS64_BLUETOOTH_KIND_UNKNOWN);
    EXPECT_EQ(bt_kind(0, false, 0, false), DOS64_BLUETOOTH_KIND_UNKNOWN);

    // Appearances: a keyboard, a mouse, a gamepad, earbuds, a watch, a tag; an unknown one leaves it to the class.
    EXPECT_EQ(bt_kind(0, false, 0x03C1, true), DOS64_BLUETOOTH_KIND_KEYBOARD);
    EXPECT_EQ(bt_kind(0, false, 0x03C2, true), DOS64_BLUETOOTH_KIND_MOUSE);
    EXPECT_EQ(bt_kind(0, false, 0x03C4, true), DOS64_BLUETOOTH_KIND_GAMEPAD);
    EXPECT_EQ(bt_kind(0, false, 0x0941, true), DOS64_BLUETOOTH_KIND_HEADSET);
    EXPECT_EQ(bt_kind(0, false, 0x00C0, true), DOS64_BLUETOOTH_KIND_WATCH);
    EXPECT_EQ(bt_kind(0, false, 0x0200, true), DOS64_BLUETOOTH_KIND_TAG);
    EXPECT_EQ(bt_kind(0x5A020C, true, 0x0000, true), DOS64_BLUETOOTH_KIND_PHONE);
}

TEST(BluetoothDevices, MergesByAddress)
{
    static bt_table t;

    t.count = 0;

    // A dual-mode device, heard over BR/EDR then over LE with its public address: one entry.
    bt_heard a = heard(0x01, BT_ADDRESS_BREDR, -60);

    a.flags |= BT_HEARD_CLASS | BT_HEARD_PAGE;
    a.device_class = 0x5A020C;
    a.clock_offset = 0x8123;
    EXPECT_EQ(bt_table_add(&t, &a, 100), 0);

    bt_heard b = heard(0x01, BT_ADDRESS_LE_PUBLIC, -50);

    b.flags |= BT_HEARD_NAME;
    std::strcpy(b.name, "Short");
    EXPECT_EQ(bt_table_add(&t, &b, 200), 0);
    ASSERT_EQ(t.count, 1);

    const bt_device *d = &t.devices[0];

    EXPECT_EQ(d->flags & (DOS64_BLUETOOTH_DEVICE_BREDR | DOS64_BLUETOOTH_DEVICE_LE),
              DOS64_BLUETOOTH_DEVICE_BREDR | DOS64_BLUETOOTH_DEVICE_LE);
    EXPECT_EQ(d->rssi, -50);
    EXPECT_EQ(d->kind, DOS64_BLUETOOTH_KIND_PHONE);
    EXPECT_TRUE(d->page_known);
    EXPECT_EQ(d->clock_offset, 0x8123);
    EXPECT_STREQ(d->name, "Short");
    EXPECT_FALSE(d->flags & DOS64_BLUETOOTH_DEVICE_FULL_NAME);

    // The whole name replaces the shortened one; a shortened one after it does not.
    bt_table_set_name(&t, 0, "Example Phone");
    b.flags &= ~BT_HEARD_RSSI;
    EXPECT_EQ(bt_table_add(&t, &b, 300), 0);
    EXPECT_STREQ(d->name, "Example Phone");
    EXPECT_EQ(d->rssi, -50);  // Kept: the report told none.

    // The same address, random: another device.
    bt_heard r = heard(0x01, BT_ADDRESS_LE_RANDOM, -70);

    EXPECT_EQ(bt_table_add(&t, &r, 400), 1);
    EXPECT_TRUE(t.devices[1].random);
    EXPECT_TRUE(t.devices[1].flags & DOS64_BLUETOOTH_DEVICE_RANDOM);
    EXPECT_EQ(bt_table_find(&t, r.address, true), 1);
    EXPECT_EQ(bt_table_find(&t, r.address, false), 0);
}

TEST(BluetoothDevices, OrderAndFullTable)
{
    static bt_table t;

    t.count = 0;

    bt_heard quiet = heard(0x01, BT_ADDRESS_LE_PUBLIC, 0);

    quiet.flags &= ~BT_HEARD_RSSI;
    bt_table_add(&t, &quiet, 10);

    bt_heard weak = heard(0x02, BT_ADDRESS_LE_PUBLIC, -90), strong = heard(0x03, BT_ADDRESS_BREDR, -40);

    bt_table_add(&t, &weak, 20);
    bt_table_add(&t, &strong, 30);

    int order[BT_DEVICES];

    ASSERT_EQ(bt_table_order(&t, order), 3);
    EXPECT_EQ(order[0], 2);
    EXPECT_EQ(order[1], 1);
    EXPECT_EQ(order[2], 0);

    // Full: the one heard longest ago makes room.
    for(int i = 3; i < BT_DEVICES; i++)
    {
        bt_heard h = heard((uint8_t)(0x10 + i), BT_ADDRESS_LE_RANDOM, -60);

        bt_table_add(&t, &h, 100 + (uint64_t)i);
    }

    ASSERT_EQ(t.count, BT_DEVICES);

    bt_heard late = heard(0xF0, BT_ADDRESS_BREDR, -30);

    EXPECT_EQ(bt_table_add(&t, &late, 1000), 0);
    EXPECT_EQ(t.count, BT_DEVICES);
    EXPECT_EQ(bt_table_find(&t, quiet.address, false), -1);
}