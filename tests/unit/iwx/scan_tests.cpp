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
 * @brief Tests of IWX.SYS's firmware scan (D345): SCAN_REQ_UMAC of 2.4 and 5 GHz, with the passive scan of 6 GHz's
 * preferred scanning channels, and of 6 GHz with the access points neighbours reported.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "iwx.h"

namespace
{

const uint8_t own[6] = {0x4C, 0x03, 0x4F, 0xA0, 0x06, 0xA9};

/// 2.4 GHz's 13 channels and 5 GHz's 25, as the AX210 has them in Spain.
std::vector<uint16_t> low_bands()
{
    std::vector<uint16_t> mhz;

    for(unsigned n = 1; n <= 13; n++) mhz.push_back((uint16_t)(2407 + 5 * n));

    for(unsigned n : {36,  40,  44,  48,  52,  56,  60,  64,  100, 104, 108, 112, 116,
                      120, 124, 128, 132, 136, 140, 144, 149, 153, 157, 161, 165})
        mhz.push_back((uint16_t)(5000 + 5 * n));

    return mhz;
}

/// 6 GHz's 59 channels of 20 MHz, 1 to 233.
std::vector<uint16_t> six_ghz()
{
    std::vector<uint16_t> mhz;

    for(unsigned n = 1; n <= 233; n += 4) mhz.push_back((uint16_t)(5950 + 5 * n));

    return mhz;
}

iwx_scan_params params(const std::vector<uint16_t> &mhz)
{
    iwx_scan_params p;

    memset(&p, 0, sizeof(p));
    p.mhz          = mhz.data();
    p.count        = (unsigned)mhz.size();
    p.max_channels = 67;
    p.mac          = own;
    return p;
}

}  // namespace

TEST(IwxScan, SizesAreTheFirmwares)
{
    // SCAN_REQUEST_CMD_UMAC_API_S_VER_14 to 17: their parts, and the whole.
    EXPECT_EQ(sizeof(iwx_scan_general_params_v11), 36u);
    EXPECT_EQ(sizeof(iwx_scan_channel_params_v7), 540u);
    EXPECT_EQ(sizeof(iwx_scan_periodic_parms_v1), 12u);
    EXPECT_EQ(sizeof(iwx_scan_probe_params_v4), 1344u);
    EXPECT_EQ(sizeof(iwx_scan_req_umac_v17), 1940u);
    EXPECT_EQ(sizeof(iwx_scan_req_umac_v14), sizeof(iwx_scan_req_umac_v17));
    EXPECT_EQ(sizeof(iwx_scan_config), 12u);
}

TEST(IwxScan, PreferredScanningChannels)
{
    EXPECT_FALSE(iwx_psc(5955));  // 1
    EXPECT_TRUE(iwx_psc(5975));   // 5
    EXPECT_FALSE(iwx_psc(5935));  // 2
    EXPECT_TRUE(iwx_psc(6375));   // 85
    EXPECT_FALSE(iwx_psc(6395));  // 89
    EXPECT_TRUE(iwx_psc(7095));   // 229
    EXPECT_FALSE(iwx_psc(5180));
    EXPECT_FALSE(iwx_psc(2437));
}

TEST(IwxScan, ShortSsidIsTheCrc32)
{
    // The CRC-32's check value, and an SSID's.
    EXPECT_EQ(iwx_short_ssid((const uint8_t *)"123456789", 9), 0xCBF43926u);
    EXPECT_EQ(iwx_short_ssid(nullptr, 0), 0u);
}

TEST(IwxScan, RefusesVersionsItDoesNotKnow)
{
    auto                  mhz = low_bands();
    auto                  p   = params(mhz);
    iwx_scan_req_umac_v17 cmd;

    EXPECT_EQ(iwx_build_scan(&cmd, 13, &p, nullptr), 0u);
    EXPECT_EQ(iwx_build_scan(&cmd, 18, &p, nullptr), 0u);
    EXPECT_EQ(iwx_build_scan(&cmd, 15, &p, nullptr), sizeof(cmd));
}

