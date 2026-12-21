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
 * @file bss_tests.cpp
 * @brief Tests of the 802.11 layer's networks heard: kept once each, fresh, named, ordered and aged out.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "wifi_frames.h"

namespace
{

int add(wifi_bss_table &table, const std::vector<uint8_t> &frame, uint8_t heard_on, int8_t signal, uint64_t now)
{
    wifi_beacon b;

    if(!wifi_parse_beacon(frame.data(), frame.size(), &b)) return -100;

    return wifi_bss_add(&table, &b, wifi_mhz(WIFI_BAND_2GHZ, heard_on), signal, now);
}

std::string name(const wifi_bss &b) { return std::string(reinterpret_cast<const char *>(b.ssid), b.ssid_length); }

TEST(WifiBss, KeepsEachNetworkOnce)
{
    wifi_bss_table table = {};

    auto a = beacon(home, 0x0411, ssid("HomeNet") + ds(6) + rsn({2}) + std::vector<uint8_t>{1, 2, 0x82, 0x6C});
    auto b = beacon(other, 0x0401, ssid("Cafe") + ds(1));

    EXPECT_EQ(add(table, a, 6, -60, 100), 0);
    EXPECT_EQ(add(table, a, 6, -50, 200), WIFI_BSS_KNOWN);
    EXPECT_EQ(add(table, b, 1, DOS64_WIFI_NO_SIGNAL, 300), 1);

    ASSERT_EQ(table.count, 2u);
    EXPECT_EQ(name(table.entries[0]), "HomeNet");
    EXPECT_EQ(table.entries[0].channel, 6);
    EXPECT_EQ(table.entries[0].signal, -50);
    EXPECT_EQ(table.entries[0].heard, 2u);
    EXPECT_EQ(table.entries[0].last, 200u);
    EXPECT_EQ(table.entries[0].security, DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_PSK);
    EXPECT_EQ(wifi_bss_max_rate(&table.entries[0]), 108);
    EXPECT_EQ(table.entries[1].signal, DOS64_WIFI_NO_SIGNAL);
    EXPECT_TRUE(wifi_bss_on_channel(&table, 2412));
    EXPECT_FALSE(wifi_bss_on_channel(&table, 2462));
}

TEST(WifiBss, ChannelHeardOnAndBesideIt)
{
    wifi_bss_table table = {};

    // Without its own channel, the one it was heard on.
    auto plain = beacon(home, 0x0401, ssid("NoDs"));
    ASSERT_EQ(add(table, plain, 3, -40, 0), 0);
    EXPECT_EQ(table.entries[0].channel, 3);

    // Heard beside its channel, weaker: the signal on its own stays.
    auto b = beacon(other, 0x0401, ssid("Six") + ds(6));
    ASSERT_EQ(add(table, b, 6, -45, 0), 1);
    EXPECT_EQ(add(table, b, 5, -80, 10), WIFI_BSS_KNOWN);
    EXPECT_EQ(table.entries[1].signal, -45);
    EXPECT_EQ(table.entries[1].channel, 6);
    EXPECT_EQ(table.entries[1].last, 10u);
}

TEST(WifiBss, HiddenNetworkNamedByProbeResponse)
{
    wifi_bss_table table = {};

    auto hidden = beacon(home, 0x0401, ssid(std::string(5, '\0')) + ds(11));
    ASSERT_EQ(add(table, hidden, 11, -40, 0), 0);
    EXPECT_EQ(table.entries[0].ssid_length, 0);
    EXPECT_TRUE(table.entries[0].hidden);

    auto answer = beacon(home, 0x0401, ssid("Secret") + ds(11), true);
    EXPECT_EQ(add(table, answer, 11, -40, 1), WIFI_BSS_KNOWN);
    EXPECT_EQ(name(table.entries[0]), "Secret");
    EXPECT_TRUE(table.entries[0].hidden);

    // A beacon hiding it again keeps the name.
    add(table, hidden, 11, -40, 2);
    EXPECT_EQ(name(table.entries[0]), "Secret");

    // A beacon that shows it: no longer hidden.
    auto shown = beacon(home, 0x0401, ssid("Secret") + ds(11));
    add(table, shown, 11, -40, 3);
    EXPECT_FALSE(table.entries[0].hidden);
}

TEST(WifiBss, FullTableForgetsTheOldest)
{
    wifi_bss_table table = {};

    for(int i = 0; i < WIFI_BSS_MAX; i++)
    {
        uint8_t bssid[6] = {0x02, 0, 0, 0, uint8_t(i >> 8), uint8_t(i)};

        EXPECT_EQ(add(table, beacon(bssid, 0x0401, ssid("n") + ds(1)), 1, -40, 1000 + i), i);
    }

    // The fifth heard again: the first is the oldest.
    uint8_t fifth[6] = {0x02, 0, 0, 0, 0, 4};
    add(table, beacon(fifth, 0x0401, ssid("n") + ds(1)), 1, -40, 5000);

    uint8_t late[6] = {0x02, 0x99, 0, 0, 0, 0};
    EXPECT_EQ(add(table, beacon(late, 0x0401, ssid("late") + ds(1)), 1, -40, 6000), 0);
    EXPECT_EQ(table.count, unsigned(WIFI_BSS_MAX));
    EXPECT_EQ(name(table.entries[0]), "late");
}

TEST(WifiBss, AgesOut)
{
    wifi_bss_table table = {};

    add(table, beacon(home, 0x0401, ssid("old") + ds(1)), 1, -40, 1000);
    add(table, beacon(other, 0x0401, ssid("new") + ds(6)), 6, -40, 50000);

    EXPECT_EQ(wifi_bss_expire(&table, 60000, WIFI_BSS_AGE), 0u);
    EXPECT_EQ(wifi_bss_expire(&table, 61001, WIFI_BSS_AGE), 1u);
    ASSERT_EQ(table.count, 1u);
    EXPECT_EQ(name(table.entries[0]), "new");
}

TEST(WifiBss, StrongestFirst)
{
    wifi_bss_table table = {};

    add(table, beacon(home, 0x0401, ssid("weak") + ds(1)), 1, -80, 0);
    add(table, beacon(other, 0x0401, ssid("strong") + ds(1)), 1, -30, 0);

    uint8_t third[6] = {0x02, 0x01, 0, 0, 0, 0};
    add(table, beacon(third, 0x0401, ssid("unknown") + ds(1)), 1, DOS64_WIFI_NO_SIGNAL, 0);

    EXPECT_LT(wifi_bss_compare(&table.entries[1], &table.entries[0]), 0);
    EXPECT_GT(wifi_bss_compare(&table.entries[2], &table.entries[0]), 0);
    EXPECT_EQ(wifi_bss_compare(&table.entries[0], &table.entries[0]), 0);
}

}  // namespace