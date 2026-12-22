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
 * @file ht40_tests.cpp
 * @brief Tests of IWX.SYS at an 802.11n access point on a 40 MHz channel, at 2.4 and at 5 GHz (D312): the width the
 * layer's choice becomes, the PHY context, ADD_STA, the MAC context's protection and TLC_MNG_CONFIG of an HT node on
 * 40 MHz, byte for byte as OpenBSD's iwx builds them, and the way back to 20 MHz when the firmware refuses the wider
 * PHY context, with the Notify Channel Width frame that tells the access point.
 */

#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "iwx.h"

namespace
{

const uint8_t own[6]   = {0x02, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE};
const uint8_t bssid[6] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};

std::string hex(const void *data, size_t length)
{
    std::string s;
    char        two[3];

    for(size_t i = 0; i < length; i++)
    {
        std::snprintf(two, sizeof(two), "%02x", static_cast<const uint8_t *>(data)[i]);
        s += two;
    }

    return s;
}

template <typename T>
T as(const iwx_command &c)
{
    T t;

    EXPECT_EQ(c.length, sizeof(T));
    memcpy(&t, c.data, sizeof(T));
    return t;
}

/** The AX210's 802.11n, of two antennas. */
iwx_ht_caps device()
{
    iwx_nvm     n = {};
    iwx_ht_caps h;

    n.band_24 = n.band_5 = n.ht = n.vht = n.he = true;
    EXPECT_TRUE(iwx_ht_capabilities(&n, 3, 3, &h));
    return h;
}

/**
 * An 802.11n access point of two streams that operates 40 MHz: its HT capabilities with 40 MHz, both short guard
 * intervals and RX STBC, 20 MHz protection, 11g's rates.
 */
iwx_bss ht_network()
{
    iwx_bss b = {};

    memcpy(b.bssid, bssid, 6);

    const uint8_t rates[] = {0x82, 0x84, 0x8B, 0x96, 0x0C, 0x12, 0x18, 0x24, 0x30, 0x48, 0x60, 0x6C};

    memcpy(b.rates, rates, sizeof(rates));
    b.rate_count    = sizeof(rates);
    b.interval      = 100;
    b.dtim_period   = 1;
    b.aid           = 1;
    b.ht            = true;
    b.qos           = true;
    b.ht_caps       = 0x016E;
    b.ampdu         = 0x17;
    b.rx_mcs[0]     = 0xFF;
    b.rx_mcs[1]     = 0xFF;
    b.ht_protection = 2;

    const iwx_edca wmm[4] = {
        {4, 10, 3,  0},
        {4, 10, 7,  0},
        {3,  4, 2, 94},
        {2,  3, 2, 47}
    };

    memcpy(b.edca, wmm, sizeof(wmm));
    return b;
}

