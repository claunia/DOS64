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
 * @file keys_tests.cpp
 * @brief Unit tests for BLUETOOTH.INI and private addresses resolved (drivers/bluetooth/keys.c).
 *
 * The addresses, names and keys are made up, but for the IRK and prand of the specification's ah sample (volume 3,
 * part H, D.7).
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include <dos64/syscalls.h>

#include "keys.h"

namespace
{
const char *const sample = "; DOS64's paired Bluetooth devices, written as devices are paired and forgotten.\r\n"
                           "\r\n"
                           "[00:1A:7D:DA:71:13]\r\n"
                           "AddressType=Public\r\n"
                           "Controller=00:1A:7D:DA:71:0A\r\n"
                           "Name=Made-up Keyboard\r\n"
                           "Kind=Keyboard\r\n"
                           "LinkKey=00112233445566778899AABBCCDDEEFF\r\n"
                           "LinkKeyType=8\r\n"
                           "\r\n"
                           "[C3:11:22:33:44:55]\r\n"
                           "AddressType=Random\r\n"
                           "Controller=00:1A:7D:DA:71:0A\r\n"
                           "Name=Made-up Mouse\r\n"
                           "Kind=Mouse\r\n"
                           "LTK=0102030405060708090A0B0C0D0E0F10\r\n"
                           "EDIV=BEEF\r\n"
                           "Rand=1122334455667788\r\n"
                           "KeySize=16\r\n"
                           "Authenticated=No\r\n"
                           "SecureConnections=Yes\r\n"
                           "IRK=EC0234A357C8AD05341010A60A397D9B\r\n"
                           "IdentityAddress=C3:11:22:33:44:55\r\n"
                           "IdentityAddressType=Random\r\n";
}  // namespace

TEST(BluetoothKeys, Parse)
{
    bt_bond bonds[4];

    ASSERT_EQ(bt_keys_parse(sample, std::strlen(sample), bonds, 4), 2);

    const bt_bond &k          = bonds[0];
    const uint8_t  address[6] = {0x13, 0x71, 0xDA, 0x7D, 0x1A, 0x00};

    EXPECT_EQ(std::memcmp(k.address, address, 6), 0);
    EXPECT_FALSE(k.random);
    EXPECT_EQ(k.controller[0], 0x0A);
    EXPECT_STREQ(k.name, "Made-up Keyboard");
    EXPECT_EQ(k.kind, DOS64_BLUETOOTH_KIND_KEYBOARD);
    EXPECT_EQ(k.keys, BT_BOND_LINK_KEY);
    EXPECT_EQ(k.link_key[0], 0xFF);
    EXPECT_EQ(k.link_key[15], 0x00);
    EXPECT_EQ(k.link_key_type, 8);

    const bt_bond &m = bonds[1];

    EXPECT_TRUE(m.random);
    EXPECT_EQ(m.kind, DOS64_BLUETOOTH_KIND_MOUSE);
    EXPECT_EQ(m.keys, BT_BOND_LTK | BT_BOND_IRK | BT_BOND_IDENTITY);
    EXPECT_EQ(m.ltk[0], 0x10);
    EXPECT_EQ(m.ediv, 0xBEEF);
    EXPECT_EQ(m.rand[0], 0x88);
    EXPECT_EQ(m.rand[7], 0x11);
    EXPECT_EQ(m.key_size, 16);
    EXPECT_EQ(m.ltk_flags, BT_LTK_SECURE);
    EXPECT_EQ(m.irk[15], 0xEC);
    EXPECT_TRUE(m.identity_random);
}

TEST(BluetoothKeys, WriteReadsBack)
{
    bt_bond bonds[4], again[4];
    int     count = bt_keys_parse(sample, std::strlen(sample), bonds, 4);
    char    out[2048];
    size_t  length = bt_keys_write(bonds, count, out, sizeof(out));

    // What was read is written as it was.
    ASSERT_EQ(length, std::strlen(sample));
    EXPECT_EQ(std::string(out, length), sample);
    ASSERT_EQ(bt_keys_parse(out, length, again, 4), count);
    EXPECT_EQ(std::memcmp(bonds, again, sizeof(bt_bond) * (size_t)count), 0);

    // Too small a buffer: what fits is written, and the whole length is told.
    char small[16];
    EXPECT_EQ(bt_keys_write(bonds, count, small, sizeof(small)), length);
    EXPECT_EQ(std::memcmp(small, sample, sizeof(small)), 0);
}

