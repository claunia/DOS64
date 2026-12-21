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
 * @file scan_tests.cpp
 * @brief Tests of RTL8XXXU.SYS's scan: beacons and probe responses read, networks kept, channels gone through.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "scan.h"

namespace
{

const uint8_t home[6]  = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};
const uint8_t other[6] = {0x02, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE};

/** A beacon (or a probe response) from @p bssid, with its capabilities and elements. */
std::vector<uint8_t> beacon(const uint8_t *bssid, uint16_t capabilities, const std::vector<uint8_t> &elements,
                            bool probe_response = false)
{
    std::vector<uint8_t> f = {uint8_t(probe_response ? 0x50 : 0x80), 0x00, 0x00, 0x00};

    f.insert(f.end(), 6, 0xFF);           // Destination: everyone.
    f.insert(f.end(), bssid, bssid + 6);  // Source.
    f.insert(f.end(), bssid, bssid + 6);  // BSSID.
    f.insert(f.end(), {0x10, 0x00});      // Sequence.
    f.insert(f.end(), 8, 0x00);           // Timestamp.
    f.insert(f.end(), {0x64, 0x00});      // 100 TUs.
    f.push_back(uint8_t(capabilities));
    f.push_back(uint8_t(capabilities >> 8));
    f.insert(f.end(), elements.begin(), elements.end());
    return f;
}

std::vector<uint8_t> ssid(const std::string &name)
{
    std::vector<uint8_t> e = {0, uint8_t(name.size())};

    e.insert(e.end(), name.begin(), name.end());
    return e;
}

std::vector<uint8_t> ds(uint8_t channel) { return {3, 1, channel}; }

std::vector<uint8_t> rsn(uint8_t akm)
{
    // Version 1, CCMP as the group and pairwise cipher, one key management.
    return {48, 20, 1, 0, 0x00, 0x0F, 0xAC, 4, 1, 0, 0x00, 0x0F, 0xAC, 4, 1, 0, 0x00, 0x0F, 0xAC, akm, 0, 0};
}

