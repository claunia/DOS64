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
 * @file ht_tests.cpp
 * @brief Tests of RTL8XXXU.SYS's 802.11n: its HT capabilities, the rates of an access point, the firmware's
 * MACID_CONFIG command in its mailboxes, AMRR, the descriptor of a QoS data frame, and the RTL8188E's reports of
 * frames sent.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "rtl8xxxu.h"

namespace
{

uint32_t le32(const uint8_t *p)
{ return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

/** The rates of 802.11b and g, the CCK ones basic, as a mixed network gives them. */
const uint8_t bg_rates[] = {0x82, 0x84, 0x8B, 0x96, 12, 18, 24, 36, 48, 72, 96, 108};

/** OFDM's rates alone, 6, 12 and 24 Mbit/s basic: 802.11g only. */
const uint8_t g_rates[] = {0x8C, 18, 0x98, 36, 0xB0, 72, 96, 108};

/** An access point of 802.11b and g's rates on channel 6, with HT, QoS and @p mcs0 and @p mcs1's MCS when @p ht. */
dos64_wifi_peer peer(bool ht, uint8_t mcs0, uint8_t mcs1, uint16_t ht_capabilities)
{
    dos64_wifi_peer p;

    std::memset(&p, 0, sizeof(p));
    p.size       = sizeof(p);
    p.channel    = 6;
    p.interval   = 100;
    p.rate_count = sizeof(bg_rates);
    std::memcpy(p.rates, bg_rates, sizeof(bg_rates));

    if(ht)
    {
        p.flags |= DOS64_WIFI_PEER_HT | DOS64_WIFI_PEER_QOS;
        p.ht.capabilities = ht_capabilities;
        p.ht.mcs[0]       = mcs0;
        p.ht.mcs[1]       = mcs1;
    }

    return p;
}

/** A unicast data frame to the access point of 100 bytes, sequence number 9, QoS with TID @p tid when @p qos. */
std::vector<uint8_t> data_frame(bool qos, uint8_t tid)
{
    std::vector<uint8_t> f(100, 0);

    f[0]  = qos ? 0x88 : 0x08;
    f[1]  = 0x01;  // To DS.
    f[4]  = 0x02;
    f[22] = 0x90;

    if(qos) f[24] = tid;

    return f;
}

}  // namespace

TEST(Rtl8xxxuHt, CapabilitiesOfEachChip)
{
    uint16_t capabilities;
    uint8_t  ampdu, mcs[16];

    // The RTL8188C: one stream, 40 MHz with DSSS and CCK, short GI at 20 and 40 MHz, every chain listening, A-MPDUs
    // of 64 KiB 16 us apart.
    rtl8xxxu_ht_capabilities(RTL8XXXU_CHIP_88C, &capabilities, &ampdu, mcs);
    EXPECT_EQ(capabilities, DOS64_WIFI_HT_SMPS_OFF | DOS64_WIFI_HT_SHORT_GI_20 | DOS64_WIFI_HT_40MHZ |
                                DOS64_WIFI_HT_SHORT_GI_40 | 0x1000);
    EXPECT_EQ(ampdu, 0x1F);
    EXPECT_EQ(mcs[0], 0xFF);
    EXPECT_EQ(mcs[1], 0x00);
    EXPECT_EQ(mcs[12], 0x01);

    // The RTL8192C: two of each.
    rtl8xxxu_ht_capabilities(RTL8XXXU_CHIP_92C, &capabilities, &ampdu, mcs);
    EXPECT_EQ(mcs[0], 0xFF);
    EXPECT_EQ(mcs[1], 0xFF);
    EXPECT_EQ(mcs[12], 0x01);

    // One that sends one stream and receives two: the TX MCS set differs, of one stream.
    rtl8xxxu_ht_capabilities(RTL8XXXU_CHIP_92C | RTL8XXXU_CHIP_92C_1T2R, &capabilities, &ampdu, mcs);
    EXPECT_EQ(mcs[1], 0xFF);
    EXPECT_EQ(mcs[12], 0x03);

    // The RTL8188E: one stream.
    rtl8xxxu_ht_capabilities(RTL8XXXU_CHIP_88E, &capabilities, &ampdu, mcs);
    EXPECT_EQ(mcs[0], 0xFF);
    EXPECT_EQ(mcs[1], 0x00);
}

TEST(Rtl8xxxuHt, RateMaskOfAnHtAccessPoint)
{
    // An access point of two streams with short GI, to a chip of one: MCS 0 to 7 after the legacy rates.
    auto          p = peer(true, 0xFF, 0xFF, DOS64_WIFI_HT_SHORT_GI_20);
    rtl8xxxu_link link;

    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88C, &p));
    EXPECT_TRUE(link.ht);
    EXPECT_TRUE(link.qos);
    EXPECT_TRUE(link.short_gi);
    EXPECT_EQ(link.rates, 0x000FFFFFu);
    EXPECT_EQ(link.basic, 0x0000000Fu);
    EXPECT_EQ(link.mode, R92C_RAID_11BGN);
    EXPECT_EQ(link.max_rate, RTL8XXXU_RATE_MCS0 + 7);
    EXPECT_EQ(link.max_basic, RTL8XXXU_RATE_CCK11);
    EXPECT_EQ(rtl8xxxu_ra_mask(&link, false), 0x000FFFFFu);
    EXPECT_EQ(rtl8xxxu_ra_mask(&link, true), 0x0000000Fu);

    // The RTL8192C sends both streams: MCS 0 to 15.
    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_92C, &p));
    EXPECT_EQ(link.rates, 0x0FFFFFFFu);
    EXPECT_EQ(link.max_rate, RTL8XXXU_RATE_MCS0 + 15);

    // Without short GI at the access point, none.
    p = peer(true, 0xFF, 0x00, 0);
    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_92C, &p));
    EXPECT_FALSE(link.short_gi);
    EXPECT_EQ(link.rates, 0x000FFFFFu);
}

TEST(Rtl8xxxuHt, RateMaskOfAnOfdmOnlyNetwork)
{
    // 802.11g alone, without HT: OFDM's rates; the mode of 802.11b and g.
    dos64_wifi_peer p = peer(false, 0, 0, 0);
    rtl8xxxu_link   link;

    p.rate_count = sizeof(g_rates);
    std::memcpy(p.rates, g_rates, sizeof(g_rates));
    p.capabilities = 0x0400;  // The short slot.

    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88C, &p));
    EXPECT_FALSE(link.ht);
    EXPECT_FALSE(link.short_gi);
    EXPECT_EQ(link.rates, 0x00000FF0u);
    EXPECT_EQ(link.basic, 0x00000150u);
    EXPECT_EQ(link.mode, R92C_RAID_11BG);
    EXPECT_EQ(link.max_rate, RTL8XXXU_RATE_OFDM54);
    EXPECT_EQ(link.slot, 9);
    EXPECT_EQ(rtl8xxxu_ra_mask(&link, false), 0x40000FF0u);
}

