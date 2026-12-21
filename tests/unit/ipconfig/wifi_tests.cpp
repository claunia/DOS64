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
 * @brief Tests of IPCONFIG's lines and of a wireless adapter's Wi-Fi side: joined, joining, failed and disconnected.
 */

#include <gtest/gtest.h>

#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

extern "C"
{
#include "wifi.h"
}

namespace
{
void Collect(void *context, const char *line) { static_cast<std::vector<std::string> *>(context)->push_back(line); }

dos64_wifi_interface Card(int32_t net_index)
{
    dos64_wifi_interface w{};

    w.size = sizeof(w);
    std::strcpy(w.name, "wlan0");
    std::strcpy(w.driver, "RTL8XXXU");
    const uint8_t mac[6] = {0x00, 0xE0, 0x4C, 0x81, 0x88, 0x01};
    std::memcpy(w.mac, mac, 6);
    w.net_index = net_index;
    w.networks  = 5;
    w.scans     = 2;
    w.rx_frames = 5120;
    w.tx_frames = 1342;
    w.tx_errors = 3;
    return w;
}

dos64_wifi_state Connected()
{
    dos64_wifi_state s{};

    s.size                 = sizeof(s);
    s.state                = DOS64_WIFI_STATE_CONNECTED;
    const uint8_t bssid[6] = {0x60, 0xA4, 0xB7, 0x11, 0x22, 0x33};
    std::memcpy(s.bssid, bssid, 6);
    std::strcpy(s.ssid, "Claunia.com");
    s.ssid_length    = 11;
    s.channel        = 6;
    s.mhz            = 2437;
    s.signal         = -52;
    s.security       = DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_PSK;
    s.rate           = 48;
    s.net_index      = 1;
    s.connected_ms   = 3905000;
    s.rx_data        = 1234;
    s.tx_data        = 987;
    s.rx_dropped     = 12;
    s.decrypt_errors = 1;
    s.replays        = 0;
    return s;
}

std::vector<std::string> Joined(bool all)
{
    std::vector<std::string> lines;
    auto                     card  = Card(1);
    auto                     state = Connected();

    ipconfig_wifi_joined(&card, &state, all, Collect, &lines);
    return lines;
}

std::vector<std::string> Disconnected(const dos64_wifi_state &state, bool all)
{
    std::vector<std::string> lines;
    auto                     card = Card(-1);

    ipconfig_wifi_disconnected(&card, &state, all, Collect, &lines);
    return lines;
}

std::string Signal(int dbm)
{
    char out[32];

    ipconfig_signal(dbm, out, sizeof(out));
    return out;
}

std::string For(uint32_t ms)
{
    char out[40];

    ipconfig_connected_for(ms, out, sizeof(out));
    return out;
}
}  // namespace

TEST(IpconfigWifi, LinesUpTheValues)
{
    char line[96];

    ipconfig_line(line, sizeof(line), "IP Address", "192.168.1.37");
    EXPECT_STREQ("        IP Address. . . . . . . . . . . . . : 192.168.1.37", line);
    ipconfig_line(line, sizeof(line), "Connection-specific DNS Suffix", "");
    EXPECT_STREQ("        Connection-specific DNS Suffix. . . : ", line);
}

TEST(IpconfigWifi, ShowsTheNetworkJoined)
{
    EXPECT_EQ((std::vector<std::string>{
                  "        Wi-Fi Interface . . . . . . . . . . : wlan0, RTL8XXXU",
                  "        Network (SSID). . . . . . . . . . . : Claunia.com",
                  "        Channel . . . . . . . . . . . . . . : 6 (2.4 GHz)",
                  "        Signal. . . . . . . . . . . . . . . : -52 dBm (excellent)",
                  "        Security. . . . . . . . . . . . . . : WPA2-Personal",
                  "        Data Rate . . . . . . . . . . . . . : 24 Mbit/s",
                  "        Connected For . . . . . . . . . . . : 1 hour 5 minutes",
              }),
              Joined(false));
}

TEST(IpconfigWifi, AllAddsTheAccessPointAndTheCounters)
{
    EXPECT_EQ((std::vector<std::string>{
                  "        Wi-Fi Interface . . . . . . . . . . : wlan0, RTL8XXXU",
                  "        Network (SSID). . . . . . . . . . . : Claunia.com",
                  "        Access Point (BSSID). . . . . . . . : 60-A4-B7-11-22-33",
                  "        Channel . . . . . . . . . . . . . . : 6 (2.4 GHz, 2437 MHz)",
                  "        Signal. . . . . . . . . . . . . . . : -52 dBm (excellent)",
                  "        Security. . . . . . . . . . . . . . : WPA2-Personal",
                  "        Data Rate . . . . . . . . . . . . . : 24 Mbit/s",
                  "        Connected For . . . . . . . . . . . : 1 hour 5 minutes",
              }),
              Joined(true));

    std::vector<std::string> lines;
    auto                     card  = Card(1);
    auto                     state = Connected();

    ipconfig_wifi_counters(&card, &state, Collect, &lines);
    EXPECT_EQ((std::vector<std::string>{
                  "        802.11 Frames . . . . . . . . . . . : 5120 in, 1342 out, 3 unsent",
                  "        Data Frames . . . . . . . . . . . . : 1234 in, 987 out, 12 dropped",
                  "        Frames Refused. . . . . . . . . . . : 1 not decrypted, 0 replayed",
              }),
              lines);
}

