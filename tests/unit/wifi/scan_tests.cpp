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
 * @brief Tests of the 802.11 layer's scan: the channels gone through, the dwells, and probe requests where allowed;
 * the batches of a device that scans itself, and the 6 GHz access points it probes for (D345).
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "wifi_frames.h"

namespace
{

/** 2.4 GHz's channels, 12 to 14 passive. */
std::vector<wifi_channel> band()
{
    std::vector<wifi_channel> c;

    for(uint8_t n = 1; n <= 14; n++)
        c.push_back({uint16_t(wifi_channel_mhz(n)), n, uint8_t(n >= 12 ? WIFI_CHANNEL_PASSIVE : 0)});

    return c;
}

TEST(WifiScan, GoesThroughEveryChannel)
{
    auto      channels = band();
    wifi_scan scan;
    uint64_t  now = 0;

    wifi_scan_start(&scan, unsigned(channels.size()));

    std::vector<int>  tuned;
    std::vector<bool> probed;

    for(int guard = 0; guard < 100000; guard++, now += 10)
    {
        wifi_scan_action a = wifi_scan_step(&scan, channels.data(), nullptr, now);

        if(a == WIFI_SCAN_DONE) break;

        if(a == WIFI_SCAN_TUNE)
        {
            tuned.push_back(channels[scan.index].number);
            probed.push_back(scan.probe);

            // Tuning takes 20 ms.
            now += 20;
            wifi_scan_tuned(&scan, now);
        }
    }

    ASSERT_EQ(tuned.size(), 14u);

    for(int i = 0; i < 14; i++)
    {
        EXPECT_EQ(tuned[i], i + 1);
        EXPECT_EQ(probed[i], i < 11);
    }

    EXPECT_FALSE(scan.running);
    EXPECT_EQ(wifi_scan_step(&scan, channels.data(), nullptr, now), WIFI_SCAN_WAIT);

    // 11 active dwells and 3 passive ones, with the tuning and the 10 ms steps.
    EXPECT_GE(now, uint64_t(11 * WIFI_DWELL_ACTIVE + 3 * WIFI_DWELL_PASS));
    EXPECT_LE(now, uint64_t(11 * (WIFI_DWELL_ACTIVE + 40) + 3 * (WIFI_DWELL_PASS + 40)));
}

TEST(WifiScan, DwellsBeforeMovingOn)
{
    auto      channels = band();
    wifi_scan scan;

    wifi_scan_start(&scan, 2);
    ASSERT_EQ(wifi_scan_step(&scan, channels.data(), nullptr, 1000), WIFI_SCAN_TUNE);
    EXPECT_EQ(scan.index, 0);

    // Not tuned yet: nothing more.
    EXPECT_EQ(wifi_scan_step(&scan, channels.data(), nullptr, 5000), WIFI_SCAN_WAIT);

    wifi_scan_tuned(&scan, 1000);
    EXPECT_EQ(wifi_scan_step(&scan, channels.data(), nullptr, 1000 + WIFI_DWELL_ACTIVE - 1), WIFI_SCAN_WAIT);
    EXPECT_EQ(wifi_scan_step(&scan, channels.data(), nullptr, 1000 + WIFI_DWELL_ACTIVE), WIFI_SCAN_TUNE);
    EXPECT_EQ(scan.index, 1);
    wifi_scan_tuned(&scan, 2000);
    EXPECT_EQ(wifi_scan_step(&scan, channels.data(), nullptr, 2000 + WIFI_DWELL_ACTIVE), WIFI_SCAN_DONE);
}

TEST(WifiScan, PassiveChannelProbedOnceABeaconIsHeard)
{
    auto      channels = band();
    wifi_scan scan;

    // Channel 12 alone.
    wifi_scan_start(&scan, 1);
    ASSERT_EQ(wifi_scan_step(&scan, channels.data() + 11, nullptr, 0), WIFI_SCAN_TUNE);
    EXPECT_FALSE(scan.probe);
    wifi_scan_tuned(&scan, 0);

    // Frames that are not beacons, and a beacon of another channel, change nothing.
    wifi_scan_heard(&scan, channels.data() + 11, false, 2467);
    wifi_scan_heard(&scan, channels.data() + 11, true, 2462);
    EXPECT_EQ(wifi_scan_step(&scan, channels.data() + 11, nullptr, 50), WIFI_SCAN_WAIT);

    wifi_scan_heard(&scan, channels.data() + 11, true, 2467);
    EXPECT_EQ(wifi_scan_step(&scan, channels.data() + 11, nullptr, 60), WIFI_SCAN_PROBE);
    EXPECT_EQ(wifi_scan_step(&scan, channels.data() + 11, nullptr, 70), WIFI_SCAN_WAIT);
    EXPECT_EQ(scan.frames, 3u);
    EXPECT_EQ(scan.beacons, 2u);

    // The passive dwell is the longer one.
    EXPECT_EQ(wifi_scan_step(&scan, channels.data() + 11, nullptr, WIFI_DWELL_PASS - 1), WIFI_SCAN_WAIT);
    EXPECT_EQ(wifi_scan_step(&scan, channels.data() + 11, nullptr, WIFI_DWELL_PASS), WIFI_SCAN_DONE);

    // The counts stay for the dwell's log until the next dwell starts.
    EXPECT_EQ(scan.frames, 3u);
}

TEST(WifiScan, PassiveChannelWithANetworkKnownIsProbed)
{
    auto      channels   = band();
    bool      active[14] = {};
    wifi_scan scan;

    active[12] = true;  // Channel 13.
    wifi_scan_start(&scan, 14);

    for(int i = 0; i < 14; i++)
    {
        ASSERT_EQ(wifi_scan_step(&scan, channels.data(), active, uint64_t(i) * 1000), WIFI_SCAN_TUNE);
        EXPECT_EQ(scan.probe, i < 11 || i == 12) << "channel " << i + 1;
        wifi_scan_tuned(&scan, uint64_t(i) * 1000);

        // A probed channel is never probed again for a beacon.
        wifi_scan_heard(&scan, channels.data(), true, channels[size_t(i)].mhz);
        EXPECT_EQ(wifi_scan_step(&scan, channels.data(), active, uint64_t(i) * 1000 + 1),
                  scan.probe ? WIFI_SCAN_WAIT : WIFI_SCAN_PROBE);
    }
}

TEST(WifiScan, FramesBeforeTheDwellAreNotCounted)
{
    auto      channels = band();
    wifi_scan scan     = {};

    wifi_scan_heard(&scan, channels.data(), true, 2412);
    EXPECT_EQ(scan.frames, 0u);

    wifi_scan_start(&scan, 14);
    wifi_scan_heard(&scan, channels.data(), true, 2412);
    ASSERT_EQ(wifi_scan_step(&scan, channels.data(), nullptr, 0), WIFI_SCAN_TUNE);
    wifi_scan_heard(&scan, channels.data(), true, 2412);
    EXPECT_EQ(scan.frames, 0u);
    wifi_scan_tuned(&scan, 0);
    wifi_scan_heard(&scan, channels.data(), true, 2412);
    EXPECT_EQ(scan.frames, 1u);
}

}  // namespace