TEST(IwxHt40, TheWidthOfAnHtNetwork)
{
    iwx_bss b = ht_network();

    // 2.4 GHz's channel 1 with its secondary above, centred on channel 3; channel 11 with its secondary below.
    iwx_bss_set_width(&b, 2412, 40, 2422);
    EXPECT_EQ(b.width, 40);
    EXPECT_EQ(b.center_mhz, 2422);
    iwx_bss_set_width(&b, 2462, 40, 2452);
    EXPECT_EQ(b.width, 40);
    EXPECT_EQ(b.center_mhz, 2452);

    // 5 GHz's 36 and 40 around 38.
    iwx_bss_set_width(&b, 5200, 40, 5190);
    EXPECT_EQ(b.width, 40);
    EXPECT_EQ(b.center_mhz, 5190);

    // An HT node is never wider than 40 MHz: an 80 MHz channel told is not its own, and its centre is not one of 40.
    iwx_bss_set_width(&b, 5180, 80, 5210);
    EXPECT_EQ(b.width, 20);
    EXPECT_EQ(b.center_mhz, 5180);

    // 20 MHz, and what is no width or no centre, is the primary channel's 20 MHz.
    iwx_bss_set_width(&b, 2437, 20, 2447);
    EXPECT_EQ(b.width, 20);
    EXPECT_EQ(b.center_mhz, 2437);
    iwx_bss_set_width(&b, 2437, 40, 0);
    EXPECT_EQ(b.width, 20);
    iwx_bss_set_width(&b, 2437, 40, 2437);
    EXPECT_EQ(b.width, 20);
    iwx_bss_set_width(&b, 2437, 40, 2457);
    EXPECT_EQ(b.width, 20);
    iwx_bss_set_width(&b, 2437, 30, 2447);
    EXPECT_EQ(b.width, 20);
    EXPECT_EQ(b.center_mhz, 2437);

    // A legacy network has no width.
    b.ht = false;
    iwx_bss_set_width(&b, 2412, 40, 2422);
    EXPECT_EQ(b.width, 20);
    EXPECT_EQ(b.center_mhz, 2412);

    // 802.11ac takes 80 MHz, at any of its four positions, and no 160; 802.11ax 160.
    b.ht = b.vht = true;
    iwx_bss_set_width(&b, 5240, 80, 5210);
    EXPECT_EQ(b.width, 80);
    EXPECT_EQ(b.center_mhz, 5210);
    iwx_bss_set_width(&b, 5180, 160, 5250);
    EXPECT_EQ(b.width, 20);
    b.he = true;
    iwx_bss_set_width(&b, 5180, 160, 5250);
    EXPECT_EQ(b.width, 160);
    EXPECT_EQ(b.center_mhz, 5250);
}

TEST(IwxHt40, PhyContextAt24Ghz)
{
    iwx_command c;
    iwx_chandef def = {2412, 40, 2422};

    // The AX210's microcode of API 77: version 4, the ultra high band's channel information, the chains by RLC_CONFIG.
    // iwx_phy_ctxt_cmd_uhb_v3_v4(): modify (2), channel 1, band 2.4 GHz (1), width 40 (1), the secondary channel above
    // and so the control channel below (0), on the 2.4 GHz LMAC.
    ASSERT_TRUE(iwx_build_phy_context(&c, IWX_FW_CTXT_ACTION_MODIFY, &def, 3, true, true, 4, true, 2));
    EXPECT_EQ(c.id, uint32_t(IWX_PHY_CONTEXT_CMD));
    ASSERT_EQ(c.length, sizeof(iwx_phy_context_cmd_uhb));
    EXPECT_EQ(hex(c.data, c.length), "00000000"
                                     "02000000"
                                     "01000000"
                                     "01010000"
                                     "00000000"
                                     "00000000"
                                     "00000000"
                                     "00000000");

    // Channel 11 with its secondary below: the control channel above (4).
    def = {2462, 40, 2452};
    ASSERT_TRUE(iwx_build_phy_context(&c, IWX_FW_CTXT_ACTION_MODIFY, &def, 3, true, true, 4, true, 2));
    EXPECT_EQ(hex(c.data, c.length), "00000000"
                                     "02000000"
                                     "0b000000"
                                     "01010400"
                                     "00000000"
                                     "00000000"
                                     "00000000"
                                     "00000000");

    // The AX200's, without the ultra high band, the chains in the command: iwx_phy_ctxt_cmd_v3_v4().
    ASSERT_TRUE(iwx_build_phy_context(&c, IWX_FW_CTXT_ACTION_MODIFY, &def, 3, false, false, 3, false, 2));

    iwx_phy_context_cmd p = as<iwx_phy_context_cmd>(c);

    EXPECT_EQ(p.ci.band, IWX_PHY_BAND_24);
    EXPECT_EQ(p.ci.channel, 11);
    EXPECT_EQ(p.ci.width, IWX_PHY_VHT_CHANNEL_MODE40);
    EXPECT_EQ(p.ci.ctrl_pos, IWX_PHY_VHT_CTRL_POS_1_ABOVE);
    EXPECT_EQ(p.rxchain_info, uint32_t(3 << IWX_PHY_RX_CHAIN_VALID_POS | 2 << IWX_PHY_RX_CHAIN_CNT_POS |
                                       2 << IWX_PHY_RX_CHAIN_MIMO_CNT_POS));
}