TEST(IwxScan, TwoBandsOfVersion15)
{
    auto                  mhz = low_bands();
    auto                  p   = params(mhz);
    iwx_scan_req_umac_v17 cmd;
    unsigned              count = 0;

    ASSERT_EQ(iwx_build_scan(&cmd, 15, &p, &count), sizeof(cmd));
    EXPECT_EQ(count, 38u);

    const auto &gp = cmd.scan_params.general_params;
    const auto &cp = cmd.scan_params.channel_params;

    EXPECT_EQ(cmd.ooc_priority, (uint32_t)IWX_SCAN_PRIORITY_EXT_6);
    EXPECT_EQ(gp.flags, IWX_UMAC_SCAN_GEN_FLAGS_V2_PASS_ALL | IWX_UMAC_SCAN_GEN_FLAGS_V2_NTFY_ITER_COMPLETE |
                            IWX_UMAC_SCAN_GEN_FLAGS_V2_ADAPTIVE_DWELL);
    EXPECT_EQ(gp.active_dwell[0], 10);
    EXPECT_EQ(gp.passive_dwell[1], 110);
    EXPECT_EQ(gp.adwell_max_budget, 300);
    EXPECT_EQ(cp.count, 38);
    EXPECT_EQ(cp.flags, IWX_SCAN_CHANNEL_FLAG_ENABLE_CHAN_ORDER);
    EXPECT_EQ(cmd.scan_params.periodic_params.schedule[0].iter_count, 1);

    // Before version 17 the band is in the byte after the channel's number, psd_20's from it.
    EXPECT_EQ(cp.channel_config[0].channel_num, 1);
    EXPECT_EQ(cp.channel_config[0].psd_20, IWX_PHY_BAND_24);
    EXPECT_EQ(cp.channel_config[0].flags, 0u);
    EXPECT_EQ(cp.channel_config[0].iter_count, 1);
    EXPECT_EQ(cp.channel_config[13].channel_num, 36);
    EXPECT_EQ(cp.channel_config[13].psd_20, IWX_PHY_BAND_5);
    EXPECT_EQ(cp.channel_config[37].channel_num, 165);

    // Nobody named: no direct SSID.
    EXPECT_EQ(cmd.scan_params.probe_params.direct_scan[0].len, 0);
}

TEST(IwxScan, Version17PutsTheBandInTheFlags)
{
    auto                  mhz = low_bands();
    auto                  p   = params(mhz);
    iwx_scan_req_umac_v17 cmd;

    ASSERT_EQ(iwx_build_scan(&cmd, 17, &p, nullptr), sizeof(cmd));

    const auto &cp = cmd.scan_params.channel_params;

    EXPECT_EQ(cp.channel_config[0].flags, (uint32_t)IWX_PHY_BAND_24 << 30);
    EXPECT_EQ(cp.channel_config[0].psd_20, IWX_SCAN_PSD_RESERVED);
    EXPECT_EQ(cp.channel_config[13].flags, (uint32_t)IWX_PHY_BAND_5 << 30);
}

TEST(IwxScan, ANetworkNamedIsProbedForOnEveryChannel)
{
    auto                  mhz = low_bands();
    auto                  p   = params(mhz);
    iwx_scan_req_umac_v17 cmd;

    p.ssid        = (const uint8_t *)"Claunia.com";
    p.ssid_length = 11;
    ASSERT_EQ(iwx_build_scan(&cmd, 15, &p, nullptr), sizeof(cmd));

    const auto &pb = cmd.scan_params.probe_params;

    EXPECT_EQ(pb.direct_scan[0].id, 0);
    EXPECT_EQ(pb.direct_scan[0].len, 11);
    EXPECT_EQ(memcmp(pb.direct_scan[0].ssid, "Claunia.com", 11), 0);
    EXPECT_EQ(cmd.scan_params.channel_params.channel_config[5].flags, 1u);
    EXPECT_TRUE(cmd.scan_params.general_params.flags & IWX_UMAC_SCAN_GEN_FLAGS_V2_USE_ALL_RX_CHAINS);
    EXPECT_EQ(cmd.scan_params.general_params.adwell_max_budget, 100);
}