TEST(Rtl8xxxuHt, NoRateInCommon)
{
    dos64_wifi_peer p = peer(false, 0, 0, 0);
    rtl8xxxu_link   link;

    p.rate_count = 0;
    EXPECT_FALSE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88C, &p));
}

TEST(Rtl8xxxuHt, MacidConfigOfAnHtAccessPointWithShortGi)
{
    auto          p = peer(true, 0xFF, 0x00, DOS64_WIFI_HT_SHORT_GI_20);
    rtl8xxxu_link link;
    uint8_t       command[5];
    uint32_t      box;
    uint16_t      ext;

    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88C, &p));
    rtl8xxxu_macid_config(R92C_MACID_BSS, rtl8xxxu_ra_mask(&link, false), link.short_gi, command);

    // The mask, little endian, then the BSS's MAC ID, valid, with the short guard interval.
    const uint8_t expected[5] = {0xFF, 0xFF, 0x0F, 0x00, 0xA0};

    EXPECT_EQ(std::memcmp(command, expected, sizeof(expected)), 0);

    // Extended: the command's ID with 0x80, the mask's bytes 2 and 3 and the MAC ID in HMEBOX; bytes 0 and 1 in
    // HMEBOX_EXT, written first.
    ASSERT_TRUE(rtl8xxxu_h2c(R92C_CMD_MACID_CONFIG, command, sizeof(command), &box, &ext));
    EXPECT_EQ(box, 0xA0000F86u);
    EXPECT_EQ(ext, 0xFFFF);

    // The broadcast MAC ID: the basic rates, without short GI.
    rtl8xxxu_macid_config(R92C_MACID_BC, rtl8xxxu_ra_mask(&link, true), false, command);
    rtl8xxxu_h2c(R92C_CMD_MACID_CONFIG, command, sizeof(command), &box, &ext);
    EXPECT_EQ(box, 0x84000086u);
    EXPECT_EQ(ext, 0x000F);
}

TEST(Rtl8xxxuHt, MacidConfigOfAnOfdmOnlyNetwork)
{
    dos64_wifi_peer p = peer(false, 0, 0, 0);
    rtl8xxxu_link   link;
    uint8_t         command[5];
    uint32_t        box;
    uint16_t        ext;

    p.rate_count = sizeof(g_rates);
    std::memcpy(p.rates, g_rates, sizeof(g_rates));
    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_92C, &p));
    rtl8xxxu_macid_config(R92C_MACID_BSS, rtl8xxxu_ra_mask(&link, false), link.short_gi, command);
    rtl8xxxu_h2c(R92C_CMD_MACID_CONFIG, command, sizeof(command), &box, &ext);

    // Mode 4 (802.11b and g) in the mask's top bits, OFDM's eight rates, the BSS's MAC ID valid.
    EXPECT_EQ(box, 0x80400086u);
    EXPECT_EQ(ext, 0x0FF0);
}

TEST(Rtl8xxxuHt, ShortCommandsAreNotExtended)
{
    const uint8_t rssi[3] = {R92C_MACID_BSS, 0, 60};
    uint32_t      box;
    uint16_t      ext;

    EXPECT_FALSE(rtl8xxxu_h2c(R92C_CMD_RSSI_SETTING, rssi, sizeof(rssi), &box, &ext));
    EXPECT_EQ(box, 0x3C000005u);
}

TEST(Rtl8xxxuHt, AverageSignal)
{
    // The first frame sets it: OFDM's -40 dBm is 60; CCK's -70 dBm is 30, 6 more and 2 less on the RTL8188C, and as
    // is on the RTL8188E.
    EXPECT_EQ(rtl8xxxu_avg_pwdb(RTL8XXXU_CHIP_88C, RTL8XXXU_RATE_OFDM6, -40, -1), 60);
    EXPECT_EQ(rtl8xxxu_avg_pwdb(RTL8XXXU_CHIP_88C, RTL8XXXU_RATE_CCK11, -70, -1), 34);
    EXPECT_EQ(rtl8xxxu_avg_pwdb(RTL8XXXU_CHIP_88E, RTL8XXXU_RATE_CCK11, -70, -1), 30);

    // Then a twentieth of each frame's, rounded up as it rises.
    EXPECT_EQ(rtl8xxxu_avg_pwdb(RTL8XXXU_CHIP_88C, RTL8XXXU_RATE_OFDM6, -20, 60), (60 * 19 + 80) / 20 + 1);
    EXPECT_EQ(rtl8xxxu_avg_pwdb(RTL8XXXU_CHIP_88C, RTL8XXXU_RATE_OFDM6, -60, 60), (60 * 19 + 40) / 20);
}

TEST(Rtl8xxxuHt, Rates)
{
    EXPECT_EQ(rtl8xxxu_rate_kbps(0, false, false), 1000u);
    EXPECT_EQ(rtl8xxxu_rate_kbps(RTL8XXXU_RATE_OFDM54, false, false), 54000u);
    EXPECT_EQ(rtl8xxxu_rate_kbps(RTL8XXXU_RATE_MCS0 + 7, false, false), 65000u);
    EXPECT_EQ(rtl8xxxu_rate_kbps(RTL8XXXU_RATE_MCS0 + 7, false, true), 72200u);
    EXPECT_EQ(rtl8xxxu_rate_kbps(RTL8XXXU_RATE_MCS0 + 15, false, true), 144400u);
    EXPECT_EQ(rtl8xxxu_rate_kbps(RTL8XXXU_RATE_MCS0 + 7, true, true), 150000u);
}

TEST(Rtl8xxxuHt, EdcaOfTheNetwork)
{
    // WMM's best effort: AIFSN 3, CW 15 to 1023, no TXOP limit, with the short slot; voice's, with the long one.
    const dos64_wifi_edca e[4] = {
        {3, 4, 10, 0,  0, {0, 0}},
        {7, 4, 10, 0,  0, {0, 0}},
        {2, 3,  4, 1, 94, {0, 0}},
        {2, 2,  3, 0, 47, {0, 0}},
    };

    EXPECT_EQ(rtl8xxxu_edca_param(&e[0], 9), 0x0000A425u);
    EXPECT_EQ(rtl8xxxu_edca_param(&e[3], 20), 0x002F3232u);
    EXPECT_EQ(rtl8xxxu_acm(e), R92C_ACMHW_HWEN | R92C_ACMHW_VIQEN);
}