TEST(IwxHt40, PhyContextAt5Ghz)
{
    iwx_command c;
    iwx_chandef def = {5220, 40, 5230};

    // Channel 44 with 48 above it, on the 5 GHz LMAC of a firmware with one for each band.
    ASSERT_TRUE(iwx_build_phy_context(&c, IWX_FW_CTXT_ACTION_MODIFY, &def, 3, true, true, 4, true, 2));
    EXPECT_EQ(hex(c.data, c.length), "00000000"
                                     "02000000"
                                     "2c000000"
                                     "00010000"
                                     "01000000"
                                     "00000000"
                                     "00000000"
                                     "00000000");
}

TEST(IwxHt40, TheStationOfAnHtNodeOn40Mhz)
{
    iwx_command c;
    iwx_ht_caps h = device();
    iwx_bss     b = ht_network();

    iwx_bss_set_width(&b, 2412, 40, 2422);
    iwx_build_ap_station(&c, bssid, true, &b, &h);

    iwx_add_sta_cmd a = as<iwx_add_sta_cmd>(c);

    // iwx_add_sta_cmd(): FAT_EN of 40 MHz, MIMO2, A-MPDUs of 64 KiB, 4 microseconds between MPDUs.
    EXPECT_EQ(a.add_modify, 1);
    EXPECT_EQ(a.station_flags, uint32_t(IWX_STA_FLG_FAT_EN_40MHZ | IWX_STA_FLG_MIMO_EN_MIMO2 |
                                        IWX_STA_FLG_MAX_AGG_SIZE_64K | IWX_STA_FLG_AGG_MPDU_DENS_4US));
    EXPECT_EQ(a.station_flags_msk, uint32_t(IWX_STA_FLG_FAT_EN_MSK | IWX_STA_FLG_MIMO_EN_MSK |
                                            IWX_STA_FLG_MAX_AGG_SIZE_MSK | IWX_STA_FLG_AGG_MPDU_DENS_MSK));
}

TEST(IwxHt40, TheMacContextProtects20MhzStations)
{
    iwx_command c;
    iwx_bss     b = ht_network();

    // The HT Operation's 20 MHz protection, 2, on a 40 MHz channel: iwx_mac_ctxt_cmd_common()'s HT and FAT protection.
    iwx_bss_set_width(&b, 5220, 40, 5230);
    iwx_build_station_mac(&c, IWX_FW_CTXT_ACTION_MODIFY, own, &b, 5220, true);
    EXPECT_EQ(as<iwx_mac_ctx_cmd>(c).protection_flags, uint32_t(IWX_MAC_PROT_FLG_HT_PROT | IWX_MAC_PROT_FLG_FAT_PROT));
    EXPECT_EQ(as<iwx_mac_ctx_cmd>(c).qos_flags, uint32_t(IWX_MAC_QOS_FLG_UPDATE_EDCA | IWX_MAC_QOS_FLG_TGN));

    // Without protection, none.
    b.ht_protection = 0;
    iwx_build_station_mac(&c, IWX_FW_CTXT_ACTION_MODIFY, own, &b, 5220, true);
    EXPECT_EQ(as<iwx_mac_ctx_cmd>(c).protection_flags, 0u);
}