TEST(BluetoothKeys, Tolerant)
{
    // LF alone, spaces, case, comments, unknown names, a bad key, a section without its controller, a bad address.
    const char *text = "# made by hand\n"
                       "[ 00:11:22:33:44:55 ]\n"
                       "  controller = 66:77:88:99:aa:bb  \n"
                       "kind=gamepad\n"
                       "Colour=Blue\n"
                       "LinkKey=0011\n"
                       "IRK=000102030405060708090A0B0C0D0E0F\n"
                       "[00:11:22:33:44:66]\n"
                       "Name=No controller\n"
                       "[00:11:22:33:44]\n"
                       "Controller=66:77:88:99:AA:BB\n"
                       "[01:02:03:04:05:06]\n"
                       "Controller=66:77:88:99:AA:BB";
    bt_bond     bonds[4];

    ASSERT_EQ(bt_keys_parse(text, std::strlen(text), bonds, 4), 2);
    EXPECT_EQ(bonds[0].address[0], 0x55);
    EXPECT_EQ(bonds[0].controller[0], 0xBB);
    EXPECT_EQ(bonds[0].kind, DOS64_BLUETOOTH_KIND_GAMEPAD);
    EXPECT_EQ(bonds[0].keys, BT_BOND_IRK);
    EXPECT_EQ(bonds[1].address[0], 0x06);

    // No more than asked for.
    EXPECT_EQ(bt_keys_parse(text, std::strlen(text), bonds, 1), 1);
    EXPECT_EQ(bt_keys_parse("", 0, bonds, 4), 0);
}

TEST(BluetoothKeys, FindAndResolve)
{
    bt_bond bonds[4];
    int     count = bt_keys_parse(sample, std::strlen(sample), bonds, 4);

    const uint8_t controller[6] = {0x0A, 0x71, 0xDA, 0x7D, 0x1A, 0x00};
    const uint8_t other[6]      = {0x0B, 0x71, 0xDA, 0x7D, 0x1A, 0x00};

    EXPECT_EQ(bt_keys_find(bonds, count, controller, bonds[0].address), 0);
    EXPECT_EQ(bt_keys_find(bonds, count, nullptr, bonds[1].address), 1);
    EXPECT_EQ(bt_keys_find(bonds, count, other, bonds[0].address), -1);

    // D.7: ah(IRK, 0x708194) = 0x0dfbaa, so 70:81:94:0D:FB:AA (prand's top bits 01) is the mouse.
    const uint8_t rpa[6] = {0xAA, 0xFB, 0x0D, 0x94, 0x81, 0x70};
    EXPECT_TRUE(bt_address_resolvable(rpa));
    EXPECT_EQ(bt_keys_resolve(bonds, count, controller, rpa), 1);
    EXPECT_EQ(bt_keys_resolve(bonds, count, nullptr, rpa), 1);
    EXPECT_EQ(bt_keys_resolve(bonds, count, other, rpa), -1);

    // Another hash, or a static address, resolves to nobody.
    uint8_t wrong[6];
    std::memcpy(wrong, rpa, 6);
    wrong[0] ^= 1;
    EXPECT_EQ(bt_keys_resolve(bonds, count, controller, wrong), -1);
    EXPECT_FALSE(bt_address_resolvable(bonds[1].address));
    EXPECT_EQ(bt_keys_resolve(bonds, count, controller, bonds[1].address), -1);
}

TEST(BluetoothKeys, KindNames)
{
    EXPECT_STREQ(bt_kind_name(DOS64_BLUETOOTH_KIND_HEADSET), "Headset");
    EXPECT_STREQ(bt_kind_name(200), "Unknown");
}