TEST(Rtl8xxxuHt, DescriptorOfAQosDataFrameAtTheFirmwaresRate)
{
    // The RTL8188C: the firmware's rate adaptation; TID 5, video's queue and endpoint.
    auto          f = data_frame(true, 5);
    auto          p = peer(true, 0xFF, 0x00, DOS64_WIFI_HT_SHORT_GI_20);
    rtl8xxxu_link link;
    uint8_t       d[RTL8XXXU_TX_DESCRIPTOR];

    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88C, &p));
    EXPECT_EQ(rtl8xxxu_tx_tid(f.data(), f.size()), 5u);
    EXPECT_EQ(rtl8xxxu_tid_ac(5), unsigned(RTL8XXXU_AC_VI));
    EXPECT_EQ(rtl8xxxu_tid_ac(0), unsigned(RTL8XXXU_AC_BE));
    EXPECT_EQ(rtl8xxxu_tid_ac(1), unsigned(RTL8XXXU_AC_BK));
    EXPECT_EQ(rtl8xxxu_tid_ac(7), unsigned(RTL8XXXU_AC_VO));

    ASSERT_EQ(rtl8xxxu_tx_link_descriptor(d, f.data(), f.size(), RTL8XXXU_CHIP_88C, &link, -1, false),
              size_t(RTL8XXXU_TX_DESCRIPTOR));

    // 100 bytes after the descriptor; queue 5, mode 0, the aggregation break, the BSS's MAC ID.
    EXPECT_EQ(le32(d + 0), 0x8C200064u);
    EXPECT_EQ(le32(d + 4), 0x00000540u);
    EXPECT_EQ(le32(d + 8), 0x00000000u);
    // RTS at OFDM's 24, QoS with the layer's sequence number, no driver's rate: the firmware chooses.
    EXPECT_EQ(le32(d + 16), 0x00000048u);
    EXPECT_EQ(d[14] | d[15] << 8, 0x0009);
    // The firmware's rate, with the short GI the access point has at 20 MHz.
    EXPECT_EQ(le32(d + 20), 0x0001FF0Bu | R92C_TXDW5_SGI);

    // A frame without QoS keeps the chip's sequence numbers, in the best effort queue.
    f = data_frame(false, 0);
    rtl8xxxu_tx_link_descriptor(d, f.data(), f.size(), RTL8XXXU_CHIP_88C, &link, -1, false);
    EXPECT_EQ(le32(d + 4), 0x00000040u);
    EXPECT_EQ(le32(d + 16), 0x00000088u);
    EXPECT_EQ(d[14] | d[15] << 8, 0x8009);
}

TEST(Rtl8xxxu88e, RateAdaptationOfAnHtNetwork)
{
    // The RTL8188E's AMRR goes through MCS 0 to 7 on an HT network, from MCS 0.
    auto          p = peer(true, 0xFF, 0xFF, DOS64_WIFI_HT_SHORT_GI_20);
    rtl8xxxu_link link;

    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88E, &p));
    EXPECT_EQ(link.rates, 0x000FFFFFu);
    ASSERT_EQ(link.ladder_count, 8u);
    EXPECT_EQ(link.ladder[0], RTL8XXXU_RATE_MCS0);
    EXPECT_EQ(link.ladder[7], RTL8XXXU_RATE_MCS0 + 7);
    EXPECT_FALSE(link.force_11b);
}

TEST(Rtl8xxxu88e, RateAdaptationOfALegacyNetwork)
{
    // Without HT: the legacy rates from the slowest, 6 and 9 Mbit/s before 11.
    auto          p = peer(false, 0, 0, 0);
    rtl8xxxu_link link;

    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88E, &p));
    ASSERT_EQ(link.ladder_count, 12u);
    EXPECT_EQ(link.ladder[0], 0);
    EXPECT_EQ(link.ladder[3], RTL8XXXU_RATE_OFDM6);
    EXPECT_EQ(link.ladder[5], RTL8XXXU_RATE_CCK11);
    EXPECT_EQ(link.ladder[11], RTL8XXXU_RATE_OFDM54);
    EXPECT_EQ(link.mode, R92C_RAID_11BG);

    // 802.11b's rates alone: 802.11b's mode, as rtwn_r88e_ra_init()'s workaround.
    const uint8_t b[] = {0x82, 0x84, 0x8B, 0x96};

    p.rate_count = sizeof(b);
    std::memcpy(p.rates, b, sizeof(b));
    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88E, &p));
    EXPECT_EQ(link.mode, R92C_RAID_11B);
}

TEST(Rtl8xxxu88e, Amrr)
{
    rtl8xxxu_amrr amrr;

    rtl8xxxu_amrr_init(&amrr);

    // Too few frames: nothing changes.
    amrr.txcnt = 5;
    EXPECT_EQ(rtl8xxxu_amrr_choose(&amrr, 8), 0);
    EXPECT_EQ(amrr.rate, 0u);

    // Enough, with few retries: one up, the counts reset.
    amrr.txcnt = 50;
    EXPECT_EQ(rtl8xxxu_amrr_choose(&amrr, 8), 1);
    EXPECT_EQ(amrr.rate, 1u);
    EXPECT_EQ(amrr.txcnt, 0u);

    // Many retries just after going up: one down, and twice the successes needed to go up again.
    amrr.txcnt    = 30;
    amrr.retrycnt = 20;
    EXPECT_EQ(rtl8xxxu_amrr_choose(&amrr, 8), -1);
    EXPECT_EQ(amrr.rate, 0u);
    EXPECT_EQ(amrr.success_threshold, 2u);

    // It starts by the access point's signal: the fastest when strong, the middle one, or the slowest.
    EXPECT_EQ(rtl8xxxu_amrr_start(8, true, -40), 7u);
    EXPECT_EQ(rtl8xxxu_amrr_start(8, true, -60), 7u);
    EXPECT_EQ(rtl8xxxu_amrr_start(8, true, -65), 4u);
    EXPECT_EQ(rtl8xxxu_amrr_start(8, true, -71), 0u);
    EXPECT_EQ(rtl8xxxu_amrr_start(8, false, -40), 0u);
    EXPECT_EQ(rtl8xxxu_amrr_start(0, true, -40), 0u);

    // Never past the last rate.
    amrr.rate              = 7;
    amrr.success_threshold = 1;
    amrr.txcnt             = 50;
    amrr.retrycnt          = 0;
    EXPECT_EQ(rtl8xxxu_amrr_choose(&amrr, 8), 0);
    EXPECT_EQ(amrr.rate, 7u);
}

TEST(Rtl8xxxu88e, DescriptorAtAmrrsMcs)
{
    // A QoS data frame of TID 0 at MCS 5 with short GI, its report asked for.
    auto          f = data_frame(true, 0);
    auto          p = peer(true, 0xFF, 0x00, DOS64_WIFI_HT_SHORT_GI_20);
    rtl8xxxu_link link;
    uint8_t       d[RTL8XXXU_TX_DESCRIPTOR];

    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88E, &p));
    rtl8xxxu_tx_link_descriptor(d, f.data(), f.size(), RTL8XXXU_CHIP_88E, &link, RTL8XXXU_RATE_MCS0 + 5, true);

    // The best effort queue (TID 0), mode 0 (802.11b, g and n), the BSS's MAC ID.
    EXPECT_EQ(le32(d + 4), 0x00000000u);
    // The aggregation break and the report of the frame sent.
    EXPECT_EQ(le32(d + 8), R88E_TXDW2_AGGBK | R92C_TXDW2_CCX_RPT);
    // RTS at OFDM's 24, the driver's rate, QoS: the layer's sequence number.
    EXPECT_EQ(le32(d + 16), 0x00000148u);
    EXPECT_EQ(d[14] | d[15] << 8, 0x0009);
    // MCS 5 (rate index 17), short GI, the fallback limits.
    EXPECT_EQ(le32(d + 20), 0x0001FF51u);
}