std::vector<uint8_t> operator+(std::vector<uint8_t> a, const std::vector<uint8_t> &b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

TEST(WifiBeacon, ReadsItsElements)
{
    auto        f = beacon(home, 0x0411, ssid("HomeNet") + std::vector<uint8_t>{1, 2, 0x82, 0x84} + ds(6) + rsn(2));
    wifi_beacon b;

    ASSERT_TRUE(wifi_parse_beacon(f.data(), f.size(), &b));
    EXPECT_EQ(std::memcmp(b.bssid, home, 6), 0);
    EXPECT_EQ(std::string(reinterpret_cast<const char *>(b.ssid), b.ssid_length), "HomeNet");
    EXPECT_EQ(b.channel, 6);
    EXPECT_EQ(b.interval, 100);
    EXPECT_EQ(b.capabilities, 0x0411);
    EXPECT_EQ(b.security, WIFI_SECURITY_WPA2);
    EXPECT_FALSE(b.probe_response);
}

TEST(WifiBeacon, Security)
{
    wifi_beacon b;

    auto open = beacon(home, 0x0401, ssid("a"));
    ASSERT_TRUE(wifi_parse_beacon(open.data(), open.size(), &b));
    EXPECT_EQ(b.security, WIFI_SECURITY_OPEN);

    auto wep = beacon(home, 0x0411, ssid("a"));
    ASSERT_TRUE(wifi_parse_beacon(wep.data(), wep.size(), &b));
    EXPECT_EQ(b.security, WIFI_SECURITY_WEP);

    auto wpa = beacon(home, 0x0411, ssid("a") + std::vector<uint8_t>{221, 6, 0x00, 0x50, 0xF2, 0x01, 1, 0});
    ASSERT_TRUE(wifi_parse_beacon(wpa.data(), wpa.size(), &b));
    EXPECT_EQ(b.security, WIFI_SECURITY_WPA);

    auto wpa3 = beacon(home, 0x0411, ssid("a") + rsn(8));
    ASSERT_TRUE(wifi_parse_beacon(wpa3.data(), wpa3.size(), &b));
    EXPECT_EQ(b.security, WIFI_SECURITY_WPA3);

    EXPECT_STREQ(wifi_security_name(WIFI_SECURITY_WPA2), "WPA2");
    EXPECT_STREQ(wifi_security_name(WIFI_SECURITY_OPEN), "open");
}

TEST(WifiBeacon, ChannelFromHtOperation)
{
    wifi_beacon b;
    auto        f = beacon(home, 0x0401, ssid("a") + std::vector<uint8_t>{61, 22, 11, 0});

    f.resize(f.size() + 20, 0);
    ASSERT_TRUE(wifi_parse_beacon(f.data(), f.size(), &b));
    EXPECT_EQ(b.channel, 11);
}

TEST(WifiBeacon, OtherFramesAndMalformedOnes)
{
    wifi_beacon b;
    auto        f = beacon(home, 0x0401, ssid("HomeNet") + ds(1));

    // A data frame, and a probe request.
    auto data = f;
    data[0]   = 0x08;
    EXPECT_FALSE(wifi_parse_beacon(data.data(), data.size(), &b));

    auto request = f;
    request[0]   = 0x40;
    EXPECT_FALSE(wifi_parse_beacon(request.data(), request.size(), &b));

    // Too short for its fixed fields.
    EXPECT_FALSE(wifi_parse_beacon(f.data(), 30, &b));

    // An element running past the frame: what came before it is kept.
    auto cut = beacon(home, 0x0401, ds(9) + std::vector<uint8_t>{0, 40, 'x'});
    ASSERT_TRUE(wifi_parse_beacon(cut.data(), cut.size(), &b));
    EXPECT_EQ(b.channel, 9);
    EXPECT_EQ(b.ssid, nullptr);
}

TEST(WifiScan, KeepsEachNetworkOnce)
{
    wifi_scan scan;

    wifi_scan_start(&scan, 1, 13);
    EXPECT_EQ(scan.channel, 1);

    auto a = beacon(home, 0x0411, ssid("HomeNet") + ds(6) + rsn(2));
    auto b = beacon(other, 0x0401, ssid("Cafe") + ds(1));

    EXPECT_EQ(wifi_scan_add(&scan, a.data(), a.size(), true, -60), 0);
    EXPECT_EQ(wifi_scan_add(&scan, a.data(), a.size(), true, -50), WIFI_SCAN_KNOWN);
    EXPECT_EQ(wifi_scan_add(&scan, a.data(), a.size(), true, -70), WIFI_SCAN_KNOWN);
    EXPECT_EQ(wifi_scan_add(&scan, b.data(), b.size(), false, 0), 1);

    ASSERT_EQ(scan.count, 2u);
    EXPECT_STREQ(scan.networks[0].ssid, "HomeNet");
    EXPECT_EQ(scan.networks[0].channel, 6);
    EXPECT_EQ(scan.networks[0].rssi, -50);
    EXPECT_EQ(scan.networks[0].beacons, 3u);
    EXPECT_EQ(scan.networks[0].security, WIFI_SECURITY_WPA2);
    EXPECT_FALSE(scan.networks[1].rssi_known);
    EXPECT_EQ(scan.channel_beacons[6], 3u);
    EXPECT_EQ(scan.channel_beacons[1], 1u);
    EXPECT_EQ(scan.dwell_beacons, 4u);
    EXPECT_EQ(wifi_scan_best_channel(&scan), 6);

    std::vector<uint8_t> ack = {0xD4, 0x00, 0x00, 0x00, 1, 2, 3, 4, 5, 6};

    EXPECT_EQ(wifi_scan_add(&scan, ack.data(), ack.size(), true, -40), WIFI_SCAN_NOT_BEACON);
}

TEST(WifiScan, WithoutItsOwnChannelTheTunedOne)
{
    wifi_scan scan;

    wifi_scan_start(&scan, 1, 13);
    wifi_scan_next(&scan);
    wifi_scan_next(&scan);

    auto f = beacon(home, 0x0401, ssid("NoDs"));

    ASSERT_EQ(wifi_scan_add(&scan, f.data(), f.size(), true, -40), 0);
    EXPECT_EQ(scan.networks[0].channel, 3);
}

TEST(WifiScan, HiddenNetworkNamedByProbeResponse)
{
    wifi_scan scan;
    char      shown[40];

    wifi_scan_start(&scan, 1, 13);

    auto hidden = beacon(home, 0x0401, ssid(std::string(5, '\0')) + ds(11));

    ASSERT_EQ(wifi_scan_add(&scan, hidden.data(), hidden.size(), true, -40), 0);
    EXPECT_EQ(scan.networks[0].ssid_length, 0);
    wifi_printable_ssid(&scan.networks[0], shown, sizeof(shown));
    EXPECT_STREQ(shown, "(hidden)");

    auto answer = beacon(home, 0x0401, ssid("Secret\x01") + ds(11), true);

    EXPECT_EQ(wifi_scan_add(&scan, answer.data(), answer.size(), true, -40), WIFI_SCAN_KNOWN);
    wifi_printable_ssid(&scan.networks[0], shown, sizeof(shown));
    EXPECT_STREQ(shown, "Secret?");

    // A beacon hiding it again keeps the name.
    wifi_scan_add(&scan, hidden.data(), hidden.size(), true, -40);
    EXPECT_STREQ(scan.networks[0].ssid, "Secret\x01");
}

TEST(WifiScan, FullTable)
{
    wifi_scan scan;

    wifi_scan_start(&scan, 1, 13);

    for(int i = 0; i < WIFI_SCAN_NETWORKS + 1; i++)
    {
        uint8_t bssid[6] = {0x02, 0, 0, 0, uint8_t(i >> 8), uint8_t(i)};
        auto    f        = beacon(bssid, 0x0401, ssid("n") + ds(1));
        int     index    = wifi_scan_add(&scan, f.data(), f.size(), true, -40);

        EXPECT_EQ(index, i < WIFI_SCAN_NETWORKS ? i : WIFI_SCAN_FULL);
    }

    EXPECT_EQ(scan.count, unsigned(WIFI_SCAN_NETWORKS));
}

TEST(WifiScan, GoesThroughTheChannels)
{
    wifi_scan scan;

    wifi_scan_start(&scan, 1, 13);

    std::vector<int> tuned = {scan.channel};

    for(uint8_t c; (c = wifi_scan_next(&scan));) tuned.push_back(c);

    ASSERT_EQ(tuned.size(), 13u);

    for(int i = 0; i < 13; i++) EXPECT_EQ(tuned[i], i + 1);

    EXPECT_TRUE(scan.done);
    EXPECT_EQ(wifi_scan_next(&scan), 0);
    EXPECT_EQ(wifi_scan_best_channel(&scan), 0);
}

TEST(WifiScan, BestChannelTieIsTheLowest)
{
    wifi_scan scan;

    wifi_scan_start(&scan, 1, 13);

    auto a = beacon(home, 0x0401, ssid("a") + ds(11));
    auto b = beacon(other, 0x0401, ssid("b") + ds(4));

    wifi_scan_add(&scan, a.data(), a.size(), true, -40);
    wifi_scan_add(&scan, b.data(), b.size(), true, -40);
    EXPECT_EQ(wifi_scan_best_channel(&scan), 4);

    wifi_scan_add(&scan, a.data(), a.size(), true, -40);
    EXPECT_EQ(wifi_scan_best_channel(&scan), 11);
}

TEST(WifiScan, Frequencies)
{
    EXPECT_EQ(wifi_channel_mhz(1), 2412u);
    EXPECT_EQ(wifi_channel_mhz(6), 2437u);
    EXPECT_EQ(wifi_channel_mhz(13), 2472u);
    EXPECT_EQ(wifi_channel_mhz(14), 2484u);
    EXPECT_EQ(wifi_channel_mhz(0), 0u);
    EXPECT_EQ(wifi_channel_mhz(36), 0u);
}

}  // namespace