TEST(IpconfigWifi, ShowsACardNotJoinedAsDisconnected)
{
    dos64_wifi_state state{};

    state.net_index = -1;
    EXPECT_EQ((std::vector<std::string>{
                  "",
                  "Wireless LAN adapter wlan0:",
                  "",
                  "        Media State . . . . . . . . . . . . : Media disconnected",
                  "        Wi-Fi State . . . . . . . . . . . . : Not joined to a network",
                  "        Wi-Fi Interface . . . . . . . . . . : wlan0, RTL8XXXU",
              }),
              Disconnected(state, false));

    EXPECT_EQ((std::vector<std::string>{
                  "",
                  "Wireless LAN adapter wlan0:",
                  "",
                  "        Media State . . . . . . . . . . . . : Media disconnected",
                  "        Wi-Fi State . . . . . . . . . . . . : Not joined to a network",
                  "        Description . . . . . . . . . . . . : RTL8XXXU Wi-Fi card",
                  "        Physical Address. . . . . . . . . . : 00-E0-4C-81-88-01",
                  "        Networks Heard. . . . . . . . . . . : 5, in 2 scans",
                  "        802.11 Frames . . . . . . . . . . . : 5120 in, 1342 out, 3 unsent",
              }),
              Disconnected(state, true));
}

TEST(IpconfigWifi, ShowsWhereAJoinIs)
{
    dos64_wifi_state state{};

    state.net_index = -1;
    state.state     = DOS64_WIFI_STATE_SEARCHING;
    std::strcpy(state.ssid, "Home");
    state.ssid_length = 4;

    auto lines = Disconnected(state, false);

    ASSERT_EQ(7u, lines.size());
    EXPECT_EQ("        Wi-Fi State . . . . . . . . . . . . : Searching for the network", lines[4]);
    EXPECT_EQ("        Network (SSID). . . . . . . . . . . : Home", lines[5]);

    state.state = DOS64_WIFI_STATE_AUTHENTICATING;
    EXPECT_STREQ("Authenticating", ipconfig_wifi_state(&state));
    state.state = DOS64_WIFI_STATE_ASSOCIATING;
    EXPECT_STREQ("Associating", ipconfig_wifi_state(&state));
    state.state = DOS64_WIFI_STATE_HANDSHAKE;
    EXPECT_STREQ("Checking the passphrase", ipconfig_wifi_state(&state));
}

TEST(IpconfigWifi, SaysWhyAJoinFailed)
{
    dos64_wifi_state state{};

    state.net_index = -1;
    state.state     = DOS64_WIFI_STATE_FAILED;
    state.failure   = DOS64_WIFI_FAIL_WRONG_PASSPHRASE;
    std::strcpy(state.ssid, "Caf\xC3\xA9");
    state.ssid_length = 5;

    EXPECT_EQ((std::vector<std::string>{
                  "",
                  "Wireless LAN adapter wlan0:",
                  "",
                  "        Media State . . . . . . . . . . . . : Media disconnected",
                  "        Wi-Fi State . . . . . . . . . . . . : Join failed",
                  "        Reason. . . . . . . . . . . . . . . : Wrong passphrase",
                  "        Network (SSID). . . . . . . . . . . : Caf??",
                  "        Wi-Fi Interface . . . . . . . . . . : wlan0, RTL8XXXU",
              }),
              Disconnected(state, false));

    char why[40];

    state.failure = DOS64_WIFI_FAIL_DEAUTHENTICATED;
    state.reason  = 15;
    EXPECT_STREQ("Connection ended", ipconfig_wifi_state(&state));
    ipconfig_wifi_reason(&state, why, sizeof(why));
    EXPECT_STREQ("Deauthenticated, reason 15", why);

    state.failure = DOS64_WIFI_FAIL_REFUSED;
    state.status  = 17;
    EXPECT_STREQ("Join failed", ipconfig_wifi_state(&state));
    ipconfig_wifi_reason(&state, why, sizeof(why));
    EXPECT_STREQ("Refused, status 17", why);

    // Every reason fits in the 33 columns left of 79.
    for(unsigned failure = DOS64_WIFI_FAIL_NOT_FOUND; failure <= DOS64_WIFI_FAIL_DEVICE; failure++)
    {
        state.failure = static_cast<uint8_t>(failure);
        state.status = state.reason = 65535;
        ipconfig_wifi_reason(&state, why, sizeof(why));
        EXPECT_LE(std::strlen(why), 33u) << why;
        EXPECT_GT(std::strlen(why), 0u);
    }

    state.state = DOS64_WIFI_STATE_CONNECTED;
    ipconfig_wifi_reason(&state, why, sizeof(why));
    EXPECT_STREQ("", why);
}