TEST(Rtl8xxxu88e, ReportsOfFramesSent)
{
    // A transfer of one report: acknowledged after 2 retries, at MCS 7 at last.
    std::vector<uint8_t> t(24 + 8, 0);
    rtl8xxxu_rx_stats    stats{};

    t[13]     = R88E_RXDW3_RPT_TX1 << 6;  // RXDW3's report type, its bits 14 and 15.
    t[24 + 1] = R88E_RPTB1_PKT_OK;
    t[24 + 2] = 2;
    t[24 + 5] = RTL8XXXU_RATE_MCS0 + 7;

    EXPECT_EQ(rtl8xxxu_rx_transfer(t.data(), uint32_t(t.size()), RTL8XXXU_CHIP_88E, false, nullptr, nullptr, &stats),
              0u);
    EXPECT_EQ(stats.reports, 1u);
    EXPECT_EQ(stats.tx_acked, 1u);
    EXPECT_EQ(stats.tx_retried, 1u);
    EXPECT_EQ(stats.tx_final_rate, RTL8XXXU_RATE_MCS0 + 7);

    // Neither acknowledged nor retried.
    t[24 + 1] = 0;
    t[24 + 2] = 0;
    rtl8xxxu_rx_transfer(t.data(), uint32_t(t.size()), RTL8XXXU_CHIP_88E, false, nullptr, nullptr, &stats);
    EXPECT_EQ(stats.reports, 2u);
    EXPECT_EQ(stats.tx_acked, 1u);
    EXPECT_EQ(stats.tx_retried, 1u);
}

/// 40 MHz.

namespace
{

/** An HT access point on channel @p channel of 40 MHz, its secondary channel above (1) or below (3), as joined. */
dos64_wifi_peer peer_40mhz(uint8_t channel, uint8_t offset, uint16_t ht_capabilities)
{
    auto p = peer(true, 0xFF, 0xFF, ht_capabilities);

    p.channel = channel;
    p.flags |= DOS64_WIFI_PEER_40MHZ;
    p.wide.width      = 40;
    p.wide.center     = uint8_t(offset == 1 ? channel + 2 : channel - 2);
    p.ht_operation[0] = channel;
    p.ht_operation[1] = uint8_t(offset | 0x04);
    return p;
}

}  // namespace

TEST(Rtl8xxxu40Mhz, LinkOfANetworkOf40Mhz)
{
    rtl8xxxu_link link;

    // The secondary channel above channel 6: the radio on channel 8; short GI of 40 MHz.
    auto p = peer_40mhz(6, 1, DOS64_WIFI_HT_SHORT_GI_40);

    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88C, &p));
    EXPECT_TRUE(link.bw40);
    EXPECT_EQ(link.sco, R92C_TXDW4_SCO_SCA);
    EXPECT_EQ(link.primary, 6);
    EXPECT_EQ(link.center, 8);
    EXPECT_TRUE(link.short_gi);

    // Below channel 11: on channel 9; short GI at 20 MHz alone is not 40's.
    p = peer_40mhz(11, 3, DOS64_WIFI_HT_SHORT_GI_20);
    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88E, &p));
    EXPECT_TRUE(link.bw40);
    EXPECT_EQ(link.sco, R92C_TXDW4_SCO_SCB);
    EXPECT_EQ(link.center, 9);
    EXPECT_FALSE(link.short_gi);

    // Without the layer's 40 MHz, or without a secondary channel: 20 MHz.
    p             = peer_40mhz(6, 1, DOS64_WIFI_HT_SHORT_GI_40);
    p.wide.width  = 20;
    p.wide.center = p.channel;
    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88C, &p));
    EXPECT_FALSE(link.bw40);
    EXPECT_EQ(link.center, 6);
    EXPECT_FALSE(link.short_gi);

    p = peer_40mhz(6, 0, DOS64_WIFI_HT_SHORT_GI_40);
    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88C, &p));
    EXPECT_FALSE(link.bw40);
}

TEST(Rtl8xxxu40Mhz, MacidConfigWithShortGiOf40Mhz)
{
    // The RTL8192C at 40 MHz with short GI: MCS 0 to 15, the BSS's MAC ID with the short guard interval.
    auto          p = peer_40mhz(6, 1, DOS64_WIFI_HT_SHORT_GI_40);
    rtl8xxxu_link link;
    uint8_t       command[5];
    uint32_t      box;
    uint16_t      ext;

    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_92C, &p));
    rtl8xxxu_macid_config(R92C_MACID_BSS, rtl8xxxu_ra_mask(&link, false), link.short_gi, command);
    rtl8xxxu_h2c(R92C_CMD_MACID_CONFIG, command, sizeof(command), &box, &ext);
    EXPECT_EQ(rtl8xxxu_ra_mask(&link, false), 0x0FFFFFFFu);
    EXPECT_EQ(box, 0xA00FFF86u);
    EXPECT_EQ(ext, 0xFFFF);
}

TEST(Rtl8xxxu40Mhz, Registers)
{
    // Above: BWOPMODE's 20 MHz off, the responses' upper subchannel (1 << 5) with the low bits of the byte cleared,
    // the baseband's 40 MHz, CCK's side band 0, OFDM's 1, the analog's 20 MHz off, 818h's 2, the RF's center channel.
    rtl8xxxu_bw_regs regs = {};

    regs.bwopmode   = 0x04 | 0x01;
    regs.rrsr2      = 0xFF;
    regs.rfmod[0]   = 0x03000000;
    regs.rfmod[1]   = 0x03000000;
    regs.cck0       = 0x00000010;
    regs.lstf       = 0x00000C00;
    regs.anaparam2  = R92C_FPGA0_ANAPARAM2_CBW20 | 0x1;
    regs.power_save = 0x0C000001;
    regs.chnlbw[0]  = 0x00007C06 | R92C_RF_CHNLBW_BW20;
    regs.chnlbw[1]  = 0x00007C06 | R92C_RF_CHNLBW_BW20;

    rtl8xxxu_bw_regs above = regs;

    rtl8xxxu_bw_set(&above, RTL8XXXU_CHIP_92C, 2, 8, true, true);
    EXPECT_EQ(above.bwopmode, 0x01);
    EXPECT_EQ(above.rrsr2, 0x90 | 1 << 5);
    EXPECT_EQ(above.rfmod[0], 0x03000001u);
    EXPECT_EQ(above.rfmod[1], 0x03000001u);
    EXPECT_EQ(above.cck0, 0x00000000u);
    EXPECT_EQ(above.lstf, 0x00000400u);
    EXPECT_EQ(above.anaparam2, 0x00000001u);
    EXPECT_EQ(above.power_save, 0x08000001u);
    EXPECT_EQ(above.chnlbw[0], 0x00007008u);
    EXPECT_EQ(above.chnlbw[1], 0x00007008u);

    // Below, on the RTL8188E: its analog register is left alone, one chain.
    rtl8xxxu_bw_regs below = regs;

    rtl8xxxu_bw_set(&below, RTL8XXXU_CHIP_88E, 1, 9, true, false);
    EXPECT_EQ(below.rrsr2, 0x90 | 2 << 5);
    EXPECT_EQ(below.cck0, 0x00000010u);
    EXPECT_EQ(below.lstf, 0x00000800u);
    EXPECT_EQ(below.anaparam2, regs.anaparam2);
    EXPECT_EQ(below.power_save, 0x04000001u);
    EXPECT_EQ(below.chnlbw[0], 0x00007009u);
    EXPECT_EQ(below.chnlbw[1], regs.chnlbw[1]);

    // Back to 20 MHz: BWOPMODE's 20 MHz, the baseband's 40 MHz off, the analog's 20 MHz, each chip's RF 20 MHz bits.
    rtl8xxxu_bw_set(&above, RTL8XXXU_CHIP_92C, 2, 6, false, false);
    EXPECT_EQ(above.bwopmode, 0x05);
    EXPECT_EQ(above.rfmod[0], 0x03000000u);
    EXPECT_EQ(above.anaparam2, R92C_FPGA0_ANAPARAM2_CBW20 | 0x1u);
    EXPECT_EQ(above.chnlbw[0], 0x00007006u | R92C_RF_CHNLBW_BW20);

    rtl8xxxu_bw_set(&below, RTL8XXXU_CHIP_88E, 1, 6, false, false);
    EXPECT_EQ(below.chnlbw[0], 0x00007006u | R88E_RF_CHNLBW_BW20);
}