TEST(IwxHt40, RateScalingOfAnHtNodeOn40Mhz)
{
    iwx_command c;
    iwx_ht_caps h = device();
    iwx_bss     b = ht_network();

    iwx_bss_set_width(&b, 2412, 40, 2422);

    // Version 4, the AX200's and the AX210's of API 77: iwx_rs_init_v4() of an HT node whose secondary channel is
    // above or below. Station 0, width 40 MHz (1), mode HT (1), chains A and B (3), short GI at 20 and 40 MHz (3),
    // STBC (1), 11g's rates, MCS 0 to 7 of one and of two streams in the places of 80 MHz, MPDUs of 3839 bytes.
    ASSERT_TRUE(iwx_build_tlc(&c, 4, &b, &h, nullptr, nullptr));
    EXPECT_EQ(c.id, iwx_cmd_id(IWX_TLC_MNG_CONFIG_CMD, IWX_DATA_PATH_GROUP, 0));
    ASSERT_EQ(c.length, sizeof(iwx_tlc_config_cmd_v4));
    EXPECT_EQ(hex(c.data, c.length), "00000000"
                                     "01010303"
                                     "0100"
                                     "ff0f"
                                     "ff0000000000"
                                     "ff0000000000"
                                     "ff0e"
                                     "0000");

    iwx_tlc_config_cmd_v4 t = as<iwx_tlc_config_cmd_v4>(c);

    EXPECT_EQ(t.max_ch_width, IWX_TLC_MNG_CH_WIDTH_40MHZ);
    EXPECT_EQ(t.mode, IWX_TLC_MNG_MODE_HT);
    EXPECT_EQ(t.sgi_ch_width_supp, 1 << IWX_TLC_MNG_CH_WIDTH_20MHZ | 1 << IWX_TLC_MNG_CH_WIDTH_40MHZ);
    EXPECT_EQ(t.max_mpdu_len, 3839);

    // An access point without the short guard interval at 40 MHz: at 20 MHz alone.
    b.ht_caps = 0x012E;
    ASSERT_TRUE(iwx_build_tlc(&c, 4, &b, &h, nullptr, nullptr));
    EXPECT_EQ(as<iwx_tlc_config_cmd_v4>(c).sgi_ch_width_supp, 1 << IWX_TLC_MNG_CH_WIDTH_20MHZ);

    // Version 3 has the same width and guard intervals.
    b.ht_caps = 0x016E;
    ASSERT_TRUE(iwx_build_tlc(&c, 3, &b, &h, nullptr, nullptr));

    iwx_tlc_config_cmd_v3 v = as<iwx_tlc_config_cmd_v3>(c);

    EXPECT_EQ(v.max_ch_width, IWX_TLC_MNG_CH_WIDTH_40MHZ);
    EXPECT_EQ(v.sgi_ch_width_supp, 1 << IWX_TLC_MNG_CH_WIDTH_20MHZ | 1 << IWX_TLC_MNG_CH_WIDTH_40MHZ);
    EXPECT_EQ(v.ht_rates[IWX_TLC_NSS_2][IWX_TLC_MCS_PER_BW_80], 0x00FF);
}

TEST(IwxHt40, ARefusedPhyContextGoesBackTo20Mhz)
{
    iwx_command c;
    iwx_ht_caps h = device();
    iwx_bss     b = ht_network();

    iwx_bss_set_width(&b, 2412, 40, 2422);
    EXPECT_TRUE(iwx_bss_narrow(&b, 2412));
    EXPECT_EQ(b.width, 20);
    EXPECT_EQ(b.center_mhz, 2412);
    EXPECT_FALSE(iwx_bss_narrow(&b, 2412));

    // The station, the MAC context and the rate scaling are then of 20 MHz, of an HT node still.
    iwx_build_ap_station(&c, bssid, true, &b, &h);
    EXPECT_EQ(as<iwx_add_sta_cmd>(c).station_flags & IWX_STA_FLG_FAT_EN_MSK, uint32_t(IWX_STA_FLG_FAT_EN_20MHZ));
    EXPECT_EQ(as<iwx_add_sta_cmd>(c).station_flags & IWX_STA_FLG_MIMO_EN_MSK, uint32_t(IWX_STA_FLG_MIMO_EN_MIMO2));

    iwx_build_station_mac(&c, IWX_FW_CTXT_ACTION_MODIFY, own, &b, 2412, true);
    EXPECT_EQ(as<iwx_mac_ctx_cmd>(c).protection_flags, 0u);

    ASSERT_TRUE(iwx_build_tlc(&c, 4, &b, &h, nullptr, nullptr));

    iwx_tlc_config_cmd_v4 t = as<iwx_tlc_config_cmd_v4>(c);

    EXPECT_EQ(t.max_ch_width, IWX_TLC_MNG_CH_WIDTH_20MHZ);
    EXPECT_EQ(t.mode, IWX_TLC_MNG_MODE_HT);
    EXPECT_EQ(t.sgi_ch_width_supp, 1 << IWX_TLC_MNG_CH_WIDTH_20MHZ);
    EXPECT_EQ(t.ht_rates[IWX_TLC_NSS_1][IWX_TLC_MCS_PER_BW_80], 0x00FF);

    // And the PHY context of the primary channel alone.
    iwx_chandef def = {2412, b.width, b.center_mhz};

    ASSERT_TRUE(iwx_build_phy_context(&c, IWX_FW_CTXT_ACTION_MODIFY, &def, 3, true, true, 4, true, 2));
    EXPECT_EQ(as<iwx_phy_context_cmd_uhb>(c).ci.width, IWX_PHY_VHT_CHANNEL_MODE20);
    EXPECT_EQ(as<iwx_phy_context_cmd_uhb>(c).ci.ctrl_pos, IWX_PHY_VHT_CTRL_POS_1_BELOW);
}

