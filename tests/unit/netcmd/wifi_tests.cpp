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
 * @file wifi_tests.cpp
 * @brief Tests of NET's Wi-Fi words and lists: security in words, networks grouped by name, signal bars, bands, the
 * passphrase's check, the list's lines and heading, and a join's phases, failures and exit codes.
 */

extern "C"
{
#include "wifi.h"
}

#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <string>

namespace
{
constexpr unsigned WPA2 = DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_PSK;

dos64_wifi_network network(const char *ssid, int signal, unsigned security = WPA2, unsigned channel = 6,
                           unsigned mhz = 2437, uint8_t last = 1)
{
    dos64_wifi_network n;

    memset(&n, 0, sizeof(n));
    n.ssid_length = (uint8_t)strlen(ssid);
    memcpy(n.ssid, ssid, n.ssid_length);
    n.signal   = (int8_t)signal;
    n.security = (uint16_t)security;
    n.channel  = (uint8_t)channel;
    n.mhz      = (uint16_t)mhz;
    n.bssid[5] = last;
    return n;
}

std::string line_of(const wifi_entry &entry, bool joined = false)
{
    char line[128];

    wifi_line(&entry, joined, '#', '.', line, sizeof(line));
    return line;
}
}  // namespace

TEST(NetWifi, SecurityInWords)
{
    EXPECT_STREQ(wifi_security_name(0), "Open");
    EXPECT_STREQ(wifi_security_name(DOS64_WIFI_SECURITY_WEP), "WEP");
    EXPECT_STREQ(wifi_security_name(DOS64_WIFI_SECURITY_WPA | DOS64_WIFI_SECURITY_PSK), "WPA");
    EXPECT_STREQ(wifi_security_name(WPA2), "WPA2");
    EXPECT_STREQ(wifi_security_name(WPA2 | DOS64_WIFI_SECURITY_WPA), "WPA2");
    EXPECT_STREQ(wifi_security_name(WPA2 | DOS64_WIFI_SECURITY_SAE), "WPA2/WPA3");
    EXPECT_STREQ(wifi_security_name(DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_SAE), "WPA3");
    EXPECT_STREQ(wifi_security_name(DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_ENTERPRISE), "Enterprise");
    EXPECT_STREQ(wifi_security_name(DOS64_WIFI_SECURITY_WPA | DOS64_WIFI_SECURITY_ENTERPRISE), "Enterprise");
}

TEST(NetWifi, JoinsOpenWpa2AndWpa3PersonalOnly)
{
    EXPECT_TRUE(wifi_joinable(0));
    EXPECT_TRUE(wifi_joinable(WPA2));
    EXPECT_TRUE(wifi_joinable(WPA2 | DOS64_WIFI_SECURITY_SAE));
    EXPECT_TRUE(wifi_joinable(DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_SAE));
    EXPECT_FALSE(wifi_joinable(DOS64_WIFI_SECURITY_WEP));
    EXPECT_FALSE(wifi_joinable(DOS64_WIFI_SECURITY_WPA | DOS64_WIFI_SECURITY_PSK));
    EXPECT_FALSE(wifi_joinable(DOS64_WIFI_SECURITY_RSN));
    EXPECT_FALSE(wifi_joinable(DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_ENTERPRISE));
    EXPECT_FALSE(wifi_joinable(WPA2 | DOS64_WIFI_SECURITY_ENTERPRISE));
}

TEST(NetWifi, NamesShownPrintable)
{
    char out[33];

    wifi_name("Caf\xC3\xA9", 5, out);
    EXPECT_STREQ(out, "Caf??");

    wifi_name("", 0, out);
    EXPECT_STREQ(out, "(hidden)");

    wifi_name("0123456789abcdef0123456789abcdef", 32, out);
    EXPECT_STREQ(out, "0123456789abcdef0123456789abcdef");
}

TEST(NetWifi, GroupsByNameStrongestFirst)
{
    dos64_wifi_network heard[] = {
        network("Home", -70, WPA2, 1, 2412, 1),  network("Office", -60, 0, 36, 5180, 2),
        network("Home", -50, WPA2, 44, 5220, 3), network("", -40, WPA2, 11, 2462, 4),
        network("", -80, 0, 6, 2437, 5),         network("Home", -90, WPA2, 6, 2437, 6),
    };
    wifi_entry entries[8];
    unsigned   count = wifi_group(heard, 6, entries, 8);

    ASSERT_EQ(count, 4u);

    // The hidden one at -40 dBm, Home's strongest at -50, Office, and the other hidden one.
    EXPECT_EQ(entries[0].network.ssid_length, 0);
    EXPECT_EQ(entries[0].network.bssid[5], 4);
    EXPECT_TRUE(wifi_is_named(&entries[1], "Home", 4));
    EXPECT_EQ(entries[1].network.bssid[5], 3);
    EXPECT_EQ(entries[1].network.signal, -50);
    EXPECT_EQ(entries[1].access_points, 3u);
    EXPECT_TRUE(wifi_is_named(&entries[2], "Office", 6));
    EXPECT_EQ(entries[2].access_points, 1u);
    EXPECT_EQ(entries[3].network.bssid[5], 5);

    EXPECT_EQ(wifi_find(entries, count, "Office", 6), 2);
    EXPECT_EQ(wifi_find(entries, count, "office", 6), -1);
    EXPECT_EQ(wifi_find(entries, count, "", 0), -1);
}