TEST(Rtl8xxxu40Mhz, DescriptorsAt40Mhz)
{
    auto          f = data_frame(true, 0);
    auto          p = peer_40mhz(11, 3, DOS64_WIFI_HT_SHORT_GI_40);
    rtl8xxxu_link link;
    uint8_t       d[RTL8XXXU_TX_DESCRIPTOR];

    // The RTL8188E at AMRR's MCS 7: 40 MHz, the secondary channel below, short GI.
    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88E, &p));
    rtl8xxxu_tx_link_descriptor(d, f.data(), f.size(), RTL8XXXU_CHIP_88E, &link, RTL8XXXU_RATE_MCS0 + 7, true);
    EXPECT_EQ(le32(d + 16), 0x00000148u | R92C_TXDW4_DATA_BW40 | 2u << 20);
    EXPECT_EQ(le32(d + 20), 0x0001FF53u);

    // At a legacy rate, 20 MHz.
    rtl8xxxu_tx_link_descriptor(d, f.data(), f.size(), RTL8XXXU_CHIP_88E, &link, RTL8XXXU_RATE_OFDM54, true);
    EXPECT_EQ(le32(d + 16), 0x00000148u);

    // The firmware's rate, on the RTL8188C: the 40 MHz bits too, which its firmware takes, and the short GI.
    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88C, &p));
    rtl8xxxu_tx_link_descriptor(d, f.data(), f.size(), RTL8XXXU_CHIP_88C, &link, -1, false);
    EXPECT_EQ(le32(d + 16), 0x00000048u | R92C_TXDW4_DATA_BW40 | 2u << 20);
    EXPECT_EQ(le32(d + 20) & R92C_TXDW5_SGI, R92C_TXDW5_SGI);

    // On a network of 20 MHz, neither the 40 MHz bits nor, without the access point's short GI at 20 MHz, the GI.
    auto narrow = peer_40mhz(11, 3, DOS64_WIFI_HT_SHORT_GI_40);

    narrow.flags &= ~DOS64_WIFI_PEER_40MHZ;
    narrow.wide.width  = 20;
    narrow.wide.center = narrow.channel;
    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88C, &narrow));
    rtl8xxxu_tx_link_descriptor(d, f.data(), f.size(), RTL8XXXU_CHIP_88C, &link, -1, false);
    EXPECT_EQ(le32(d + 16), 0x00000048u);
    EXPECT_EQ(le32(d + 20) & R92C_TXDW5_SGI, 0u);
}

/// A-MPDUs sent in a Block Ack session (D309).

namespace
{

/** The descriptor's checksum, as urtwn_tx() reckons it: its 16-bit words exclusive-ored are 0 with it in place. */
uint16_t folded(const uint8_t *d)
{
    uint16_t sum = 0;

    for(unsigned i = 0; i < RTL8XXXU_TX_DESCRIPTOR / 2; i++) sum ^= uint16_t(d[2 * i] | d[2 * i + 1] << 8);

    return sum;
}

}  // namespace

TEST(Rtl8xxxuAmpdu, MaxAggOfTheAccessPointsWindow)
{
    // FreeBSD's r92c_calculate_tx_agg_window(): half the window, never 0, never more than the field holds.
    EXPECT_EQ(rtl8xxxu_tx_max_agg(64), 31u);
    EXPECT_EQ(rtl8xxxu_tx_max_agg(62), 31u);
    EXPECT_EQ(rtl8xxxu_tx_max_agg(32), 16u);
    EXPECT_EQ(rtl8xxxu_tx_max_agg(8), 4u);
    EXPECT_EQ(rtl8xxxu_tx_max_agg(1), 1u);
    EXPECT_EQ(rtl8xxxu_tx_max_agg(0), 1u);
    EXPECT_EQ(rtl8xxxu_tx_max_agg(1024), 31u);
}

TEST(Rtl8xxxuAmpdu, TheAccessPointsLeastSpacing)
{
    // A-MPDU Parameters 17h: 64 KiB, and a least spacing of 5, 4 microseconds.
    auto          p = peer(true, 0xFF, 0x00, 0);
    rtl8xxxu_link link;

    p.ht.ampdu = 0x17;
    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88E, &p));
    EXPECT_EQ(link.density, 5);

    // Without HT there is none.
    p          = peer(false, 0, 0, 0);
    p.ht.ampdu = 0x17;
    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88E, &p));
    EXPECT_EQ(link.density, 0);
}

TEST(Rtl8xxxuAmpdu, DescriptorOfTheRtl8188c)
{
    // The firmware's rate, TID 0: TXDW1 had the aggregation's break bit.
    auto          f = data_frame(true, 0);
    auto          p = peer(true, 0xFF, 0x00, DOS64_WIFI_HT_SHORT_GI_20);
    rtl8xxxu_link link;
    uint8_t       d[RTL8XXXU_TX_DESCRIPTOR], before[RTL8XXXU_TX_DESCRIPTOR];

    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88C, &p));
    rtl8xxxu_tx_link_descriptor(d, f.data(), f.size(), RTL8XXXU_CHIP_88C, &link, -1, false);
    std::memcpy(before, d, sizeof(d));
    EXPECT_EQ(le32(d + 4), uint32_t(R92C_TXDW1_AGGBK));

    // Its enable bit instead, a least spacing of 5 in TXDW2, 31 frames in TXDW6, and the checksum again.
    rtl8xxxu_tx_aggregate(d, RTL8XXXU_CHIP_88C, 5, 31);
    EXPECT_EQ(le32(d + 4), uint32_t(R92C_TXDW1_AGGEN));
    EXPECT_EQ(le32(d + 8), 0x00500000u);
    EXPECT_EQ(le32(d + 24), 0x0000F800u);
    EXPECT_EQ(folded(d), 0);

    // Nothing else changes.
    EXPECT_EQ(std::memcmp(d, before, 4), 0);
    EXPECT_EQ(std::memcmp(d + 12, before + 12, 12), 0);

    // A TID of the video queue keeps its queue; fields larger than theirs are cut.
    f = data_frame(true, 5);
    rtl8xxxu_tx_link_descriptor(d, f.data(), f.size(), RTL8XXXU_CHIP_88C, &link, -1, false);
    rtl8xxxu_tx_aggregate(d, RTL8XXXU_CHIP_88C, 0xFF, 0xFF);
    EXPECT_EQ(le32(d + 4), 0x00000520u);
    EXPECT_EQ(le32(d + 8), 0x00700000u);
    EXPECT_EQ(le32(d + 24), 0x0000F800u);
    EXPECT_EQ(folded(d), 0);
}

