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
 * @file reconnect_tests.cpp
 * @brief Unit tests for how paired devices come back (drivers/bluetooth/reconnect.c): page scan with BR/EDR bonds,
 * which callers are answered, which advertisers are connected to (by address, identity address or IRK), the role
 * asked for, and the attempts' waits.
 *
 * The addresses and keys are made up, but for the IRK and prand of the specification's ah sample (volume 3, part H,
 * D.7), whose resolvable private address is 70:81:94:0D:FB:AA.
 */

#include <gtest/gtest.h>

#include <cstring>

#include "hci.h"
#include "reconnect.h"

namespace
{

const uint8_t controller[6] = {0x0A, 0x71, 0xDA, 0x7D, 0x1A, 0x00};
const uint8_t other[6]      = {0x0B, 0x71, 0xDA, 0x7D, 0x1A, 0x00};
const uint8_t keyboard[6]   = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
const uint8_t gamepad[6]    = {0x11, 0x12, 0x13, 0x14, 0x15, 0xC6};  ///< A static random address.
const uint8_t phone[6]      = {0x21, 0x22, 0x23, 0x24, 0x25, 0x26};  ///< Its identity, public.
const uint8_t rpa[6]        = {0xAA, 0xFB, 0x0D, 0x94, 0x81, 0x70};

// ec0234a357c8ad05341010a60a397d9b, least significant byte first.
const uint8_t irk[16] = {0x9B, 0x7D, 0x39, 0x0A, 0xA6, 0x10, 0x10, 0x34,
                         0x05, 0xAD, 0xC8, 0x57, 0xA3, 0x34, 0x02, 0xEC};

bt_bond bond(const uint8_t address[6], const uint8_t *with, uint8_t keys)
{
    bt_bond b{};

    std::memcpy(b.address, address, 6);
    std::memcpy(b.controller, with, 6);
    b.keys = keys;
    return b;
}

}  // namespace

TEST(BluetoothReconnect, PageScanWithBredrBonds)
{
    bt_bond bonds[2] = {bond(gamepad, controller, BT_BOND_LTK), bond(keyboard, other, BT_BOND_LINK_KEY)};

    // The BR/EDR bond is another controller's.
    EXPECT_EQ(bt_reconnect_scan_enable(bonds, 2, controller), BT_SCAN_NONE);
    EXPECT_EQ(bt_reconnect_scan_enable(bonds, 2, other), BT_SCAN_PAGE);
    EXPECT_EQ(bt_reconnect_scan_enable(bonds, 0, other), BT_SCAN_NONE);
}

TEST(BluetoothReconnect, OnlyPairedCallersAreAnswered)
{
    bt_bond bonds[2] = {bond(keyboard, controller, BT_BOND_LINK_KEY), bond(phone, controller, BT_BOND_LTK)};

    EXPECT_TRUE(bt_reconnect_accept(bonds, 2, controller, keyboard));
    EXPECT_FALSE(bt_reconnect_accept(bonds, 2, other, keyboard));
    // Paired over LE only: no link key to authenticate a call with.
    EXPECT_FALSE(bt_reconnect_accept(bonds, 2, controller, phone));
    EXPECT_FALSE(bt_reconnect_accept(bonds, 2, controller, gamepad));
}

TEST(BluetoothReconnect, LeScanWithLtks)
{
    bt_bond bonds[2] = {bond(keyboard, controller, BT_BOND_LINK_KEY), bond(phone, other, BT_BOND_LTK | BT_BOND_IRK)};

    EXPECT_FALSE(bt_reconnect_le_wanted(bonds, 2, controller));
    EXPECT_TRUE(bt_reconnect_le_wanted(bonds, 2, other));
}

TEST(BluetoothReconnect, AdvertisersByAddressIdentityAndIrk)
{
    bt_bond bonds[3] = {bond(keyboard, controller, BT_BOND_LINK_KEY), bond(gamepad, controller, BT_BOND_LTK),
                        bond(phone, controller, BT_BOND_LTK | BT_BOND_IRK | BT_BOND_IDENTITY)};

    bonds[1].random = true;
    std::memcpy(bonds[2].identity, phone, 6);
    std::memcpy(bonds[2].irk, irk, 16);

    // The static random address, as random only.
    EXPECT_EQ(bt_reconnect_advertiser(bonds, 3, controller, gamepad, true), 1);
    EXPECT_EQ(bt_reconnect_advertiser(bonds, 3, controller, gamepad, false), -1);
    // The phone by its identity address, and by a private address its IRK resolves.
    EXPECT_EQ(bt_reconnect_advertiser(bonds, 3, controller, phone, false), 2);
    EXPECT_EQ(bt_reconnect_advertiser(bonds, 3, controller, rpa, true), 2);
    EXPECT_EQ(bt_reconnect_advertiser(bonds, 3, other, rpa, true), -1);

    // A BR/EDR bond is not an advertiser, and another hash resolves to nobody.
    uint8_t wrong[6];

    std::memcpy(wrong, rpa, 6);
    wrong[0] ^= 1;
    EXPECT_EQ(bt_reconnect_advertiser(bonds, 3, controller, keyboard, false), -1);
    EXPECT_EQ(bt_reconnect_advertiser(bonds, 3, controller, wrong, true), -1);

    // An IRK without an LTK is no device to connect to: nothing would encrypt the link.
    bonds[2].keys = BT_BOND_IRK | BT_BOND_IDENTITY;
    EXPECT_EQ(bt_reconnect_advertiser(bonds, 3, controller, rpa, true), -1);
}

TEST(BluetoothReconnect, RoleAskedFor)
{
    EXPECT_EQ(bt_reconnect_role(true, 0), HCI_ROLE_PERIPHERAL);
    EXPECT_EQ(bt_reconnect_role(false, 2), HCI_ROLE_PERIPHERAL);
    EXPECT_EQ(bt_reconnect_role(true, 1), HCI_ROLE_CENTRAL);
}

TEST(BluetoothReconnect, AttemptsWaitLongerEachTime)
{
    bt_retry r{};

    EXPECT_TRUE(bt_retry_allowed(&r, 0));
    bt_retry_failed(&r, 1000);
    EXPECT_FALSE(bt_retry_allowed(&r, 2999));
    EXPECT_TRUE(bt_retry_allowed(&r, 3000));
    bt_retry_failed(&r, 3000);
    EXPECT_FALSE(bt_retry_allowed(&r, 6999));
    EXPECT_TRUE(bt_retry_allowed(&r, 7000));

    for(int i = 0; i < 20; i++) bt_retry_failed(&r, 10000);

    EXPECT_EQ(r.not_before, 10000u + BT_RETRY_MAX_MS);

    bt_retry_reset(&r);
    EXPECT_TRUE(bt_retry_allowed(&r, 0));
}