TEST(IwxScan, PassiveScanOfSixGhzAddsItsPreferredChannels)
{
    auto                  mhz = low_bands();
    auto                  p   = params(mhz);
    iwx_scan_req_umac_v17 cmd;
    unsigned              count = 0;

    p.passive_6ghz = true;
    ASSERT_EQ(iwx_build_scan(&cmd, 15, &p, &count), sizeof(cmd));
    EXPECT_EQ(count, 38u + 15u);
    EXPECT_TRUE(cmd.scan_params.general_params.flags & IWX_UMAC_SCAN_GEN_FLAGS_V2_6GHZ_PASSIVE_SCAN);

    const auto &c = cmd.scan_params.channel_params.channel_config;

    EXPECT_EQ(c[38].channel_num, 5);
    EXPECT_EQ(c[38].psd_20, IWX_PHY_BAND_6);
    EXPECT_EQ(c[38].flags, 0u);
    EXPECT_EQ(c[43].channel_num, 85);
    EXPECT_EQ(c[52].channel_num, 229);

    // The firmware's limit leaves the last out.
    p.max_channels = 40;
    ASSERT_EQ(iwx_build_scan(&cmd, 15, &p, &count), sizeof(cmd));
    EXPECT_EQ(count, 40u);
}

TEST(IwxScan, SixGhzProbesTheAccessPointsReported)
{
    auto                  mhz = six_ghz();
    auto                  p   = params(mhz);
    iwx_scan_req_umac_v17 cmd;
    unsigned              count = 0;
    iwx_scan_ap           aps[2];

    memset(aps, 0, sizeof(aps));

    // The router's on channel 85, a preferred one, and another's on channel 1, which is not.
    const uint8_t router[6] = {0x36, 0xC5, 0x99, 0xE1, 0xA1, 0x56};
    const uint8_t other[6]  = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};

    memcpy(aps[0].bssid, router, 6);
    aps[0].mhz        = 6375;
    aps[0].short_ssid = iwx_short_ssid((const uint8_t *)"Claunia.com", 11);
    aps[0].flags      = IWX_SCAN_AP_SHORT_SSID;
    memcpy(aps[1].bssid, other, 6);
    aps[1].mhz     = 5955;
    p.aps          = aps;
    p.ap_count     = 2;
    p.ssid         = (const uint8_t *)"Claunia.com";
    p.ssid_length  = 11;
    p.hidden_6ghz  = true;
    p.passive_6ghz = true;  // Not of a 6 GHz scan.

    ASSERT_EQ(iwx_build_scan(&cmd, 15, &p, &count), sizeof(cmd));

    // Channel 1, reported, and the 15 preferred ones: no other.
    EXPECT_EQ(count, 16u);
    EXPECT_FALSE(cmd.scan_params.general_params.flags & IWX_UMAC_SCAN_GEN_FLAGS_V2_6GHZ_PASSIVE_SCAN);

    const auto &pb = cmd.scan_params.probe_params;

    // The name's short SSID first, which the router's is too; the BSSIDs.
    EXPECT_EQ(pb.short_ssid_num, 1);
    EXPECT_EQ(pb.short_ssid[0], aps[0].short_ssid);
    EXPECT_EQ(pb.direct_scan[0].len, 11);
    EXPECT_EQ(pb.bssid_num, 2);
    EXPECT_EQ(memcmp(pb.bssid_array[0], router, 6), 0);
    EXPECT_EQ(memcmp(pb.bssid_array[1], other, 6), 0);

    const auto &cp = cmd.scan_params.channel_params;

    EXPECT_EQ(cp.flags, 0);

    // Channel 1: its access point's BSSID, and the name; channel 5, preferred: the name; 85: the router and the name.
    EXPECT_EQ(cp.channel_config[0].channel_num, 1);
    EXPECT_EQ(cp.channel_config[0].psd_20, IWX_PHY_BAND_6);
    EXPECT_EQ(cp.channel_config[0].flags, 2u | 1u << 16);
    EXPECT_EQ(cp.channel_config[1].channel_num, 5);
    EXPECT_EQ(cp.channel_config[1].flags, 1u << 16);
    EXPECT_EQ(cp.channel_config[6].channel_num, 85);
    EXPECT_EQ(cp.channel_config[6].flags, 1u | 1u << 16);
}