TEST(IwxHt40, NotifyChannelWidthTellsTheAccessPoint)
{
    uint8_t frame[IWX_NOTIFY_WIDTH_LENGTH];

    // An action frame to the access point: category HT (7), Notify Channel Width (0), 20 MHz (0).
    ASSERT_EQ(iwx_build_notify_width(frame, own, bssid, false), sizeof(frame));
    EXPECT_EQ(hex(frame, sizeof(frame)), "d0000000"
                                         "021122334455"
                                         "02aabbccddee"
                                         "021122334455"
                                         "0000"
                                         "070000");
    EXPECT_EQ(iwx_header_length(frame), 24u);

    iwx_build_notify_width(frame, own, bssid, true);
    EXPECT_EQ(frame[26], 1);
}

TEST(IwxHt40, TheExtensionChannelBusyAt24GhzNarrows)
{
    // MONITOR_NOTIF of the AX210 on 40 MHz at 2.4 GHz, its frames stopped: type 0, the extension channel's CCA.
    const uint8_t ext_cca[8] = {0, 0, 0, 0, 1, 0, 0, 0};
    uint32_t      type       = 0xFF;

    EXPECT_EQ(iwx_monitor_action(ext_cca, sizeof(ext_cca), 2412, 40, &type), IWX_MONITOR_NARROW);
    EXPECT_EQ(type, (uint32_t)IWX_DP_MON_NOTIF_TYPE_EXT_CCA);

    // Already of 20 MHz, or at 5 and 6 GHz, where the station keeps its width; another type; too short.
    EXPECT_EQ(iwx_monitor_action(ext_cca, sizeof(ext_cca), 2412, 20, &type), IWX_MONITOR_IGNORE);
    EXPECT_EQ(iwx_monitor_action(ext_cca, sizeof(ext_cca), 5220, 80, &type), IWX_MONITOR_NARROW_TX);
    EXPECT_EQ(iwx_monitor_action(ext_cca, sizeof(ext_cca), 6375, 160, &type), IWX_MONITOR_NARROW_TX);
    EXPECT_EQ(iwx_monitor_action(ext_cca, sizeof(ext_cca), 6375, 20, &type), IWX_MONITOR_IGNORE);

    const uint8_t other[8] = {1, 0, 0, 0, 1, 0, 0, 0};

    EXPECT_EQ(iwx_monitor_action(other, sizeof(other), 2412, 40, &type), IWX_MONITOR_IGNORE);
    EXPECT_EQ(type, 1u);
    EXPECT_EQ(iwx_monitor_action(ext_cca, 4, 2412, 40, &type), -1);
}

TEST(IwxHt40, AQueueWithoutTxResponsesStalls)
{
    EXPECT_FALSE(iwx_tx_stalled(0, 1000, 5000));  // Nothing queued.
    EXPECT_FALSE(iwx_tx_stalled(2, 1000, 1000 + IWX_TX_STALL_MS - 1));
    EXPECT_TRUE(iwx_tx_stalled(2, 1000, 1000 + IWX_TX_STALL_MS));
    EXPECT_FALSE(iwx_tx_stalled(2, 5000, 1000));  // A clock behind the start is no stall.
}

}  // namespace