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
 * @file discover_tests.cpp
 * @brief Unit tests for what DOS64 says of itself while it can be found (drivers/bluetooth/discover.c): the local name,
 * the extended inquiry response, the advertising and scan response data, built byte for byte, and read back with the
 * scan's own parser of devices.c, as another host would read them.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "devices.h"
#include "discover.h"

namespace
{
using Bytes = std::vector<uint8_t>;
}

TEST(Discover, LocalName)
{
    uint8_t out[BT_LOCAL_NAME_SIZE];

    memset(out, 0xEE, sizeof(out));
    bt_discover_local_name("DOS64", out);
    EXPECT_EQ(Bytes(out, out + 6), (Bytes{'D', 'O', 'S', '6', '4', 0}));
    EXPECT_EQ(Bytes(out + 5, out + sizeof(out)), Bytes(sizeof(out) - 5, 0));

    // A name of 248 bytes fills it, with no NUL; a longer one is cut before a character that would not fit.
    std::string long_name(247, 'a');

    long_name += "\xC3\xA9";  // é: its first byte is the 248th.
    bt_discover_local_name(long_name.c_str(), out);
    EXPECT_EQ(out[246], 'a');
    EXPECT_EQ(out[247], 0);
}

TEST(Discover, ExtendedInquiryResponse)
{
    uint8_t out[BT_EIR_SIZE];

    ASSERT_EQ(bt_discover_eir("DOS64", out), 7u);
    EXPECT_EQ(Bytes(out, out + 7), (Bytes{6, BT_AD_COMPLETE_NAME, 'D', 'O', 'S', '6', '4'}));
    EXPECT_EQ(Bytes(out + 7, out + sizeof(out)), Bytes(sizeof(out) - 7, 0));

    // A name longer than 238 bytes is shortened.
    std::string name(300, 'x');

    ASSERT_EQ(bt_discover_eir(name.c_str(), out), 240u);
    EXPECT_EQ(out[0], 239);
    EXPECT_EQ(out[1], BT_AD_SHORT_NAME);

    // No name, nothing.
    EXPECT_EQ(bt_discover_eir("", out), 0u);
}

TEST(Discover, Advertising)
{
    uint8_t out[BT_ADVERTISING_SIZE];

    // Flags, appearance (0080h, a computer), the complete name.
    ASSERT_EQ(bt_discover_advertising("DOS64", true, out), 14u);
    EXPECT_EQ(Bytes(out, out + 14), (Bytes{2, BT_AD_FLAGS, 0x02, 3, BT_AD_APPEARANCE, 0x80, 0x00, 6,
                                           BT_AD_COMPLETE_NAME, 'D', 'O', 'S', '6', '4'}));
    EXPECT_EQ(Bytes(out + 14, out + sizeof(out)), Bytes(sizeof(out) - 14, 0));

    // A controller of LE alone says it has no BR/EDR.
    bt_discover_advertising("DOS64", false, out);
    EXPECT_EQ(out[2], 0x06);

    // 22 bytes of name fit whole; 23 are shortened to 22, cut before a character of two bytes when needed.
    ASSERT_EQ(bt_discover_advertising("abcdefghijklmnopqrstuv", true, out), 31u);
    EXPECT_EQ(out[8], BT_AD_COMPLETE_NAME);
    ASSERT_EQ(bt_discover_advertising("abcdefghijklmnopqrstuvw", true, out), 31u);
    EXPECT_EQ(out[7], 23);
    EXPECT_EQ(out[8], BT_AD_SHORT_NAME);
    ASSERT_EQ(bt_discover_advertising("abcdefghijklmnopqrstu\xC3\xA9", true, out), 30u);
    EXPECT_EQ(out[7], 22);
    EXPECT_EQ(out[8], BT_AD_SHORT_NAME);
}

TEST(Discover, ScanResponse)
{
    uint8_t out[BT_ADVERTISING_SIZE];

    ASSERT_EQ(bt_discover_scan_response("Natalia's PC", out), 14u);
    EXPECT_EQ(out[0], 13);
    EXPECT_EQ(out[1], BT_AD_COMPLETE_NAME);

    std::string name(40, 'n');

    ASSERT_EQ(bt_discover_scan_response(name.c_str(), out), 31u);
    EXPECT_EQ(out[1], BT_AD_SHORT_NAME);
}

TEST(Discover, AdvertisingParameters)
{
    uint8_t out[BT_ADVERTISING_PARAM];

    bt_discover_advertising_parameters(out);
    EXPECT_EQ(Bytes(out, out + sizeof(out)), (Bytes{0xA0, 0, 0xF0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7, 0}));
}

TEST(Discover, ReadBackByTheScan)
{
    // What a scan's own parser makes of DOS64's advertisement and extended inquiry response: the name, the appearance,
    // a computer.
    uint8_t  data[BT_EIR_SIZE];
    bt_heard heard{};
    size_t   length = bt_discover_advertising("DOS64", true, data);

    bt_parse_data(data, length, &heard);
    EXPECT_STREQ(heard.name, "DOS64");
    EXPECT_TRUE(heard.flags & BT_HEARD_NAME_COMPLETE);
    ASSERT_TRUE(heard.flags & BT_HEARD_APPEARANCE);
    EXPECT_EQ(heard.appearance, BT_DISCOVER_APPEARANCE);
    EXPECT_EQ(bt_kind(0, false, heard.appearance, true), DOS64_BLUETOOTH_KIND_COMPUTER);
    EXPECT_EQ(bt_kind(BT_DISCOVER_CLASS, true, 0, false), DOS64_BLUETOOTH_KIND_COMPUTER);

    heard  = bt_heard{};
    length = bt_discover_eir("Caf\xC3\xA9", data);
    bt_parse_data(data, length, &heard);
    EXPECT_STREQ(heard.name, "Caf\xC3\xA9");
}