TEST(IwxScan, SixGhzWithoutANameListensForAny)
{
    auto                  mhz = six_ghz();
    auto                  p   = params(mhz);
    iwx_scan_req_umac_v17 cmd;
    unsigned              count = 0;

    ASSERT_EQ(iwx_build_scan(&cmd, 17, &p, &count), sizeof(cmd));
    EXPECT_EQ(count, 15u);
    EXPECT_EQ(cmd.scan_params.channel_params.flags, IWX_SCAN_CHANNEL_FLAG_6G_PSC_NO_FILTER);
    EXPECT_EQ(cmd.scan_params.channel_params.channel_config[0].flags, (uint32_t)IWX_PHY_BAND_6 << 30);
    EXPECT_EQ(cmd.scan_params.probe_params.short_ssid_num, 0);
}

TEST(IwxScan, ProbeRequestHasEachBandsElements)
{
    auto                  mhz = low_bands();
    auto                  p   = params(mhz);
    iwx_scan_req_umac_v17 cmd;
    iwx_he_caps           he;

    memset(&he, 0, sizeof(he));
    he.he        = true;
    he.phy[0]    = 0x0E;
    he.mcs[0]    = 0xFFFA;
    he.mcs[1]    = 0xFFFA;
    he.mcs[2]    = 0xFFFA;
    he.mcs[3]    = 0xFFFA;
    he.band_6ghz = 0x061D;
    p.he         = &he;
    p.ds_param   = true;
    ASSERT_EQ(iwx_build_scan(&cmd, 15, &p, nullptr), sizeof(cmd));

    const auto    &preq = cmd.scan_params.probe_params.preq;
    const uint8_t *b    = preq.buf;

    // A probe request to everyone from the device, its SSID empty.
    EXPECT_EQ(b[0], 0x40);
    EXPECT_EQ(memcmp(b + 10, own, 6), 0);
    EXPECT_EQ(b[4], 0xFF);
    EXPECT_EQ(preq.mac_header.len, 26);
    EXPECT_EQ(b[24], 0);
    EXPECT_EQ(b[25], 0);

    // 2.4 GHz: Supported Rates of 8, Extended of 4, DS Parameter Set.
    EXPECT_EQ(preq.band_data[0].offset, 26);
    EXPECT_EQ(preq.band_data[0].len, 10 + 6 + 3);
    EXPECT_EQ(b[26], 1);
    EXPECT_EQ(b[36], 50);
    EXPECT_EQ(b[42], 3);

    // 5 GHz: OFDM's eight; 6 GHz: those and the HE 6 GHz Band Capabilities.
    EXPECT_EQ(preq.band_data[1].len, 10);
    EXPECT_EQ(b[preq.band_data[1].offset + 2], 0x0C);
    EXPECT_EQ(preq.band_data[2].len, 10 + 5);
    EXPECT_EQ(b[preq.band_data[2].offset + 10], 255);
    EXPECT_EQ(b[preq.band_data[2].offset + 12], 59);
    EXPECT_EQ(b[preq.band_data[2].offset + 13], 0x1D);

    // Every band: the HE capabilities, with the 160 MHz maps.
    EXPECT_EQ(preq.common_data.len, 2 + 1 + 6 + 11 + 8);
    EXPECT_EQ(b[preq.common_data.offset], 255);
    EXPECT_EQ(b[preq.common_data.offset + 2], 35);
}