TEST(Rtl8xxxuAmpdu, DescriptorOfTheRtl8188e)
{
    // AMRR's MCS 7 with its report asked for: the RTL8188E's bits are TXDW2's, 1000h to enable, 10000h to break.
    auto          f = data_frame(true, 0);
    auto          p = peer(true, 0xFF, 0x00, DOS64_WIFI_HT_SHORT_GI_20);
    rtl8xxxu_link link;
    uint8_t       d[RTL8XXXU_TX_DESCRIPTOR];

    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88E, &p));
    rtl8xxxu_tx_link_descriptor(d, f.data(), f.size(), RTL8XXXU_CHIP_88E, &link, RTL8XXXU_RATE_MCS0 + 7, true);
    EXPECT_EQ(le32(d + 8), R88E_TXDW2_AGGBK | R92C_TXDW2_CCX_RPT);

    rtl8xxxu_tx_aggregate(d, RTL8XXXU_CHIP_88E, 7, 16);
    EXPECT_EQ(le32(d + 4), 0x00000000u);
    EXPECT_EQ(le32(d + 8), R88E_TXDW2_AGGEN | R92C_TXDW2_CCX_RPT | 0x00700000u);
    EXPECT_EQ(le32(d + 24), 0x00008000u);
    EXPECT_EQ(le32(d + 20), 0x0001FF53u | R92C_TXDW5_SGI);
    EXPECT_EQ(folded(d), 0);

    // Encrypted by the chip too: the cipher, the aggregation kept.
    rtl8xxxu_tx_encrypt(d);
    EXPECT_EQ(le32(d + 4), 0x00C00000u);
    EXPECT_EQ(le32(d + 8) & R88E_TXDW2_AGGEN, uint32_t(R88E_TXDW2_AGGEN));
    EXPECT_EQ(folded(d), 0);
}

TEST(Rtl8xxxuAmpdu, TheHandshakesFramesAreToldApart)
{
    // A QoS data frame with LLC/SNAP and EAPOL's EtherType, in the clear and after a CCMP header.
    std::vector<uint8_t> f(60, 0);

    f[0]      = 0x88;
    f[1]      = 0x01;
    f[26 + 6] = 0x88;
    f[26 + 7] = 0x8E;
    EXPECT_TRUE(rtl8xxxu_tx_is_eapol(f.data(), f.size()));
    f[1] = 0x41;
    EXPECT_FALSE(rtl8xxxu_tx_is_eapol(f.data(), f.size()));
    f[26 + 6]     = 0;
    f[26 + 8 + 6] = 0x88;
    f[26 + 8 + 7] = 0x8E;
    EXPECT_TRUE(rtl8xxxu_tx_is_eapol(f.data(), f.size()));

    // Without QoS Control, two bytes sooner; an IP frame, a management frame and a short one are none.
    std::vector<uint8_t> g(60, 0);

    g[0]      = 0x08;
    g[24 + 6] = 0x88;
    g[24 + 7] = 0x8E;
    EXPECT_TRUE(rtl8xxxu_tx_is_eapol(g.data(), g.size()));
    g[24 + 6] = 0x08;
    g[24 + 7] = 0x00;
    EXPECT_FALSE(rtl8xxxu_tx_is_eapol(g.data(), g.size()));
    g[24 + 6] = 0x88;
    g[24 + 7] = 0x8E;
    g[0]      = 0xD0;
    EXPECT_FALSE(rtl8xxxu_tx_is_eapol(g.data(), g.size()));
    g[0] = 0x08;
    EXPECT_FALSE(rtl8xxxu_tx_is_eapol(g.data(), 31));
}

/// Protection and the short preamble (D310).

namespace
{

/** The link of an HT access point whose HT Operation's protection is @p mode, with the ERP element @p erp. */
rtl8xxxu_link protected_link(uint32_t chip, unsigned mode, int erp, bool bw40, uint16_t capabilities = 0x0421)
{
    auto          p = peer(true, 0xFF, 0x00, DOS64_WIFI_HT_SHORT_GI_20);
    rtl8xxxu_link link;

    p.capabilities    = capabilities;
    p.ht_operation[1] = bw40 ? 0x05 : 0x00;
    p.ht_operation[2] = uint8_t(mode | 0x04);
    p.wide.width      = bw40 ? 40 : 20;

    if(erp >= 0)
    {
        p.flags |= DOS64_WIFI_PEER_ERP;
        p.erp = uint8_t(erp);
    }

    EXPECT_TRUE(rtl8xxxu_link_init(&link, chip, &p));
    return link;
}

}  // namespace

TEST(Rtl8xxxuProtection, FollowsTheNetwork)
{
    // Joined without protection; a later beacon asks for it (D317): the protection changes, the rest of the link stays.
    auto     link  = protected_link(RTL8XXXU_CHIP_88E, 0, 0x00, true);
    uint32_t rates = link.rates;
    auto     p     = peer(true, 0xFF, 0x00, DOS64_WIFI_HT_SHORT_GI_20);

    ASSERT_EQ(rtl8xxxu_tx_protection(&link, RTL8XXXU_RATE_MCS0), unsigned(RTL8XXXU_PROT_NONE));

    p.capabilities    = 0x0421;
    p.ht_operation[2] = 0x03 | 0x04;
    p.flags |= DOS64_WIFI_PEER_ERP;
    p.erp = 0x07;
    rtl8xxxu_link_protection(&link, &p);
    EXPECT_EQ(link.ht_protection, 3);
    EXPECT_TRUE(link.erp_protection);
    EXPECT_FALSE(link.short_preamble);
    EXPECT_EQ(link.rates, rates);
    EXPECT_TRUE(link.bw40);
    EXPECT_EQ(rtl8xxxu_tx_protection(&link, RTL8XXXU_RATE_MCS0), unsigned(RTL8XXXU_PROT_RTSCTS));

    // And back.
    p.ht_operation[2] = 0x04;
    p.erp             = 0x00;
    rtl8xxxu_link_protection(&link, &p);
    EXPECT_EQ(link.ht_protection, 0);
    EXPECT_FALSE(link.erp_protection);
    EXPECT_TRUE(link.short_preamble);
    EXPECT_EQ(rtl8xxxu_tx_protection(&link, RTL8XXXU_RATE_MCS0), unsigned(RTL8XXXU_PROT_NONE));
}

