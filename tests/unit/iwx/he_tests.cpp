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
 * @file he_tests.cpp
 * @brief Tests of IWX.SYS's wider channels, 6 GHz and 802.11ax: the PHY context of 40, 80 and 160 MHz channels at 5
 * and 6 GHz, the device's HE capabilities of its NVM, ADD_STA's widths, TLC_MNG_CONFIG of an HE node and of an HT one
 * on 40 MHz, the HE rates the firmware tells, and MCC_UPDATE of a country; byte for byte against the firmware's
 * structures.
 */

#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "iwx.h"

namespace
{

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

/** The PHY context's width and control position of @p def. */
std::pair<int, int> info(iwx_chandef def)
{
    uint8_t width, pos;

    iwx_chandef_info(&def, &width, &pos);
    return {width, pos};
}

TEST(IwxHe, ControlChannelPositions)
{
    // 20 MHz: no position to tell.
    EXPECT_EQ(info({2437, 20, 2437}),
              std::make_pair(int(IWX_PHY_VHT_CHANNEL_MODE20), int(IWX_PHY_VHT_CTRL_POS_1_BELOW)));

    // 40 MHz: 5 GHz's 36 and 40 around 38.
    EXPECT_EQ(info({5180, 40, 5190}),
              std::make_pair(int(IWX_PHY_VHT_CHANNEL_MODE40), int(IWX_PHY_VHT_CTRL_POS_1_BELOW)));
    EXPECT_EQ(info({5200, 40, 5190}),
              std::make_pair(int(IWX_PHY_VHT_CHANNEL_MODE40), int(IWX_PHY_VHT_CTRL_POS_1_ABOVE)));

    // 80 MHz: 6 GHz's 33 to 45 around 39.
    EXPECT_EQ(info({6115, 80, 6145}),
              std::make_pair(int(IWX_PHY_VHT_CHANNEL_MODE80), int(IWX_PHY_VHT_CTRL_POS_2_BELOW)));
    EXPECT_EQ(info({6135, 80, 6145}),
              std::make_pair(int(IWX_PHY_VHT_CHANNEL_MODE80), int(IWX_PHY_VHT_CTRL_POS_1_BELOW)));
    EXPECT_EQ(info({6175, 80, 6145}),
              std::make_pair(int(IWX_PHY_VHT_CHANNEL_MODE80), int(IWX_PHY_VHT_CTRL_POS_2_ABOVE)));

    // 160 MHz: 6 GHz's 33 to 61 around 47.
    EXPECT_EQ(info({6115, 160, 6185}),
              std::make_pair(int(IWX_PHY_VHT_CHANNEL_MODE160), int(IWX_PHY_VHT_CTRL_POS_4_BELOW)));
    EXPECT_EQ(info({6135, 160, 6185}),
              std::make_pair(int(IWX_PHY_VHT_CHANNEL_MODE160), int(IWX_PHY_VHT_CTRL_POS_3_BELOW)));
    EXPECT_EQ(info({6195, 160, 6185}),
              std::make_pair(int(IWX_PHY_VHT_CHANNEL_MODE160), int(IWX_PHY_VHT_CTRL_POS_1_ABOVE)));
    EXPECT_EQ(info({6255, 160, 6185}),
              std::make_pair(int(IWX_PHY_VHT_CHANNEL_MODE160), int(IWX_PHY_VHT_CTRL_POS_4_ABOVE)));
}

TEST(IwxHe, PhyContextAt6GhzOf160Mhz)
{
    iwx_command c;
    iwx_chandef def = {6135, 160, 6185};

    // The ultra high band's command, on the 5 GHz LMAC with CDB, the chains left to RLC_CONFIG.
    ASSERT_TRUE(iwx_build_phy_context(&c, IWX_FW_CTXT_ACTION_MODIFY, &def, 3, true, true, 4, true, 2));
    EXPECT_EQ(c.id, uint32_t(IWX_PHY_CONTEXT_CMD));
    ASSERT_EQ(c.length, sizeof(iwx_phy_context_cmd_uhb));

    // ID and color 0, action modify (2), channel 37, band 6 GHz (2), width 160 (3), control 3 below (2), LMAC 1.
    EXPECT_EQ(hex(c.data, c.length), "00000000"
                                     "02000000"
                                     "25000000"
                                     "02030200"
                                     "01000000"
                                     "00000000"
                                     "00000000"
                                     "00000000");

    // 80 MHz, the primary 80 of the same channel, with the chains in the PHY context.
    def = {6135, 80, 6145};
    ASSERT_TRUE(iwx_build_phy_context(&c, IWX_FW_CTXT_ACTION_ADD, &def, 3, true, true, 4, false, 2));

    iwx_phy_context_cmd_uhb u = as<iwx_phy_context_cmd_uhb>(c);

    EXPECT_EQ(u.ci.channel, 37u);
    EXPECT_EQ(u.ci.band, IWX_PHY_BAND_6);
    EXPECT_EQ(u.ci.width, IWX_PHY_VHT_CHANNEL_MODE80);
    EXPECT_EQ(u.ci.ctrl_pos, IWX_PHY_VHT_CTRL_POS_1_BELOW);
    EXPECT_EQ(u.rxchain_info, uint32_t(3 << IWX_PHY_RX_CHAIN_VALID_POS | 2 << IWX_PHY_RX_CHAIN_CNT_POS |
                                       2 << IWX_PHY_RX_CHAIN_MIMO_CNT_POS));

    // 6 GHz's channel 2, of 20 MHz.
    def = {5935, 20, 5935};
    ASSERT_TRUE(iwx_build_phy_context(&c, IWX_FW_CTXT_ACTION_ADD, &def, 3, true, false, 3, true, 1));
    u = as<iwx_phy_context_cmd_uhb>(c);
    EXPECT_EQ(u.ci.channel, 2u);
    EXPECT_EQ(u.ci.band, IWX_PHY_BAND_6);
    EXPECT_EQ(u.lmac_id, uint32_t(IWX_LMAC_24G_INDEX));

    // Without the ultra high band's channel information, 6 GHz cannot be told.
    def = {6135, 20, 6135};
    EXPECT_FALSE(iwx_build_phy_context(&c, IWX_FW_CTXT_ACTION_ADD, &def, 3, false, true, 4, false, 1));
}

TEST(IwxHe, PhyContextAt5GhzOf40Mhz)
{
    iwx_command c;
    iwx_chandef def = {5200, 40, 5190};

    // The first version's channel information: band 5 GHz (0), channel 40, width 40 (1), control above (4).
    ASSERT_TRUE(iwx_build_phy_context(&c, IWX_FW_CTXT_ACTION_ADD, &def, 3, false, true, 4, true, 1));
    ASSERT_EQ(c.length, sizeof(iwx_phy_context_cmd));
    EXPECT_EQ(hex(c.data, c.length), "00000000"
                                     "01000000"
                                     "00280104"
                                     "01000000"
                                     "00000000"
                                     "00000000"
                                     "00000000");
}

/** An AX210's NVM: both bands, 802.11n, ac and ax. */
iwx_nvm ax210()
{
    iwx_nvm n = {};

    n.band_24 = n.band_5 = n.ht = n.vht = n.he = true;
    return n;
}

TEST(IwxHe, CapabilitiesOfTheNvm)
{
    iwx_nvm     n = ax210();
    iwx_ht_caps ht;
    iwx_he_caps he;
    iwx_channel channels[2] = {
        {5180, 36, IWX_CHANNEL_NO_160MHZ},
        {5955,  1,                     0}
    };

    ASSERT_TRUE(iwx_ht_capabilities(&n, 3, 3, &ht));
    ASSERT_TRUE(iwx_he_capabilities(&n, &ht, 3, true, channels, 2, &he));
    EXPECT_TRUE(he.mimo);
    // Trigger frames answered after 16 us of MAC padding, as the firmware needs.
    EXPECT_EQ(hex(he.mac, 6), "000800000000");

    // 40 at 2.4 GHz, 40/80 and 160 at 5 and 6; LDPC, 1x HE-LTF with 0.8 us; STBC Rx and Tx; 16 us of padding.
    EXPECT_EQ(hex(he.phy, 11), "0e600c00000000000080"
                               "00");
    EXPECT_EQ(he.mcs[0], 0xFFFA);
    EXPECT_EQ(he.mcs[1], 0xFFFA);
    EXPECT_EQ(he.mcs[2], 0xFFFA);
    EXPECT_EQ(he.mcs[3], 0xFFFA);
    EXPECT_EQ(he.mcs[4], 0xFFFF);

    // 4 us between MPDUs, A-MPDUs of 64 KiB, MPDUs of 3895 bytes, SM power save off.
    EXPECT_EQ(he.band_6ghz, 0x061D);

    // No channel of 160 MHz, one antenna, no 6 GHz.
    channels[1].flags = IWX_CHANNEL_NO_160MHZ;
    ASSERT_TRUE(iwx_ht_capabilities(&n, 1, 1, &ht));
    ASSERT_TRUE(iwx_he_capabilities(&n, &ht, 1, false, channels, 2, &he));
    EXPECT_FALSE(he.mimo);
    EXPECT_EQ(he.phy[0], 0x06);
    EXPECT_EQ(he.phy[2], 0x08);
    EXPECT_EQ(he.mcs[0], 0xFFFE);
    EXPECT_EQ(he.mcs[2], 0xFFFF);
    EXPECT_EQ(he.band_6ghz, 0);

    // Not in the SKU.
    n.he = false;
    EXPECT_FALSE(iwx_he_capabilities(&n, &ht, 3, true, channels, 2, &he));
    EXPECT_FALSE(he.he);
}

TEST(IwxHe, McsBitmaps)
{
    EXPECT_EQ(iwx_he_mcs_bitmap(0xFFFA, 0xFFFA, 1), 0x0FFF);
    EXPECT_EQ(iwx_he_mcs_bitmap(0xFFFA, 0xFFFA, 2), 0x0FFF);
    EXPECT_EQ(iwx_he_mcs_bitmap(0xFFFA, 0xFFFA, 3), 0x0000);
    EXPECT_EQ(iwx_he_mcs_bitmap(0xFFF5, 0xFFFA, 1), 0x03FF);
    EXPECT_EQ(iwx_he_mcs_bitmap(0xFFF4, 0xFFFA, 1), 0x00FF);
    EXPECT_EQ(iwx_he_mcs_bitmap(0xFFF4, 0xFFFA, 2), 0x03FF);
    EXPECT_EQ(iwx_he_mcs_bitmap(0xFFFE, 0xFFFA, 2), 0x0000);
}

/** The access point of a 6 GHz network of two streams, 160 MHz, with LDPC and STBC, joined with HE. */
iwx_bss he_network(unsigned width)
{
    iwx_bss       b        = {};
    const uint8_t rates[8] = {0x8C, 0x12, 0x98, 0x24, 0xB0, 0x48, 0x60, 0x6C};

    memcpy(b.rates, rates, sizeof(rates));
    b.rate_count = 8;
    b.qos        = true;
    b.he         = true;
    b.he_phy[0]  = 0x0E;
    b.he_phy[1]  = 0x20;
    b.he_phy[2]  = 0x08;
    b.he_mcs[0] = b.he_mcs[1] = b.he_mcs[2] = b.he_mcs[3] = 0xFFFA;
    b.width                                               = uint16_t(width);
    b.center_mhz                                          = 6185;
    return b;
}

TEST(IwxHe, TlcOfAnHeNode)
{
    iwx_nvm     n = ax210();
    iwx_ht_caps ht;
    iwx_he_caps he;
    iwx_channel channels[1] = {
        {5955, 1, 0}
    };
    iwx_command c;

    ASSERT_TRUE(iwx_ht_capabilities(&n, 3, 3, &ht));
    ASSERT_TRUE(iwx_he_capabilities(&n, &ht, 3, true, channels, 1, &he));

    iwx_bss b = he_network(160);

    ASSERT_TRUE(iwx_build_tlc(&c, 4, &b, &ht, nullptr, &he));
    EXPECT_EQ(c.id, iwx_cmd_id(IWX_TLC_MNG_CONFIG_CMD, IWX_DATA_PATH_GROUP, 0));
    ASSERT_EQ(c.length, sizeof(iwx_tlc_config_cmd_v4));

    // Station 0, 160 MHz (3), HE (3), chains A and B, no short GI, LDPC and STBC (3); the eight OFDM rates of the
    // 11g set's indices 4 to 11; HE-MCS 0 to 11 of one and two streams up to 80 MHz and at 160 MHz; 3895 bytes.
    EXPECT_EQ(hex(c.data, c.length), "00000000"
                                     "03030300"
                                     "0300"
                                     "f00f"
                                     "ff0fff0f0000"
                                     "ff0fff0f0000"
                                     "370f"
                                     "0000");

    // On 80 MHz, the 160 MHz maps left out.
    b = he_network(80);
    ASSERT_TRUE(iwx_build_tlc(&c, 4, &b, &ht, nullptr, &he));

    iwx_tlc_config_cmd_v4 t = as<iwx_tlc_config_cmd_v4>(c);

    EXPECT_EQ(t.max_ch_width, IWX_TLC_MNG_CH_WIDTH_80MHZ);
    EXPECT_EQ(t.ht_rates[IWX_TLC_NSS_1][IWX_TLC_MCS_PER_BW_80], 0x0FFF);
    EXPECT_EQ(t.ht_rates[IWX_TLC_NSS_1][IWX_TLC_MCS_PER_BW_160], 0);

    // Version 3, of the same.
    ASSERT_TRUE(iwx_build_tlc(&c, 3, &b, &ht, nullptr, &he));

    iwx_tlc_config_cmd_v3 v = as<iwx_tlc_config_cmd_v3>(c);

    EXPECT_EQ(v.mode, IWX_TLC_MNG_MODE_HE);
    EXPECT_EQ(v.max_mpdu_len, 3895);
    EXPECT_EQ(v.ht_rates[IWX_TLC_NSS_2][IWX_TLC_MCS_PER_BW_80], 0x0FFF);

    // Without the device's HE capabilities, a legacy node.
    ASSERT_TRUE(iwx_build_tlc(&c, 4, &b, &ht, nullptr, nullptr));
    EXPECT_EQ(as<iwx_tlc_config_cmd_v4>(c).mode, IWX_TLC_MNG_MODE_NON_HT);
}

TEST(IwxHe, TlcOfAnHtNodeOn40Mhz)
{
    iwx_nvm     n = ax210();
    iwx_ht_caps ht;
    iwx_command c;
    iwx_bss     b = {};

    ASSERT_TRUE(iwx_ht_capabilities(&n, 3, 3, &ht));
    b.rates[0]   = 0x82;
    b.rate_count = 1;
    b.ht         = true;
    b.ht_caps    = 0x016E;  // 40 MHz, short GI at 20 and 40 MHz, RX STBC.
    b.rx_mcs[0]  = 0xFF;
    b.rx_mcs[1]  = 0xFF;
    b.width      = 40;

    ASSERT_TRUE(iwx_build_tlc(&c, 4, &b, &ht, nullptr, nullptr));

    iwx_tlc_config_cmd_v4 t = as<iwx_tlc_config_cmd_v4>(c);

    EXPECT_EQ(t.max_ch_width, IWX_TLC_MNG_CH_WIDTH_40MHZ);
    EXPECT_EQ(t.mode, IWX_TLC_MNG_MODE_HT);
    EXPECT_EQ(t.sgi_ch_width_supp, 1 << IWX_TLC_MNG_CH_WIDTH_20MHZ | 1 << IWX_TLC_MNG_CH_WIDTH_40MHZ);
    EXPECT_EQ(t.max_mpdu_len, 3839);

    // An HT node is never wider than 40 MHz.
    b.width = 80;
    ASSERT_TRUE(iwx_build_tlc(&c, 4, &b, &ht, nullptr, nullptr));
    EXPECT_EQ(as<iwx_tlc_config_cmd_v4>(c).max_ch_width, IWX_TLC_MNG_CH_WIDTH_40MHZ);
}

TEST(IwxHe, TlcOfAVhtNodeOn80Mhz)
{
    iwx_nvm      n = ax210();
    iwx_ht_caps  ht;
    iwx_vht_caps vht;
    iwx_command  c;
    iwx_bss      b = {};

    ASSERT_TRUE(iwx_ht_capabilities(&n, 3, 3, &ht));
    ASSERT_TRUE(iwx_vht_capabilities(&n, &ht, 3, &vht));

    // 1 MiB A-MPDUs, short GI at 80 MHz, RX STBC, TX STBC; VHT-MCS 0 to 9 of two streams; no 160 MHz.
    EXPECT_EQ(vht.capabilities, 0x038001A0u);
    EXPECT_EQ(vht.mcs, 0xFFFA);

    b.rates[0]   = 0x8C;
    b.rate_count = 1;
    b.ht         = true;
    b.ht_caps    = 0x016E;
    b.rx_mcs[0]  = 0xFF;
    b.rx_mcs[1]  = 0xFF;
    b.vht        = true;
    b.vht_caps   = 0x03800120;  // Short GI at 80 MHz, RX STBC.
    b.vht_rx_mcs = 0xFFF6;      // VHT-MCS 0 to 9 of one stream, 0 to 8 of two.
    b.width      = 80;

    ASSERT_TRUE(iwx_build_tlc(&c, 4, &b, &ht, &vht, nullptr));

    iwx_tlc_config_cmd_v4 t = as<iwx_tlc_config_cmd_v4>(c);

    EXPECT_EQ(t.mode, IWX_TLC_MNG_MODE_VHT);
    EXPECT_EQ(t.max_ch_width, IWX_TLC_MNG_CH_WIDTH_80MHZ);
    EXPECT_EQ(t.ht_rates[IWX_TLC_NSS_1][IWX_TLC_MCS_PER_BW_80], 0x03FF);
    EXPECT_EQ(t.ht_rates[IWX_TLC_NSS_2][IWX_TLC_MCS_PER_BW_80], 0x01FF);
    EXPECT_EQ(t.sgi_ch_width_supp,
              1 << IWX_TLC_MNG_CH_WIDTH_20MHZ | 1 << IWX_TLC_MNG_CH_WIDTH_40MHZ | 1 << IWX_TLC_MNG_CH_WIDTH_80MHZ);
    EXPECT_EQ(t.flags, IWX_TLC_MNG_CFG_FLAGS_STBC_MSK);
    EXPECT_EQ(t.chains, IWX_TLC_MNG_CHAIN_A_MSK | IWX_TLC_MNG_CHAIN_B_MSK);
    EXPECT_EQ(t.max_mpdu_len, 3895);
}

TEST(IwxHe, AccessPointStationWidths)
{
    iwx_nvm       n = ax210();
    iwx_ht_caps   ht;
    iwx_command   c;
    const uint8_t ap[6] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};

