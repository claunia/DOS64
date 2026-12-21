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
 * @file saved_tests.cpp
 * @brief Tests of the networks NET saves in NET.CFG: NET JOIN /SAVE's and NET SCAN's network, saved in the section of
 * the card that joined it, saved again, and NET FORGET's.
 */

extern "C"
{
#include "wifi.h"
}

#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <string>

namespace
{
/** What NET JOIN /SAVE writes for the network the card joined. */
std::string Save(const std::string &text, const std::string &ssid, const std::string &passphrase, const char *driver,
                 unsigned number)
{
    wificfg_network network;

    if(!wifi_network_of(ssid.data(), ssid.size(), passphrase.c_str(), &network)) return "(cannot be saved)";

    size_t      length = 0;
    char       *saved  = wificfg_save(text.data(), text.size(), driver, number, &network, &length);
    std::string result(saved ? saved : "", saved ? length : 0);

    std::free(saved);
    return result;
}

std::string Forget(const std::string &text, const std::string &ssid, unsigned *removed)
{
    size_t length = 0;
    char  *left = wificfg_forget(text.data(), text.size(), reinterpret_cast<const uint8_t *>(ssid.data()), ssid.size(),
                                 removed, &length);
    std::string result(left ? left : "", left ? length : 0);

    std::free(left);
    return result;
}
}  // namespace

TEST(NetSaved, TakesWhatNetCfgCanWrite)
{
    wificfg_network network;

    EXPECT_TRUE(wifi_network_of("Caf\xC3\xA9 \"Central\"", 15, "pass; word", &network));
    EXPECT_EQ(15, network.ssid_length);
    EXPECT_EQ(10, network.passphrase_length);
    EXPECT_TRUE(wifi_network_of("Open", 4, "", &network));
    EXPECT_EQ(0, network.passphrase_length);

    EXPECT_FALSE(wifi_network_of("Tab\there", 8, "", &network));
    EXPECT_FALSE(wifi_network_of("Home", 4, "new\rline", &network));
    EXPECT_FALSE(wifi_network_of("", 0, "", &network));
    EXPECT_FALSE(wifi_network_of(std::string(33, 'x').c_str(), 33, "", &network));
    EXPECT_FALSE(wifi_network_of("Home", 4, std::string(65, 'p').c_str(), &network));
    EXPECT_EQ(0, network.passphrase_length);
}

TEST(NetSaved, JoinSaveAddsTheNetworkKeepingTheRest)
{
    const std::string netcfg = "Protocol TCPIP\r\n"
                               "    IP_Address DHCP\r\n"
                               "    Bind RTL8XXXU\r\n";

    std::string once = Save(netcfg, "Home", "correct horse", "RTL8XXXU", 1);

    EXPECT_EQ(netcfg + "\r\nWi-Fi\r\n    Network \"Home\" Passphrase \"correct horse\"\r\n", once);

    // Saved again with another passphrase: the same line changes.
    std::string twice = Save(once, "Home", "battery staple", "RTL8XXXU", 1);

    EXPECT_EQ(netcfg + "\r\nWi-Fi\r\n    Network \"Home\" Passphrase \"battery staple\"\r\n", twice);

    // Another network goes after it; an open one has no passphrase.
    EXPECT_EQ(netcfg +
                  "\r\nWi-Fi\r\n    Network \"Home\" Passphrase \"battery staple\"\r\n    Network \"Cafe; Free\"\r\n",
              Save(twice, "Cafe; Free", "", "IWX", 1));
    EXPECT_EQ("(cannot be saved)", Save(twice, "Bad\x01Name", "", "IWX", 1));
}

TEST(NetSaved, JoinSaveUsesTheSectionOfTheCard)
{
    const std::string netcfg = "Wi-Fi\n"
                               "    Bind RTW88 #2\n"
                               "    Network \"Lab\"\n";

    EXPECT_EQ("Wi-Fi\n    Bind RTW88 #2\n    Network \"Lab\"\n    Network \"Office\"\n",
              Save(netcfg, "Office", "", "RTW88", 2));
    EXPECT_EQ("Wi-Fi\n    Bind RTW88 #2\n    Network \"Lab\"\n\nWi-Fi\n    Network \"Office\"\n",
              Save(netcfg, "Office", "", "RTW88", 1));
}

TEST(NetSaved, ForgetTakesTheNetworkOut)
{
    unsigned    removed = 0;
    std::string netcfg  = "Protocol TCPIP\n"
                          "    IP_Address DHCP\n"
                          "\n"
                          "Wi-Fi\n"
                          "    Network \"Home\" Passphrase \"correct horse\"\n"
                          "    Network \"Office\"\n";

    EXPECT_EQ("Protocol TCPIP\n"
              "    IP_Address DHCP\n"
              "\n"
              "Wi-Fi\n"
              "    Network \"Office\"\n",
              Forget(netcfg, "Home", &removed));
    EXPECT_EQ(1u, removed);

    // The last one forgotten takes the section with it.
    EXPECT_EQ("Protocol TCPIP\n    IP_Address DHCP\n", Forget(Forget(netcfg, "Home", &removed), "Office", &removed));
    EXPECT_EQ(1u, removed);

    EXPECT_EQ(netcfg, Forget(netcfg, "Neighbour", &removed));
    EXPECT_EQ(0u, removed);
}