TEST(Rtl8xxxuProtection, WhatTheNetworkTellsOfIt)
{
    // The HT Operation's protection, and the ERP element's Use_Protection and Barker_Preamble_Mode.
    auto link = protected_link(RTL8XXXU_CHIP_88E, 3, 0x03, false);

    EXPECT_EQ(link.ht_protection, 3);
    EXPECT_TRUE(link.erp_protection);
    EXPECT_TRUE(link.short_preamble);

    link = protected_link(RTL8XXXU_CHIP_88E, 0, 0x04, false);
    EXPECT_EQ(link.ht_protection, 0);
    EXPECT_FALSE(link.erp_protection);
    EXPECT_FALSE(link.short_preamble);

    // An access point without the short preamble in its capabilities; and without an ERP element.
    link = protected_link(RTL8XXXU_CHIP_88E, 1, -1, false, 0x0401);
    EXPECT_EQ(link.ht_protection, 1);
    EXPECT_FALSE(link.erp_protection);
    EXPECT_FALSE(link.short_preamble);

    // A kernel before the ERP element was told: its peer ends before it, and what is there is not read.
    auto p = peer(true, 0xFF, 0x00, 0);

    p.flags |= DOS64_WIFI_PEER_ERP;
    p.erp  = 0x02;
    p.size = offsetof(dos64_wifi_peer, erp);
    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88E, &p));
    EXPECT_FALSE(link.erp_protection);

    // A network without HT has no HT protection, whatever is where its HT Operation would be.
    p                 = peer(false, 0, 0, 0);
    p.ht_operation[2] = 3;
    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88E, &p));
    EXPECT_EQ(link.ht_protection, 0);
}

TEST(Rtl8xxxuProtection, WhichFramesAreProtected)
{
    const int mcs7 = RTL8XXXU_RATE_MCS0 + 7, firmware = -1;

    // No protection asked for: none.
    auto link = protected_link(RTL8XXXU_CHIP_88E, 0, 0x00, true);

    EXPECT_EQ(rtl8xxxu_tx_protection(&link, mcs7), unsigned(RTL8XXXU_PROT_NONE));
    EXPECT_EQ(rtl8xxxu_tx_protection(&link, RTL8XXXU_RATE_OFDM54), unsigned(RTL8XXXU_PROT_NONE));

    // Nonmember and mixed protection: every HT frame after RTS and CTS, the firmware's too; OFDM's as they are.
    for(unsigned mode : {1u, 3u})
    {
        link = protected_link(RTL8XXXU_CHIP_88C, mode, 0x00, false);
        EXPECT_EQ(rtl8xxxu_tx_protection(&link, mcs7), unsigned(RTL8XXXU_PROT_RTSCTS)) << mode;
        EXPECT_EQ(rtl8xxxu_tx_protection(&link, firmware), unsigned(RTL8XXXU_PROT_RTSCTS)) << mode;
        EXPECT_EQ(rtl8xxxu_tx_protection(&link, RTL8XXXU_RATE_OFDM54), unsigned(RTL8XXXU_PROT_NONE)) << mode;
    }

    // 20 MHz protection: the frames of 40 MHz alone.
    link = protected_link(RTL8XXXU_CHIP_88E, 2, 0x00, false);
    EXPECT_EQ(rtl8xxxu_tx_protection(&link, mcs7), unsigned(RTL8XXXU_PROT_NONE));
    link = protected_link(RTL8XXXU_CHIP_88E, 2, 0x00, true);
    EXPECT_EQ(rtl8xxxu_tx_protection(&link, mcs7), unsigned(RTL8XXXU_PROT_RTSCTS));

    // The ERP element's: HT frames after RTS and CTS, OFDM's after a CTS to itself, CCK's as they are.
    link = protected_link(RTL8XXXU_CHIP_88E, 0, 0x02, false);
    EXPECT_EQ(rtl8xxxu_tx_protection(&link, mcs7), unsigned(RTL8XXXU_PROT_RTSCTS));
    EXPECT_EQ(rtl8xxxu_tx_protection(&link, RTL8XXXU_RATE_OFDM6), unsigned(RTL8XXXU_PROT_CTSONLY));
    EXPECT_EQ(rtl8xxxu_tx_protection(&link, RTL8XXXU_RATE_CCK11), unsigned(RTL8XXXU_PROT_NONE));
    EXPECT_EQ(rtl8xxxu_tx_protection(&link, 0), unsigned(RTL8XXXU_PROT_NONE));

    // The firmware's rate on a network of 802.11b and g without HT is taken as an OFDM one.
    auto p = peer(false, 0, 0, 0);

    p.flags |= DOS64_WIFI_PEER_ERP;
    p.erp = 0x02;
    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88C, &p));
    EXPECT_EQ(rtl8xxxu_tx_protection(&link, firmware), unsigned(RTL8XXXU_PROT_CTSONLY));
}

TEST(Rtl8xxxuProtection, TheRateOfTheRtsOrCts)
{
    // net80211's control rates: OFDM's 6, 12 or 24 Mbit/s, the fastest that is no faster than the frame.
    auto link = protected_link(RTL8XXXU_CHIP_88E, 1, 0x00, false);

    EXPECT_EQ(rtl8xxxu_tx_rts_rate(&link, RTL8XXXU_RATE_MCS0), 4u);
    EXPECT_EQ(rtl8xxxu_tx_rts_rate(&link, RTL8XXXU_RATE_MCS0 + 1), 6u);
    EXPECT_EQ(rtl8xxxu_tx_rts_rate(&link, RTL8XXXU_RATE_MCS0 + 2), 6u);
    EXPECT_EQ(rtl8xxxu_tx_rts_rate(&link, RTL8XXXU_RATE_MCS0 + 3), 8u);
    EXPECT_EQ(rtl8xxxu_tx_rts_rate(&link, RTL8XXXU_RATE_MCS0 + 7), 8u);
    EXPECT_EQ(rtl8xxxu_tx_rts_rate(&link, RTL8XXXU_RATE_MCS0 + 8), 4u);
    EXPECT_EQ(rtl8xxxu_tx_rts_rate(&link, RTL8XXXU_RATE_MCS0 + 15), 8u);
    EXPECT_EQ(rtl8xxxu_tx_rts_rate(&link, RTL8XXXU_RATE_OFDM6), 4u);
    EXPECT_EQ(rtl8xxxu_tx_rts_rate(&link, RTL8XXXU_RATE_OFDM6 + 1), 4u);
    EXPECT_EQ(rtl8xxxu_tx_rts_rate(&link, RTL8XXXU_RATE_OFDM6 + 3), 6u);
    EXPECT_EQ(rtl8xxxu_tx_rts_rate(&link, RTL8XXXU_RATE_OFDM54), 8u);

    // Before the firmware's rate, OFDM's 24.
    EXPECT_EQ(rtl8xxxu_tx_rts_rate(&link, -1), 8u);

    // With stations of 802.11b to tell: the fastest basic CCK rate, 11 Mbit/s here; 1 Mbit/s when none is basic.
    link = protected_link(RTL8XXXU_CHIP_88E, 3, 0x03, false);
    EXPECT_EQ(rtl8xxxu_tx_rts_rate(&link, RTL8XXXU_RATE_MCS0 + 7), 3u);
    EXPECT_EQ(rtl8xxxu_tx_rts_rate(&link, -1), 3u);
    link.basic = 0x150;
    EXPECT_EQ(rtl8xxxu_tx_rts_rate(&link, RTL8XXXU_RATE_OFDM54), 0u);
}