    ASSERT_TRUE(iwx_ht_capabilities(&n, 3, 3, &ht));

    // An HE node at 6 GHz on 160 MHz: FAT_EN 160, MIMO2 by its HE-MCS map.
    iwx_bss b = he_network(160);

    iwx_build_ap_station(&c, ap, true, &b, &ht);

    iwx_add_sta_cmd a = as<iwx_add_sta_cmd>(c);

    EXPECT_EQ(a.station_flags & IWX_STA_FLG_FAT_EN_MSK, uint32_t(IWX_STA_FLG_FAT_EN_160MHZ));
    EXPECT_EQ(a.station_flags & IWX_STA_FLG_MIMO_EN_MSK, uint32_t(IWX_STA_FLG_MIMO_EN_MIMO2));
    EXPECT_EQ(a.station_flags_msk & IWX_STA_FLG_FAT_EN_MSK, uint32_t(IWX_STA_FLG_FAT_EN_MSK));

    b = he_network(80);
    iwx_build_ap_station(&c, ap, true, &b, &ht);
    EXPECT_EQ(as<iwx_add_sta_cmd>(c).station_flags & IWX_STA_FLG_FAT_EN_MSK, uint32_t(IWX_STA_FLG_FAT_EN_80MHZ));

    // A legacy node: 20 MHz.
    iwx_bss legacy = {};

