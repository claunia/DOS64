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
 * @file addr_tests.cpp
 * @brief Tests of lib/net's IPv4 and MAC addresses as text.
 */

#include <gtest/gtest.h>

#include <cstring>

#include "net/addr.h"

namespace
{
bool ParseIpv4(const char *text, uint32_t *address) { return net_parse_ipv4(text, std::strlen(text), address); }

bool ParseMac(const char *text, uint8_t mac[6]) { return net_parse_mac(text, std::strlen(text), mac); }
}  // namespace

TEST(NetAddr, ParsesIpv4)
{
    uint32_t address = 0;

    ASSERT_TRUE(ParseIpv4("10.0.2.15", &address));
    EXPECT_EQ(0x0A00020Fu, address);
    ASSERT_TRUE(ParseIpv4("255.255.255.255", &address));
    EXPECT_EQ(0xFFFFFFFFu, address);
    ASSERT_TRUE(ParseIpv4("0.0.0.0", &address));
    EXPECT_EQ(0u, address);
}

TEST(NetAddr, RefusesBadIpv4)
{
    uint32_t address = 7;

    for(const char *bad : {"", "10.0.2", "10.0.2.15.1", "256.0.0.1", "10..2.15", "10.0.2.15 ", "a.b.c.d", "1000.0.0.1",
                           "10.0.2.-1"})
        EXPECT_FALSE(ParseIpv4(bad, &address)) << bad;

    EXPECT_EQ(7u, address);
}

TEST(NetAddr, FormatsIpv4)
{
    char buffer[NET_IPV4_TEXT];

    EXPECT_STREQ("10.0.2.15", net_format_ipv4(0x0A00020F, buffer));
    EXPECT_STREQ("255.255.255.255", net_format_ipv4(0xFFFFFFFF, buffer));
    EXPECT_STREQ("0.0.0.0", net_format_ipv4(0, buffer));
    EXPECT_STREQ("192.168.100.1", net_format_ipv4(0xC0A86401, buffer));
}

TEST(NetAddr, ParsesMacWithAndWithoutSeparators)
{
    const uint8_t expected[6] = {0x52, 0x54, 0x00, 0x12, 0x34, 0xAB};
    uint8_t       mac[6];

    for(const char *text : {"525400ab", "52:54:00:12:34:ab", "52-54-00-12-34-AB", "5254001234Ab"})
    {
        if(std::strlen(text) == 8)
        {
            EXPECT_FALSE(ParseMac(text, mac));
            continue;
        }

        ASSERT_TRUE(ParseMac(text, mac)) << text;
        EXPECT_EQ(0, std::memcmp(expected, mac, 6)) << text;
    }
}

TEST(NetAddr, RefusesBadMac)
{
    uint8_t mac[6];

    for(const char *bad : {"", "52:54:00:12:34", "52:54-00:12:34:56", "52:5400:12:34:56", "5254001234567", "52540012345G",
                           "52:54:00:12:34:56:"})
        EXPECT_FALSE(ParseMac(bad, mac)) << bad;
}

TEST(NetAddr, FormatsMac)
{
    const uint8_t mac[6] = {0x52, 0x54, 0x00, 0x12, 0x34, 0xAB};
    char          buffer[NET_MAC_TEXT];

    EXPECT_STREQ("52:54:00:12:34:AB", net_format_mac(mac, buffer));
}

TEST(NetAddr, ChecksNetmasks)
{
    EXPECT_TRUE(net_netmask_valid(0xFFFFFF00));
    EXPECT_TRUE(net_netmask_valid(0xFFFFFFFF));
    EXPECT_TRUE(net_netmask_valid(0));
    EXPECT_TRUE(net_netmask_valid(0xFFFE0000));
    EXPECT_FALSE(net_netmask_valid(0xFF00FF00));
    EXPECT_FALSE(net_netmask_valid(0x00FFFFFF));
}