TEST(NetWifi, GroupsNoMoreThanItHasRoomFor)
{
    dos64_wifi_network heard[] = {network("A", -50), network("B", -60), network("C", -70), network("A", -40)};
    wifi_entry         entries[2];

    ASSERT_EQ(wifi_group(heard, 4, entries, 2), 2u);
    EXPECT_TRUE(wifi_is_named(&entries[0], "A", 1));
    EXPECT_EQ(entries[0].access_points, 2u);
    EXPECT_EQ(entries[0].network.signal, -40);
    EXPECT_TRUE(wifi_is_named(&entries[1], "B", 1));
}

TEST(NetWifi, GroupsEveryNetworkAnInterfaceKeeps)
{
    // As many access points as an interface keeps, 256, each of its own name: NET has room for each.
    static dos64_wifi_network heard[DOS64_WIFI_NETWORKS_MAX];
    static wifi_entry         entries[DOS64_WIFI_NETWORKS_MAX];

    ASSERT_GE(DOS64_WIFI_NETWORKS_MAX, 256);

    for(unsigned i = 0; i < DOS64_WIFI_NETWORKS_MAX; i++)
    {
        char name[16];

        snprintf(name, sizeof(name), "Net%u", i);
        heard[i] = network(name, int8_t(-30 - int(i % 60)), WPA2, 1, 2412, uint8_t(i));
    }

    ASSERT_EQ(wifi_group(heard, DOS64_WIFI_NETWORKS_MAX, entries, DOS64_WIFI_NETWORKS_MAX),
              unsigned(DOS64_WIFI_NETWORKS_MAX));
    EXPECT_EQ(entries[0].network.signal, -30);
    EXPECT_EQ(entries[DOS64_WIFI_NETWORKS_MAX - 1].network.signal, -89);
    EXPECT_EQ(wifi_find(entries, DOS64_WIFI_NETWORKS_MAX, "Net255", 6) >= 0, true);

    for(unsigned i = 1; i < DOS64_WIFI_NETWORKS_MAX; i++)
        ASSERT_GE(entries[i - 1].network.signal, entries[i].network.signal) << i;
}

TEST(NetWifi, SignalBars)
{
    EXPECT_EQ(wifi_bars(-30), 4u);
    EXPECT_EQ(wifi_bars(-55), 4u);
    EXPECT_EQ(wifi_bars(-56), 3u);
    EXPECT_EQ(wifi_bars(-67), 3u);
    EXPECT_EQ(wifi_bars(-75), 2u);
    EXPECT_EQ(wifi_bars(-85), 1u);
    EXPECT_EQ(wifi_bars(-86), 0u);
    EXPECT_EQ(wifi_bars(DOS64_WIFI_NO_SIGNAL), 0u);
}

TEST(NetWifi, Bands)
{
    EXPECT_STREQ(wifi_band(2412), "2.4 GHz");
    EXPECT_STREQ(wifi_band(2484), "2.4 GHz");
    EXPECT_STREQ(wifi_band(5180), "5 GHz");
    EXPECT_STREQ(wifi_band(5885), "5 GHz");
    EXPECT_STREQ(wifi_band(5955), "6 GHz");
}

TEST(NetWifi, Passphrases)
{
    EXPECT_FALSE(wifi_passphrase_valid(""));
    EXPECT_FALSE(wifi_passphrase_valid("1234567"));
    EXPECT_TRUE(wifi_passphrase_valid("12345678"));
    EXPECT_TRUE(wifi_passphrase_valid("correct horse battery staple"));
    EXPECT_TRUE(wifi_passphrase_valid(std::string(63, 'x').c_str()));
    EXPECT_FALSE(wifi_passphrase_valid(std::string(64, 'x').c_str()));
    EXPECT_TRUE(wifi_passphrase_valid(std::string(64, 'a').c_str()));
    EXPECT_TRUE(wifi_passphrase_valid(std::string(64, 'F').c_str()));
    EXPECT_FALSE(wifi_passphrase_valid(std::string(65, 'a').c_str()));
    EXPECT_FALSE(wifi_passphrase_valid("password\t1"));
    EXPECT_FALSE(wifi_passphrase_valid("contrase\xC3\xB1"
                                       "a"));
}

