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
#include "wifi_test.h"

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
    bss_table table;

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
    bss_table table;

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
    bss_table table;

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

/** The address of test network @p i. */
std::vector<uint8_t> numbered(int i) { return {0x02, 0, 0, 0, uint8_t(i >> 8), uint8_t(i)}; }

TEST(WifiBss, KeepsMoreThanAScanOfBothBandsHearsInACity)
{
    bss_table table;

    // 64 was the table's size, which a scan of both bands filled (D314).
    ASSERT_GE(WIFI_BSS_MAX, 256);

    for(int i = 0; i < WIFI_BSS_MAX; i++)
        EXPECT_EQ(add(table, beacon(numbered(i).data(), 0x0401, ssid("n") + ds(1)), 1, int8_t(-30 - i % 60), i), i);

    EXPECT_EQ(table.count, unsigned(WIFI_BSS_MAX));
    EXPECT_EQ(table.full, 0u);

    // Each is still there, known.
    for(int i = 0; i < WIFI_BSS_MAX; i++)
        EXPECT_EQ(add(table, beacon(numbered(i).data(), 0x0401, ssid("n") + ds(1)), 1, int8_t(-30 - i % 60), 1000),
                  WIFI_BSS_KNOWN);
}

TEST(WifiBss, FullTableKeepsTheStrongest)
{
    bss_table table(4);

    add(table, beacon(numbered(0).data(), 0x0401, ssid("a") + ds(1)), 1, -50, 100);
    add(table, beacon(numbered(1).data(), 0x0401, ssid("b") + ds(1)), 1, -80, 200);
    add(table, beacon(numbered(2).data(), 0x0401, ssid("c") + ds(1)), 1, -80, 150);
    add(table, beacon(numbered(3).data(), 0x0401, ssid("d") + ds(1)), 1, -60, 300);
    ASSERT_EQ(table.count, 4u);

    // Weaker than every one, or as weak as the weakest: not kept.
    EXPECT_EQ(add(table, beacon(numbered(4).data(), 0x0401, ssid("e") + ds(1)), 1, -90, 400), WIFI_BSS_FULL);
    EXPECT_EQ(add(table, beacon(numbered(4).data(), 0x0401, ssid("e") + ds(1)), 1, -80, 401), WIFI_BSS_FULL);
    EXPECT_EQ(table.full, 2u);
    EXPECT_EQ(wifi_bss_find(&table, reinterpret_cast<const uint8_t *>("e"), 1, nullptr), -1);

    // Stronger than the weakest: it takes the place of the one heard longest ago of the two as weak.
    EXPECT_EQ(add(table, beacon(numbered(5).data(), 0x0401, ssid("f") + ds(1)), 1, -70, 500), 2);
    EXPECT_EQ(table.count, 4u);
    EXPECT_EQ(table.full, 3u);
    EXPECT_EQ(name(table.entries[2]), "f");
    EXPECT_EQ(table.entries[2].signal, -70);
    EXPECT_EQ(table.entries[2].heard, 1u);
    EXPECT_EQ(name(table.entries[1]), "b");

    // One heard with a signal before one without.
    add(table, beacon(numbered(1).data(), 0x0401, ssid("b") + ds(1)), 1, DOS64_WIFI_NO_SIGNAL, 600);
    EXPECT_EQ(table.entries[1].signal, DOS64_WIFI_NO_SIGNAL);
    EXPECT_EQ(add(table, beacon(numbered(6).data(), 0x0401, ssid("g") + ds(1)), 1, -95, 700), 1);

    // The networks known are heard as before.
    EXPECT_EQ(add(table, beacon(numbered(0).data(), 0x0401, ssid("a") + ds(1)), 1, -40, 800), WIFI_BSS_KNOWN);
    EXPECT_EQ(table.entries[0].signal, -40);

    // One not heard for a minute makes room for any, however strong it was: the first, the strongest, here.
    EXPECT_EQ(add(table, beacon(numbered(7).data(), 0x0401, ssid("h") + ds(1)), 1, -99, 800 + WIFI_BSS_AGE + 1), 0);
    EXPECT_EQ(name(table.entries[0]), "h");
    EXPECT_EQ(table.full, 4u);
}

TEST(WifiBss, FullTableOfADeviceWithoutSignalsForgetsTheOldest)
{
    bss_table table(8);

    for(int i = 0; i < 8; i++)
        EXPECT_EQ(add(table, beacon(numbered(i).data(), 0x0401, ssid("n") + ds(1)), 1, DOS64_WIFI_NO_SIGNAL, 1000 + i),
                  i);

    // The first heard again: the second is the oldest.
    add(table, beacon(numbered(0).data(), 0x0401, ssid("n") + ds(1)), 1, DOS64_WIFI_NO_SIGNAL, 5000);

    EXPECT_EQ(add(table, beacon(numbered(99).data(), 0x0401, ssid("late") + ds(1)), 1, DOS64_WIFI_NO_SIGNAL, 6000), 1);
    EXPECT_EQ(table.count, 8u);
    EXPECT_EQ(name(table.entries[1]), "late");
}

TEST(WifiBss, ATableWithoutEntriesKeepsNone)
{
    wifi_bss_table table;

    wifi_bss_table_init(&table, nullptr, 16);
    EXPECT_EQ(add(table, beacon(home, 0x0401, ssid("n") + ds(1)), 1, -40, 0), WIFI_BSS_FULL);
    EXPECT_EQ(table.count, 0u);
    EXPECT_EQ(wifi_bss_expire(&table, 100000, WIFI_BSS_AGE), 0u);
    EXPECT_FALSE(wifi_bss_on_channel(&table, 2412));
}

TEST(WifiBss, AgesOut)
{
    bss_table table;

    add(table, beacon(home, 0x0401, ssid("old") + ds(1)), 1, -40, 1000);
    add(table, beacon(other, 0x0401, ssid("new") + ds(6)), 6, -40, 50000);

    EXPECT_EQ(wifi_bss_expire(&table, 60000, WIFI_BSS_AGE), 0u);
    EXPECT_EQ(wifi_bss_expire(&table, 61001, WIFI_BSS_AGE), 1u);
    ASSERT_EQ(table.count, 1u);
    EXPECT_EQ(name(table.entries[0]), "new");
}

TEST(WifiBss, StrongestFirst)
{
    bss_table table;

    add(table, beacon(home, 0x0401, ssid("weak") + ds(1)), 1, -80, 0);
    add(table, beacon(other, 0x0401, ssid("strong") + ds(1)), 1, -30, 0);

    uint8_t third[6] = {0x02, 0x01, 0, 0, 0, 0};
    add(table, beacon(third, 0x0401, ssid("unknown") + ds(1)), 1, DOS64_WIFI_NO_SIGNAL, 0);

    EXPECT_LT(wifi_bss_compare(&table.entries[1], &table.entries[0]), 0);
    EXPECT_GT(wifi_bss_compare(&table.entries[2], &table.entries[0]), 0);
    EXPECT_EQ(wifi_bss_compare(&table.entries[0], &table.entries[0]), 0);
}

}  // namespace