TEST(Rtl8xxxuProtection, Descriptor)
{
    auto    f = data_frame(true, 0);
    uint8_t d[RTL8XXXU_TX_DESCRIPTOR];

    // The RTL8188E at MCS 7 in mixed mode: RTSEN (1000h), the RTS at OFDM's 24 (8); the driver's rate and QoS stay.
    auto link = protected_link(RTL8XXXU_CHIP_88E, 3, 0x00, false);

    rtl8xxxu_tx_link_descriptor(d, f.data(), f.size(), RTL8XXXU_CHIP_88E, &link, RTL8XXXU_RATE_MCS0 + 7, true);
    EXPECT_EQ(le32(d + 16), 0x00000148u);
    rtl8xxxu_tx_protect(d, &link, RTL8XXXU_RATE_MCS0 + 7);
    EXPECT_EQ(le32(d + 16), 0x00001148u);
    EXPECT_EQ(folded(d), 0);

    // At MCS 0 the RTS goes at 6 Mbit/s (4).
    rtl8xxxu_tx_link_descriptor(d, f.data(), f.size(), RTL8XXXU_CHIP_88E, &link, RTL8XXXU_RATE_MCS0, true);
    rtl8xxxu_tx_protect(d, &link, RTL8XXXU_RATE_MCS0);
    EXPECT_EQ(le32(d + 16), 0x00001144u);

    // With stations of 802.11b: the RTS at CCK's 11 Mbit/s (3) with the short preamble (4000000h).
    link = protected_link(RTL8XXXU_CHIP_88E, 3, 0x03, false);
    rtl8xxxu_tx_link_descriptor(d, f.data(), f.size(), RTL8XXXU_CHIP_88E, &link, RTL8XXXU_RATE_MCS0 + 7, true);
    rtl8xxxu_tx_protect(d, &link, RTL8XXXU_RATE_MCS0 + 7);
    EXPECT_EQ(le32(d + 16), 0x04001143u);
    EXPECT_EQ(folded(d), 0);

    // An OFDM frame then: a CTS to itself (800h). And the long preamble when a station lacks the short one.
    link = protected_link(RTL8XXXU_CHIP_88E, 3, 0x07, false);
    rtl8xxxu_tx_link_descriptor(d, f.data(), f.size(), RTL8XXXU_CHIP_88E, &link, RTL8XXXU_RATE_OFDM54, true);
    rtl8xxxu_tx_protect(d, &link, RTL8XXXU_RATE_OFDM54);
    EXPECT_EQ(le32(d + 16), 0x00000943u);

    // The RTL8188C at the firmware's rate, on 40 MHz with 20 MHz protection: RTSEN, OFDM's 24, the 40 MHz bits kept.
    link = protected_link(RTL8XXXU_CHIP_88C, 2, 0x00, true);
    rtl8xxxu_tx_link_descriptor(d, f.data(), f.size(), RTL8XXXU_CHIP_88C, &link, -1, false);

    uint32_t before = le32(d + 16);

    EXPECT_EQ(before & (R92C_TXDW4_RTSEN | R92C_TXDW4_CTS2SELF), 0u);
    EXPECT_NE(before & R92C_TXDW4_DATA_BW40, 0u);
    rtl8xxxu_tx_protect(d, &link, -1);
    EXPECT_EQ(le32(d + 16), before | R92C_TXDW4_RTSEN);
    EXPECT_EQ(folded(d), 0);

    // No protection asked for: the descriptor stays as it was.
    link = protected_link(RTL8XXXU_CHIP_88C, 0, 0x00, false);
    rtl8xxxu_tx_link_descriptor(d, f.data(), f.size(), RTL8XXXU_CHIP_88C, &link, -1, false);
    before = le32(d + 16);
    rtl8xxxu_tx_protect(d, &link, -1);
    EXPECT_EQ(le32(d + 16), before);
    EXPECT_EQ(folded(d), 0);
}

TEST(Rtl8xxxuProtection, TheShortPreambleOfCckFrames)
{
    // A network of 802.11b's rates alone, with the short preamble: CCK's 11 Mbit/s has it, 1 Mbit/s never.
    auto            f = data_frame(false, 0);
    dos64_wifi_peer p;
    rtl8xxxu_link   link;
    uint8_t         d[RTL8XXXU_TX_DESCRIPTOR];
    const uint8_t   b_rates[] = {0x82, 0x84, 0x8B, 0x96};

    std::memset(&p, 0, sizeof(p));
    p.size         = sizeof(p);
    p.channel      = 6;
    p.capabilities = 0x0021;
    p.rate_count   = sizeof(b_rates);
    std::memcpy(p.rates, b_rates, sizeof(b_rates));
    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88E, &p));
    EXPECT_TRUE(link.short_preamble);

    rtl8xxxu_tx_link_descriptor(d, f.data(), f.size(), RTL8XXXU_CHIP_88E, &link, RTL8XXXU_RATE_CCK11, true);
    rtl8xxxu_tx_protect(d, &link, RTL8XXXU_RATE_CCK11);
    EXPECT_NE(le32(d + 16) & R92C_TXDW4_DATA_SHPRE, 0u);
    EXPECT_EQ(le32(d + 16) & (R92C_TXDW4_RTSEN | R92C_TXDW4_CTS2SELF), 0u);
    EXPECT_EQ(folded(d), 0);

    rtl8xxxu_tx_link_descriptor(d, f.data(), f.size(), RTL8XXXU_CHIP_88E, &link, 0, true);
    rtl8xxxu_tx_protect(d, &link, 0);
    EXPECT_EQ(le32(d + 16) & R92C_TXDW4_DATA_SHPRE, 0u);

    // Without it in the access point's capabilities: the long one.
    p.capabilities = 0x0001;
    ASSERT_TRUE(rtl8xxxu_link_init(&link, RTL8XXXU_CHIP_88E, &p));
    rtl8xxxu_tx_link_descriptor(d, f.data(), f.size(), RTL8XXXU_CHIP_88E, &link, RTL8XXXU_RATE_CCK11, true);
    rtl8xxxu_tx_protect(d, &link, RTL8XXXU_RATE_CCK11);
    EXPECT_EQ(le32(d + 16) & R92C_TXDW4_DATA_SHPRE, 0u);
}