TEST(NetWifi, PassphrasesOfWpa3)
{
    const unsigned wpa3 = DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_SAE;

    // WPA3 alone, SAE: 1 to 64 characters, any but control characters.
    EXPECT_TRUE(wifi_passphrase_fits("abc", wpa3));
    EXPECT_TRUE(wifi_passphrase_fits(std::string(64, 'x').c_str(), wpa3));
    EXPECT_TRUE(wifi_passphrase_fits("contrase\xC3\xB1"
                                     "a",
                                     wpa3));
    EXPECT_FALSE(wifi_passphrase_fits("", wpa3));
    EXPECT_FALSE(wifi_passphrase_fits(std::string(65, 'x').c_str(), wpa3));
    EXPECT_FALSE(wifi_passphrase_fits("tab\there", wpa3));
    EXPECT_STREQ(wifi_passphrase_rule(wpa3), "1 to 64 characters.");

    // With PSK too, or WPA2 alone: WPA2's rule.
    EXPECT_FALSE(wifi_passphrase_fits("abc", WPA2 | DOS64_WIFI_SECURITY_SAE));
    EXPECT_TRUE(wifi_passphrase_fits("12345678", WPA2 | DOS64_WIFI_SECURITY_SAE));
    EXPECT_FALSE(wifi_passphrase_fits("abc", WPA2));
    EXPECT_STREQ(wifi_passphrase_rule(WPA2), "8 to 63 characters, or 64 hex digits.");
}

TEST(NetWifi, Lines)
{
    wifi_entry entry = {network("Claunia.com", -45, WPA2 | DOS64_WIFI_SECURITY_SAE, 36, 5180), 2};

    EXPECT_EQ(line_of(entry, true), "* Claunia.com                      ####  -45 dBm WPA2/WPA3   36 5 GHz");
    EXPECT_EQ(line_of(entry).size(), (size_t)WIFI_LINE_WIDTH - 2);

    wifi_entry weak = {network("Cafe", -80, 0, 1, 2412), 1};

    EXPECT_EQ(line_of(weak), "  Cafe                             #...  -80 dBm Open         1 2.4 GHz");
    EXPECT_EQ(line_of(weak).size(), (size_t)WIFI_LINE_WIDTH);

    wifi_entry hidden = {network("", DOS64_WIFI_NO_SIGNAL, DOS64_WIFI_SECURITY_WEP, 165, 5825), 1};

    EXPECT_EQ(line_of(hidden), "  (hidden)                         ....        ? WEP        165 5 GHz");

    // A 6 GHz access point only a neighbour report named: neither its signal nor its security is known yet.
    wifi_entry reported = {network("Claunia.com", DOS64_WIFI_NO_SIGNAL, 0, 85, 6375), 1};

    reported.network.flags = DOS64_WIFI_NETWORK_REPORTED;
    EXPECT_EQ(line_of(reported), "  Claunia.com                      ....        ? ?           85 6 GHz");
    EXPECT_EQ(line_of(reported).size(), (size_t)WIFI_LINE_WIDTH - 2);
}

TEST(NetWifi, HeadingOverItsColumns)
{
    wifi_entry  entry = {network("Claunia.com", -45, WPA2, 36, 5180), 1};
    std::string line  = line_of(entry);
    char        heading[128];

    wifi_heading(heading, sizeof(heading), 0, false);

    std::string h = heading;

    EXPECT_EQ(h.find("Network"), line.find("Claunia.com"));
    EXPECT_EQ(h.find("Signal"), line.find("#"));
    EXPECT_EQ(h.find("Security"), line.find("WPA2"));
    EXPECT_EQ(h.find("Ch"), line.find("36"));
    EXPECT_EQ(h.find("Band"), line.find("5 GHz"));

    // In the dialog, two cells in from the list's edge, with the letter that goes to the list; '&' takes no cell.
    wifi_heading(heading, sizeof(heading), 2, true);
    h = heading;
    EXPECT_EQ(h.find("&Network"), line.find("Claunia.com") + 2);
    EXPECT_EQ(h.find("Signal") - 1, line.find("#") + 2);
}

TEST(NetWifi, Addresses)
{
    char out[16];

    wifi_ipv4(0xC0A80114, out);
    EXPECT_STREQ(out, "192.168.1.20");
    wifi_ipv4(0xFFFFFFFF, out);
    EXPECT_STREQ(out, "255.255.255.255");
}

