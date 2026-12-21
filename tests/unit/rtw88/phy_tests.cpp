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
 * @file phy_tests.cpp
 * @brief Tests of RTW88.SYS's tables, with their conditions, and of the transmit power of each rate.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <utility>
#include <vector>

#include "rtw88.h"
#include "tables.h"

namespace
{

using Writes = std::vector<std::pair<uint32_t, uint32_t>>;

void record(void *context, uint32_t address, uint32_t data)
{ static_cast<Writes *>(context)->emplace_back(address, data); }

TEST(Rtw88Phy, BuildsTheDriversCondition)
{
    // Cut B, no package type, RFE 2: package 15, USB, platform 4.
    EXPECT_EQ(rtw88_phy_condition(1, 0, 2), 0x0104F202u);
    // Cut A is 15.
    EXPECT_EQ(rtw88_phy_condition(0, 1, 0), 0x0F041200u);
}

TEST(Rtw88Phy, WalksTheBranchesOfATable)
{
    const uint32_t cond_rfe2 = 0x00000002;  // RFE 2, any cut, package and interface.
    const uint32_t cond_rfe4 = 0x00000004;
    const uint32_t table[]   = {
        0x100,
        0x1,  // Always.
        0x80000000 | cond_rfe2,
        0,
        0x40000000,
        0,  // if RFE 2
        0x200,
        0x2,  //
        0x90000000 | cond_rfe4,
        0,
        0x40000000,
        0,  // else if RFE 4
        0x300,
        0x3,  //
        0xA0000000,
        0,  // else
        0x400,
        0x4,  //
        0xB0000000,
        0,  // end if
        0x500,
        0x5,  // Always.
    };
    const size_t words = sizeof(table) / sizeof(table[0]);
    Writes       w;

    EXPECT_EQ(rtw88_table_walk(table, words, rtw88_phy_condition(1, 0, 2), record, &w), 3u);
    EXPECT_EQ(w, (Writes{
                     {0x100, 1},
                     {0x200, 2},
                     {0x500, 5}
    }));

    w.clear();
    rtw88_table_walk(table, words, rtw88_phy_condition(1, 0, 4), record, &w);
    EXPECT_EQ(w, (Writes{
                     {0x100, 1},
                     {0x300, 3},
                     {0x500, 5}
    }));

    w.clear();
    rtw88_table_walk(table, words, rtw88_phy_condition(1, 0, 0), record, &w);
    EXPECT_EQ(w, (Writes{
                     {0x100, 1},
                     {0x400, 4},
                     {0x500, 5}
    }));
}

TEST(Rtw88Phy, ACutOrInterfaceThatDiffersDoesNotMatch)
{
    // if cut 3 and RFE 0 / else.
    const uint32_t table[] = {0x83000000, 0, 0x40000000, 0, 0x10, 1, 0xA0000000, 0, 0x20, 2, 0xB0000000, 0};
    Writes         w;

    rtw88_table_walk(table, sizeof(table) / 4, rtw88_phy_condition(3, 0, 0), record, &w);
    EXPECT_EQ(w, (Writes{
                     {0x10, 1}
    }));

    w.clear();
    rtw88_table_walk(table, sizeof(table) / 4, rtw88_phy_condition(2, 0, 0), record, &w);
    EXPECT_EQ(w, (Writes{
                     {0x20, 2}
    }));
}

TEST(Rtw88Phy, TheRealTablesAreWholePairs)
{
    EXPECT_EQ(rtw88_mac_words % 2, 0u);
    EXPECT_EQ(rtw88_bb_words % 2, 0u);
    EXPECT_EQ(rtw88_agc_words % 2, 0u);
    EXPECT_EQ(rtw88_agc_btg_words % 2, 0u);
    EXPECT_EQ(rtw88_rf_a_words % 2, 0u);

    // The MAC's table has no conditions: every pair is written, 8-bit registers.
    Writes w;

    EXPECT_EQ(rtw88_table_walk(rtw88_mac, rtw88_mac_words, rtw88_phy_condition(1, 0, 0), record, &w),
              rtw88_mac_words / 2);
    EXPECT_EQ(w.front(), (std::pair<uint32_t, uint32_t>(0x010, 0x43)));

    // The RF's has some: fewer pairs written than it holds, and other ones for the package 1 board of RFE 4.
    Writes   rfe0, rfe4;
    unsigned n0 = rtw88_table_walk(rtw88_rf_a, rtw88_rf_a_words, rtw88_phy_condition(1, 0, 0), record, &rfe0);
    unsigned n4 = rtw88_table_walk(rtw88_rf_a, rtw88_rf_a_words, rtw88_phy_condition(1, 1, 4), record, &rfe4);

    EXPECT_LT(n0, rtw88_rf_a_words / 2);
    EXPECT_GT(n0, 500u);
    EXPECT_GT(n4, 500u);
    EXPECT_NE(rfe0, rfe4);

    for(const auto &p : rfe0) EXPECT_EQ(p.first & 0xC0000000u, 0u);
}

TEST(Rtw88Phy, GroupsTheChannels)
{
    EXPECT_EQ(rtw88_channel_group(1, RTW88_RATE_1M), 0);
    EXPECT_EQ(rtw88_channel_group(6, RTW88_RATE_1M), 2);
    EXPECT_EQ(rtw88_channel_group(11, RTW88_RATE_6M), 3);
    EXPECT_EQ(rtw88_channel_group(13, RTW88_RATE_6M), 4);
    EXPECT_EQ(rtw88_channel_group(14, RTW88_RATE_1M), 5);
    EXPECT_EQ(rtw88_channel_group(14, RTW88_RATE_6M), 4);
    EXPECT_EQ(rtw88_channel_group(36, RTW88_RATE_6M), 0);
    EXPECT_EQ(rtw88_channel_group(48, RTW88_RATE_6M), 1);
    EXPECT_EQ(rtw88_channel_group(64, RTW88_RATE_6M), 3);
    EXPECT_EQ(rtw88_channel_group(100, RTW88_RATE_6M), 4);
    EXPECT_EQ(rtw88_channel_group(144, RTW88_RATE_6M), 9);
    EXPECT_EQ(rtw88_channel_group(149, RTW88_RATE_6M), 10);
    EXPECT_EQ(rtw88_channel_group(165, RTW88_RATE_6M), 12);
    EXPECT_EQ(rtw88_channel_group(177, RTW88_RATE_6M), 13);
}

TEST(Rtw88Phy, ReckonsThePowerIndexOfEachRate)
{
    rtw88_efuse e;

    std::memset(&e, 0, sizeof(e));
    for(int i = 0; i < 6; i++) e.cck_base[i] = uint8_t(0x20 + i);
    for(int i = 0; i < 5; i++) e.bw40_base_2g[i] = uint8_t(0x28 + i);
    for(int i = 0; i < 14; i++) e.bw40_base_5g[i] = uint8_t(0x30 + i);
    e.ofdm_diff_2g = -2;
    e.ofdm_diff_5g = 3;

    EXPECT_EQ(rtw88_tx_power_index(&e, 1, RTW88_RATE_1M), 0x20);
    EXPECT_EQ(rtw88_tx_power_index(&e, 14, RTW88_RATE_11M), 0x25);
    EXPECT_EQ(rtw88_tx_power_index(&e, 6, RTW88_RATE_6M), 0x2A - 2);
    EXPECT_EQ(rtw88_tx_power_index(&e, 36, RTW88_RATE_6M), 0x33);
    // Never above the chip's highest.
    EXPECT_EQ(rtw88_tx_power_index(&e, 177, RTW88_RATE_54M), RTW88_POWER_MAX);

    // An EFUSE never written gives the highest, as rtw88 clamps it.
    std::memset(&e, 0xFF, sizeof(e));
    e.ofdm_diff_2g = 0;
    EXPECT_EQ(rtw88_tx_power_index(&e, 1, RTW88_RATE_1M), RTW88_POWER_MAX);
}

TEST(Rtw88Phy, ReckonsThePowerOfTheMcsByWidth)
{
    rtw88_efuse e;

    std::memset(&e, 0, sizeof(e));
    for(int i = 0; i < 6; i++) e.cck_base[i] = uint8_t(0x20 + i);
    for(int i = 0; i < 5; i++) e.bw40_base_2g[i] = uint8_t(0x28 + i);
    for(int i = 0; i < 14; i++) e.bw40_base_5g[i] = uint8_t(0x30 + 4 * i);
    e.ofdm_diff_2g = -2;
    e.bw20_diff_2g = -1;
    e.ofdm_diff_5g = -2;
    e.bw20_diff_5g = 1;
    e.bw80_diff_5g = 2;

    // 2.4 GHz, channel 6 of group 2: MCS at 20 MHz with their difference, at 40 the 40 MHz base; OFDM and CCK as
    // before.
    EXPECT_EQ(rtw88_tx_power_index_bw(&e, 6, RTW88_RATE_MCS0, RTW88_BW_20), 0x2A - 1);
    EXPECT_EQ(rtw88_tx_power_index_bw(&e, 6, RTW88_RATE_MCS7, RTW88_BW_40), 0x2A);
    EXPECT_EQ(rtw88_tx_power_index_bw(&e, 6, RTW88_RATE_6M, RTW88_BW_40), 0x2A - 2);
    EXPECT_EQ(rtw88_tx_power_index_bw(&e, 6, RTW88_RATE_1M, RTW88_BW_40), 0x22);

    // 5 GHz, centre 42 of group 0: 20 and 40 MHz; at 80 the mean of groups 0 and 1, 30h and 34h, and its difference.
    EXPECT_EQ(rtw88_tx_power_index_bw(&e, 42, RTW88_RATE_MCS0, RTW88_BW_20), 0x31);
    EXPECT_EQ(rtw88_tx_power_index_bw(&e, 46, RTW88_RATE_MCS7, RTW88_BW_40), 0x34);
    EXPECT_EQ(rtw88_tx_power_index_bw(&e, 42, RTW88_RATE_VHT1SS_MCS9, RTW88_BW_80), 0x34);
    EXPECT_EQ(rtw88_tx_power_index_bw(&e, 42, RTW88_RATE_54M, RTW88_BW_80), 0x2E);
}

TEST(Rtw88Phy, SettingsOfTheChannelsWidths)
{
    rtw88_channel_width w;

    // 20 MHz: nothing of a primary channel's place, the RX DFIR of 20.
    rtw88_channel_width_settings(36, 36, RTW88_BW_20, &w);
    EXPECT_EQ(w.primary_index, 0);
    EXPECT_EQ(w.data_sc, 0x00);
    EXPECT_EQ(w.rfmod, 0u);
    EXPECT_EQ(w.adcclk_keep, 0xFFCFFC00u);
    EXPECT_EQ(w.adcclk_set, 0x10010000u);
    EXPECT_EQ(w.rxsb, -1);
    EXPECT_EQ(w.rf18_bw, 0xC00u);
    EXPECT_EQ(w.acbbrxfir, 2);
    EXPECT_EQ(w.txdfir, 1);
    EXPECT_EQ(w.chfir, 0);

    // 40 MHz of 44 and 48: the primary below the centre, the lower 20 MHz.
    rtw88_channel_width_settings(44, 46, RTW88_BW_40, &w);
    EXPECT_EQ(w.primary_index, 2);
    EXPECT_EQ(w.data_sc, 0x02);
    EXPECT_EQ(w.rfmod, 0x80u);
    EXPECT_EQ(w.adcclk_keep, 0xFF3FF300u);
    EXPECT_EQ(w.adcclk_set, 0x20020009u);
    EXPECT_EQ(w.rxsb, 0);
    EXPECT_EQ(w.rf18_bw, 0x800u);
    EXPECT_EQ(w.acbbrxfir, 2);
    EXPECT_EQ(w.txdfir, 0);
    EXPECT_EQ(w.chfir, 0);

    // 40 MHz of 2.4 GHz's 2 and 6, the secondary below: the upper 20 MHz, REG_RXSB's bit set.
    rtw88_channel_width_settings(6, 4, RTW88_BW_40, &w);
    EXPECT_EQ(w.primary_index, 1);
    EXPECT_EQ(w.data_sc, 0x01);
    EXPECT_EQ(w.adcclk_set, 0x20020005u);
    EXPECT_EQ(w.rxsb, 1);

    // 80 MHz of 36 to 48, centred on 42: 44 is the upper 20 MHz of the upper 40.
    rtw88_channel_width_settings(44, 42, RTW88_BW_80, &w);
    EXPECT_EQ(w.primary_index, 1);
    EXPECT_EQ(w.data_sc, 0x91);
    EXPECT_EQ(w.rfmod, 0x100u);
    EXPECT_EQ(w.adcclk_keep, 0xFCFFCF00u);
    EXPECT_EQ(w.adcclk_set, 0x40040006u);
    EXPECT_EQ(w.rf18_bw, 0x400u);
    EXPECT_EQ(w.acbbrxfir, 1);
    EXPECT_EQ(w.txdfir, 0);
    EXPECT_EQ(w.chfir, 1);

    // 36 the lowest, of the lower 40; 48 the uppermost; 40 the lower of the lower 40.
    rtw88_channel_width_settings(36, 42, RTW88_BW_80, &w);
    EXPECT_EQ(w.primary_index, 4);
    EXPECT_EQ(w.data_sc, 0xA4);
    EXPECT_EQ(w.adcclk_set, 0x40040012u);
    rtw88_channel_width_settings(48, 42, RTW88_BW_80, &w);
    EXPECT_EQ(w.data_sc, 0x93);
    rtw88_channel_width_settings(40, 42, RTW88_BW_80, &w);
    EXPECT_EQ(w.data_sc, 0xA2);
}

}  // namespace