TEST(IpconfigWifi, WordsAndNumbers)
{
    EXPECT_STREQ("Open", ipconfig_security(0));
    EXPECT_STREQ("WPA2-Personal", ipconfig_security(DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_PSK));
    EXPECT_STREQ("WPA3-Personal", ipconfig_security(DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_SAE));
    EXPECT_STREQ("WPA-Personal", ipconfig_security(DOS64_WIFI_SECURITY_WPA | DOS64_WIFI_SECURITY_PSK));
    EXPECT_STREQ("Enterprise", ipconfig_security(DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_ENTERPRISE));

    EXPECT_EQ("Unknown", Signal(DOS64_WIFI_NO_SIGNAL));
    EXPECT_EQ("-60 dBm (good)", Signal(-60));
    EXPECT_EQ("-70 dBm (fair)", Signal(-70));
    EXPECT_EQ("-88 dBm (weak)", Signal(-88));

    char out[40];

    ipconfig_channel(36, 5180, 0, false, out, sizeof(out));
    EXPECT_STREQ("36 (5 GHz)", out);
    ipconfig_channel(5, 5975, 20, true, out, sizeof(out));
    EXPECT_STREQ("5 (6 GHz, 5975 MHz)", out);
    ipconfig_rate(5500, out, sizeof(out));
    EXPECT_STREQ("5.5 Mbit/s", out);
    ipconfig_rate(54000, out, sizeof(out));
    EXPECT_STREQ("54 Mbit/s", out);
    ipconfig_rate(72200, out, sizeof(out));
    EXPECT_STREQ("72.2 Mbit/s", out);
    ipconfig_rate(433333, out, sizeof(out));
    EXPECT_STREQ("433.3 Mbit/s", out);

    // The connection's rate, as exact as the kernel tells it: legacy, 802.11n's, 802.11ax's on a wide channel.
    dos64_wifi_state r = Connected();

    ipconfig_link_rate(&r, out, sizeof(out));
    EXPECT_STREQ("24 Mbit/s", out);

    char line[96];

    r.rate_kbps = 144400;
    r.mcs       = 15;
    r.link      = DOS64_WIFI_LINK_HT | DOS64_WIFI_LINK_DEVICE_RATE | DOS64_WIFI_LINK_SHORT_GI;
    ipconfig_link_rate(&r, line, sizeof(line));
    EXPECT_STREQ("144.4 Mbit/s, MCS 15", line);
    ASSERT_TRUE(ipconfig_streams(&r, line, sizeof(line)));
    EXPECT_STREQ("2", line);
    ASSERT_TRUE(ipconfig_guard_interval(&r, line, sizeof(line)));
    EXPECT_STREQ("0.4 us (short)", line);

    r.rate_kbps = 286765;
    r.mcs       = 11;
    r.nss       = 2;
    r.gi        = 0;
    r.width     = 20;
    r.link      = DOS64_WIFI_LINK_HE | DOS64_WIFI_LINK_DEVICE_RATE;
    ipconfig_link_rate(&r, line, sizeof(line));
    EXPECT_STREQ("286.8 Mbit/s, HE-MCS 11", line);
    ASSERT_TRUE(ipconfig_guard_interval(&r, line, sizeof(line)));
    EXPECT_STREQ("0.8 us", line);

    r.rate_kbps = 2401961;
    r.width     = 160;
    ipconfig_link_rate(&r, line, sizeof(line));
    EXPECT_STREQ("2402 Mbit/s, HE-MCS 11", line);
    EXPECT_EQ(ipconfig_width(&r), 160u);
    ipconfig_channel(85, 6375, ipconfig_width(&r), true, line, sizeof(line));
    EXPECT_STREQ("85 (6 GHz, 6375 MHz, 160 MHz)", line);
    ipconfig_channel(1, 2412, 40, false, line, sizeof(line));
    EXPECT_STREQ("1 (2.4 GHz, 40 MHz)", line);

    // The regulatory country: its letters, the world's, or nothing from a kernel that does not tell.
    auto card = Card(1);

    ipconfig_country(&card, line, sizeof(line));
    EXPECT_STREQ("", line);
    card.country[0] = 'E';
    card.country[1] = 'S';
    ipconfig_country(&card, line, sizeof(line));
    EXPECT_STREQ("ES", line);
    card.country[0] = card.country[1] = '0';
    ipconfig_country(&card, line, sizeof(line));
    EXPECT_STREQ("None: the world's rules", line);

    // A kernel before the rate in kbit/s: 500 kbit/s units.
    r.size = offsetof(dos64_wifi_state, rate_kbps);
    ipconfig_link_rate(&r, line, sizeof(line));
    EXPECT_STREQ("24 Mbit/s", line);

    EXPECT_EQ("0 seconds", For(400));
    EXPECT_EQ("1 second", For(1999));
    EXPECT_EQ("1 minute", For(61000));
    EXPECT_EQ("2 hours 0 minutes", For(7200000));
    EXPECT_EQ("1 day 1 hour", For(90000000));
}