    iwx_build_ap_station(&c, ap, true, &legacy, &ht);
    EXPECT_EQ(as<iwx_add_sta_cmd>(c).station_flags & IWX_STA_FLG_FAT_EN_MSK, uint32_t(IWX_STA_FLG_FAT_EN_20MHZ));
}

TEST(IwxHe, StationMacOfAnHeNode)
{
    iwx_command   c;
    const uint8_t own[6] = {0x00, 0x1B, 0x21, 0x33, 0x44, 0x55};
    iwx_bss       b      = he_network(160);

    // TGN for an HE node at 6 GHz, without HT; short slot, no CCK ack rate.
    iwx_build_station_mac(&c, IWX_FW_CTXT_ACTION_MODIFY, own, &b, 6135, true);

    iwx_mac_ctx_cmd m = as<iwx_mac_ctx_cmd>(c);

    EXPECT_TRUE(m.qos_flags & IWX_MAC_QOS_FLG_TGN);
    EXPECT_EQ(m.short_slot, uint32_t(IWX_MAC_FLG_SHORT_SLOT));
    EXPECT_EQ(m.cck_rates, 1u);
}

TEST(IwxHe, RatesTheFirmwareTells)
{
    iwx_rate r;

    // rate_n_flags' second version: HE (4), HE-MCS 11, two streams, 160 MHz, SU, 4x HE-LTF with 0.8 us (4).
    iwx_rate_info(IWX_RATE_MCS_HE_MSK | 11 | IWX_RATE_MCS_NSS_MSK | IWX_RATE_MCS_CHAN_WIDTH_160 |
                      4u << IWX_RATE_MCS_HE_GI_LTF_POS,
                  true, &r);
    EXPECT_TRUE(r.he);
    EXPECT_EQ(r.mcs, 11);
    EXPECT_EQ(r.nss, 2);
    EXPECT_EQ(r.width, 160);
    EXPECT_EQ(r.gi, 0);
    EXPECT_EQ(r.ltf, 4);
    EXPECT_EQ(r.kbps, 2401961u);

    // HE-MCS 11, two streams, 20 MHz, 2x HE-LTF with 0.8 us: 286.8 Mbit/s.
    iwx_rate_info(IWX_RATE_MCS_HE_MSK | 11 | IWX_RATE_MCS_NSS_MSK | 1u << IWX_RATE_MCS_HE_GI_LTF_POS, true, &r);
    EXPECT_EQ(r.kbps, 286765u);
    EXPECT_EQ(r.ltf, 2);

    // HE-MCS 7, one stream, 80 MHz, 2x HE-LTF with 1.6 us.
    iwx_rate_info(IWX_RATE_MCS_HE_MSK | 7 | IWX_RATE_MCS_CHAN_WIDTH_80 | 2u << IWX_RATE_MCS_HE_GI_LTF_POS, true, &r);
    EXPECT_EQ(r.gi, 1);
    EXPECT_EQ(r.kbps, 340278u);

    // An MU PPDU's 0: 4x HE-LTF with 0.8 us.
    iwx_rate_info(IWX_RATE_MCS_HE_MSK | 5 | IWX_RATE_MCS_HE_TYPE_MU, true, &r);
    EXPECT_EQ(r.gi, 0);
    EXPECT_EQ(r.ltf, 4);

    // The first version: HE (bit 10), HE-MCS 9, two streams (bits 4-5), 80 MHz, 4x HE-LTF with 3.2 us.
    iwx_rate_info(1u << IWX_RATE_MCS_HE_POS_V1 | 9 | 1u << IWX_RATE_VHT_MCS_NSS_POS | IWX_RATE_MCS_CHAN_WIDTH_80_V1 |
                      3u << IWX_RATE_MCS_HE_GI_LTF_POS,
                  false, &r);
    EXPECT_TRUE(r.he);
    EXPECT_EQ(r.mcs, 9);
    EXPECT_EQ(r.nss, 2);
    EXPECT_EQ(r.width, 80);
    EXPECT_EQ(r.gi, 2);
    EXPECT_EQ(r.kbps, 816667u);

    // An HT rate on 40 MHz: width told too.
    iwx_rate_info(IWX_RATE_MCS_HT_MSK | 7 | IWX_RATE_MCS_CHAN_WIDTH_40, true, &r);
    EXPECT_FALSE(r.he);
    EXPECT_EQ(r.width, 40);
    EXPECT_EQ(r.kbps, 135000u);
}

