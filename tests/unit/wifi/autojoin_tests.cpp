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
 * @file autojoin_tests.cpp
 * @brief Tests of the networks NET.CFG saves for a Wi-Fi adapter, and of the one the 802.11 layer joins next.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "net/autojoin.h"
#include "wifi_test.h"

namespace
{
netcfg Config(const std::string &text)
{
    netcfg config;

    EXPECT_EQ(0u, netcfg_parse(text.data(), text.size(), &config, nullptr, nullptr));
    return config;
}

void Hear(wifi_bss_table &table, const std::string &ssid, int8_t signal)
{
    wifi_bss &b = table.entries[table.count++];

    b = wifi_bss{};
    std::memcpy(b.ssid, ssid.data(), ssid.size());
    b.ssid_length = static_cast<uint8_t>(ssid.size());
    b.bssid[5]    = static_cast<uint8_t>(table.count);
    b.signal      = signal;
    b.channel     = 6;
}

std::string Ssid(const wificfg_network &n)
{ return std::string(reinterpret_cast<const char *>(n.ssid), n.ssid_length); }

const std::string text = "Protocol TCPIP\r\n"
                         "    IP_Address DHCP\r\n"
                         "Wi-Fi\r\n"
                         "    Network \"Office\" Passphrase \"office pass\"\r\n"
                         "    Network \"Home\" Passphrase \"correct horse\" ; mine\r\n"
                         "    Network \"Cafe; \"\"Free\"\"\"\r\n"
                         "Wi-Fi\r\n"
                         "    Bind IWX\r\n"
                         "    Network \"Laptop only\"\r\n";
}  // namespace

TEST(WifiAutojoin, TakesTheSectionOfTheAdapter)
{
    netcfg          config = Config(text);
    wificfg_network networks[NETCFG_MAX_WIFI];

    ASSERT_EQ(3u, wifi_autojoin_networks(&config, "RTL8XXXU", 1, networks, NETCFG_MAX_WIFI));
    EXPECT_EQ("Office", Ssid(networks[0]));
    EXPECT_EQ("Home", Ssid(networks[1]));
    EXPECT_STREQ("correct horse", networks[1].passphrase);
    EXPECT_EQ("Cafe; \"Free\"", Ssid(networks[2]));
    EXPECT_EQ(0, networks[2].passphrase_length);

    ASSERT_EQ(1u, wifi_autojoin_networks(&config, "iwx", 1, networks, NETCFG_MAX_WIFI));
    EXPECT_EQ("Laptop only", Ssid(networks[0]));

    // The second IWX has no section of its own: the one for every adapter.
    EXPECT_EQ(3u, wifi_autojoin_networks(&config, "IWX", 2, networks, NETCFG_MAX_WIFI));

    netcfg none = Config("Protocol TCPIP\n    IP_Address DHCP\n");

    EXPECT_EQ(0u, wifi_autojoin_networks(&none, "RTL8XXXU", 1, networks, NETCFG_MAX_WIFI));
}

TEST(WifiAutojoin, JoinsTheFirstHeardInTheFilesOrder)
{
    netcfg          config = Config(text);
    wificfg_network networks[NETCFG_MAX_WIFI];
    unsigned        count = wifi_autojoin_networks(&config, "RTL8XXXU", 1, networks, NETCFG_MAX_WIFI);
    bss_table       table;

    // The strongest is not first: NET.CFG's order is the user's.
    Hear(table, "Cafe; \"Free\"", -40);
    Hear(table, "Neighbour", -45);
    Hear(table, "Home", -70);

    EXPECT_EQ(1, wifi_autojoin_choose(networks, count, 0, &table));

    // Home failed: the next heard; then none is left.
    EXPECT_EQ(2, wifi_autojoin_choose(networks, count, 1u << 1, &table));
    EXPECT_EQ(-1, wifi_autojoin_choose(networks, count, 1u << 1 | 1u << 2, &table));

    // Office comes in range.
    Hear(table, "Office", -80);
    EXPECT_EQ(0, wifi_autojoin_choose(networks, count, 0, &table));
}

TEST(WifiAutojoin, NoneHeard)
{
    netcfg          config = Config(text);
    wificfg_network networks[NETCFG_MAX_WIFI];
    unsigned        count = wifi_autojoin_networks(&config, "RTL8XXXU", 1, networks, NETCFG_MAX_WIFI);
    bss_table       table;

    EXPECT_EQ(-1, wifi_autojoin_choose(networks, count, 0, &table));

    // Names are bytes: another case is another network.
    Hear(table, "HOME", -50);
    EXPECT_EQ(-1, wifi_autojoin_choose(networks, count, 0, &table));
    EXPECT_EQ(-1, wifi_autojoin_choose(networks, 0, 0, &table));
}