TEST(WifiScan, DeviceScanBatchesBandsApart)
{
    std::vector<wifi_channel> channels = {
        {2412,  1,                    0},
        {5180, 36, WIFI_CHANNEL_PASSIVE},
        {5955,  1,                    0},
        {6375, 85,                    0},
        {2462, 11,                    0}
    };
    wifi_channel out[8];

    ASSERT_EQ(wifi_scan_batch(channels.data(), unsigned(channels.size()), false, out), 3u);
    EXPECT_EQ(out[0].mhz, 2412);
    EXPECT_EQ(out[1].mhz, 5180);
    EXPECT_EQ(out[1].flags, WIFI_CHANNEL_PASSIVE);
    EXPECT_EQ(out[2].number, 11);

    ASSERT_EQ(wifi_scan_batch(channels.data(), unsigned(channels.size()), true, out), 2u);
    EXPECT_EQ(out[0].mhz, 5955);
    EXPECT_EQ(out[1].number, 85);
}

TEST(WifiScan, DeviceScanProbesForTheNetworkNamedFirst)
{
    wifi_bss       entries[4] = {};
    wifi_bss_table table;
    const uint8_t  name[] = "Claunia.com";

    wifi_bss_table_init(&table, entries, 4);
    table.count = 4;

    // A 5 GHz network, not taken; another's at 6 GHz, heard; the router's, only reported with its short SSID; one
    // reported without it.
    entries[0].mhz = 5220;
    memcpy(entries[1].bssid, "\x02\x01\x01\x01\x01\x01", 6);
    entries[1].mhz         = 5975;
    entries[1].ssid_length = 3;
    memcpy(entries[1].ssid, "abc", 3);
    memcpy(entries[2].bssid, "\x36\xC5\x99\xE1\xA1\x56", 6);
    entries[2].mhz        = 6375;
    entries[2].reported   = true;
    entries[2].short_ssid = wifi_short_ssid(name, 11);
    memcpy(entries[3].bssid, "\x02\x02\x02\x02\x02\x02", 6);
    entries[3].mhz      = 6115;
    entries[3].reported = true;

    wifi_reported out[4];

    ASSERT_EQ(wifi_scan_reported(&table, name, 11, out, 4), 3u);
    EXPECT_EQ(out[0].mhz, 6375);
    EXPECT_EQ(out[0].flags, WIFI_REPORTED_SHORT_SSID);
    EXPECT_EQ(out[0].short_ssid, wifi_short_ssid(name, 11));
    EXPECT_EQ(out[1].mhz, 5975);
    EXPECT_EQ(out[1].short_ssid, wifi_short_ssid((const uint8_t *)"abc", 3));
    EXPECT_EQ(out[2].mhz, 6115);
    EXPECT_EQ(out[2].flags, 0);

    // Without a name, in the table's order; and no more than asked for.
    ASSERT_EQ(wifi_scan_reported(&table, nullptr, 0, out, 2), 2u);
    EXPECT_EQ(out[0].mhz, 5975);
    EXPECT_EQ(out[1].mhz, 6375);
}