TEST(IwxHe, HeStationContext)
{
    iwx_command c;
    iwx_bss     b = he_network(160);

    // BSS color 5; default PE 2 (8 us), TXOP duration RTS threshold 1023, disabled; the access point's nominal packet
    // padding of 16 us. WMM's EDCA parameters by best effort, background, video, voice.
    b.he_params = 2 | 1023u << 4;
    b.he_color  = 5;
    b.he_phy[9] = 2 << 6;
    b.edca[0]   = {4, 6, 3, 0};
    b.edca[1]   = {4, 10, 7, 0};
    b.edca[2]   = {3, 4, 2, 94};
    b.edca[3]   = {2, 3, 2, 47};

    ASSERT_TRUE(iwx_build_he_sta(&c, 2, &b));
    EXPECT_EQ(c.id, iwx_cmd_id(IWX_STA_HE_CTXT_CMD, IWX_DATA_PATH_GROUP, 0));
    ASSERT_EQ(c.length, sizeof(iwx_he_sta_context_cmd_v2));
    EXPECT_EQ(c.length, 88u);
    EXPECT_EQ(sizeof(iwx_he_sta_context_cmd_v1), 80u);

    // Station 0, TID limit 1, flags PACKET_EXT and NIC_NOT_ACK_ENABLED; no reference BSSID; no HTC nor fragmentation;
    // the thresholds BPSK/BPSK (16 us) for both streams and the four widths; color 5, PE 2, RTS threshold 3FFh; no
    // random access; the trigger-based queues BK, BE, VI, VO; no multiple BSSID set.
    EXPECT_EQ(hex(c.data, c.length), "00010000"
                                     "00210000"
                                     "0000000000000000"
                                     "00000000"
                                     "00000000"
                                     "0000000000000000"
                                     "0000000000000000"
                                     "0502ff03"
                                     "00000000"
                                     "0f00ff030700"
                                     "0000"
                                     "0f003f000300"
                                     "0000"
                                     "07000f000200"
                                     "0000"
                                     "030007000200"
                                     "0000"
                                     "0000000000000000");

    // Version 1 is shorter; color disabled; no padding: no extension, thresholds none.
    b.he_color  = 0x85;
    b.he_phy[9] = 0;
    ASSERT_TRUE(iwx_build_he_sta(&c, 1, &b));
    ASSERT_EQ(c.length, sizeof(iwx_he_sta_context_cmd_v1));

    iwx_he_sta_context_cmd_v1 h = as<iwx_he_sta_context_cmd_v1>(c);

    EXPECT_EQ(h.flags, IWX_STA_CTXT_HE_BSS_COLOR_DIS | IWX_STA_CTXT_HE_NIC_NOT_ACK_ENABLED);
    EXPECT_EQ(h.bss_color, 5);
    EXPECT_EQ(h.pkt_ext.pkt_ext_qam_th[1][3][0], IWX_HE_PKT_EXT_NONE);
    EXPECT_EQ(h.pkt_ext.pkt_ext_qam_th[1][3][1], IWX_HE_PKT_EXT_NONE);

    // 8 us of padding: the low threshold alone; PPE thresholds given: 16 us.
    b.he_phy[9] = 1 << 6;
    ASSERT_TRUE(iwx_build_he_sta(&c, 1, &b));
    h = as<iwx_he_sta_context_cmd_v1>(c);
    EXPECT_EQ(h.pkt_ext.pkt_ext_qam_th[0][0][0], IWX_HE_PKT_EXT_BPSK);
    EXPECT_EQ(h.pkt_ext.pkt_ext_qam_th[0][0][1], IWX_HE_PKT_EXT_NONE);
    b.he_phy[6] = 0x80;
    ASSERT_TRUE(iwx_build_he_sta(&c, 1, &b));
    h = as<iwx_he_sta_context_cmd_v1>(c);
    EXPECT_EQ(h.pkt_ext.pkt_ext_qam_th[0][0][1], IWX_HE_PKT_EXT_BPSK);

    // Not for a node that is not HE, nor of a version not known.
    EXPECT_FALSE(iwx_build_he_sta(&c, 3, &b));
    b.he = false;
    EXPECT_FALSE(iwx_build_he_sta(&c, 2, &b));
}

TEST(IwxHe, MccOfACountry)
{
    iwx_command c;

    iwx_build_mcc(&c, "ES", IWX_MCC_SOURCE_MCC_API);
    EXPECT_EQ(c.id, uint32_t(IWX_MCC_UPDATE_CMD));
    ASSERT_EQ(c.length, sizeof(iwx_mcc_update_cmd));

    // The letters, the first in the high byte; the source; no key.
    EXPECT_EQ(hex(c.data, 4), "5345"
                              "0900");

    iwx_build_mcc(&c, "ZZ", IWX_MCC_SOURCE_GET_CURRENT);
    EXPECT_EQ(hex(c.data, 4), "5a5a"
                              "1000");
}

}  // namespace