TEST(NetWifi, Phases)
{
    EXPECT_EQ(wifi_phase_of(DOS64_WIFI_STATE_SEARCHING, false, 0, 0), WIFI_PHASE_SEARCHING);
    EXPECT_EQ(wifi_phase_of(DOS64_WIFI_STATE_AUTHENTICATING, false, 100, 0), WIFI_PHASE_AUTHENTICATING);
    EXPECT_EQ(wifi_phase_of(DOS64_WIFI_STATE_ASSOCIATING, false, 100, 0), WIFI_PHASE_ASSOCIATING);
    EXPECT_EQ(wifi_phase_of(DOS64_WIFI_STATE_HANDSHAKE, false, 100, 0), WIFI_PHASE_HANDSHAKE);
    EXPECT_EQ(wifi_phase_of(DOS64_WIFI_STATE_HANDSHAKE, false, WIFI_JOIN_MS, 0), WIFI_PHASE_TIMED_OUT);
    EXPECT_EQ(wifi_phase_of(DOS64_WIFI_STATE_CONNECTED, false, WIFI_JOIN_MS + 5000, 100), WIFI_PHASE_ADDRESS);
    EXPECT_EQ(wifi_phase_of(DOS64_WIFI_STATE_CONNECTED, true, 1000, 100), WIFI_PHASE_DONE);
    EXPECT_EQ(wifi_phase_of(DOS64_WIFI_STATE_CONNECTED, false, 1000, WIFI_DHCP_MS), WIFI_PHASE_NO_ADDRESS);
    EXPECT_EQ(wifi_phase_of(DOS64_WIFI_STATE_FAILED, false, 100, 0), WIFI_PHASE_FAILED);
    EXPECT_EQ(wifi_phase_of(DOS64_WIFI_STATE_DISCONNECTED, false, 100, 0), WIFI_PHASE_STOPPED);

    EXPECT_STREQ(wifi_phase_text(WIFI_PHASE_HANDSHAKE), "Checking the passphrase...");
    EXPECT_STREQ(wifi_phase_text(WIFI_PHASE_ADDRESS), "Getting an address from DHCP...");
}

TEST(NetWifi, FailuresInWords)
{
    char text[160];

    wifi_failure_text(DOS64_WIFI_FAIL_WRONG_PASSPHRASE, 0, 0, text, sizeof(text));
    EXPECT_STREQ(text, "The passphrase is wrong.");

    wifi_failure_text(DOS64_WIFI_FAIL_REFUSED, 17, 0, text, sizeof(text));
    EXPECT_STREQ(text, "The access point refused the connection, with status 17.");

    wifi_failure_text(DOS64_WIFI_FAIL_DEAUTHENTICATED, 0, 15, text, sizeof(text));
    EXPECT_STREQ(text, "The access point ended the connection, with reason 15.");

    wifi_failure_text(DOS64_WIFI_FAIL_NOT_FOUND, 0, 0, text, sizeof(text));
    EXPECT_NE(std::string(text).find("not found"), std::string::npos);

    wifi_failure_text(200, 0, 0, text, sizeof(text));
    EXPECT_STREQ(text, "The join failed.");
}

TEST(NetWifi, ExitCodes)
{
    EXPECT_EQ(wifi_exit_code(WIFI_PHASE_DONE, 0), 0);
    EXPECT_EQ(wifi_exit_code(WIFI_PHASE_FAILED, DOS64_WIFI_FAIL_NOT_FOUND), 2);
    EXPECT_EQ(wifi_exit_code(WIFI_PHASE_FAILED, DOS64_WIFI_FAIL_REFUSED), 2);
    EXPECT_EQ(wifi_exit_code(WIFI_PHASE_FAILED, DOS64_WIFI_FAIL_WRONG_PASSPHRASE), 3);
    EXPECT_EQ(wifi_exit_code(WIFI_PHASE_FAILED, DOS64_WIFI_FAIL_UNSUPPORTED), 4);
    EXPECT_EQ(wifi_exit_code(WIFI_PHASE_NO_ADDRESS, 0), 5);
    EXPECT_EQ(wifi_exit_code(WIFI_PHASE_TIMED_OUT, 0), 2);
    EXPECT_EQ(wifi_exit_code(WIFI_PHASE_STOPPED, 0), 2);
}

TEST(NetWifi, Wipes)
{
    char secret[16] = "passphrase";

    wifi_wipe(secret, sizeof(secret));

    for(char c : secret) EXPECT_EQ(c, 0);
}