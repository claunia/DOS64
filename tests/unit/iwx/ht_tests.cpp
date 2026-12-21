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
 * @brief Tests of IWX.SYS's 802.11n: the device's HT capabilities of its NVM, and iwx_run()'s commands for an HT node
 * with QoS (the PHY context's chains, ADD_STA, the MAC context, the smart FIFO and TLC_MNG_CONFIG), byte for byte
 * against the firmware's structures, and the rates the firmware tells.
 */

#include <gtest/gtest.h>

#include <cstddef>
#include <cstring>

#include "iwx.h"

namespace
{

/// 2.4 GHz's channel 6, of 20 MHz.
const iwx_chandef ch6 = {2437, 20, 2437};

template <typename T>
T as(const iwx_command &c)
{
    T t;

    EXPECT_EQ(c.length, sizeof(T));
    memcpy(&t, c.data, sizeof(T));
    return t;
}

uint32_t u32(const uint8_t *p) { return uint32_t(p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24); }

uint16_t u16(const uint8_t *p) { return uint16_t(p[0] | p[1] << 8); }

const uint8_t own[6]   = {0x00, 0x1B, 0x21, 0x33, 0x44, 0x55};
const uint8_t bssid[6] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x66};

/** An AX210's NVM: 802.11n, MIMO, antennas A and B. */
iwx_nvm ax210()
{
    iwx_nvm n;

    memset(&n, 0, sizeof(n));
    n.ht           = true;
    n.band_24      = true;
    n.band_5       = true;
    n.valid_tx_ant = 3;
    n.valid_rx_ant = 3;
    return n;
}

/**
 * An 802.11n access point with WMM, as the layer tells of it: its HT capabilities 11EFh (short GI at 20 MHz, RX STBC
 * of one stream), A-MPDUs of 64 KiB with 8 microseconds between MPDUs (1Bh), MCS 0 to 15, protection of mixed mode
 * (3), and WMM's parameters.
 */
iwx_bss ht_access_point()
{
    iwx_bss       b;
    const uint8_t rates[] = {0x82, 0x84, 0x8B, 0x96, 0x0C, 0x12, 0x18, 0x24, 0x30, 0x48, 0x60, 0x6C};

    memset(&b, 0, sizeof(b));
    memcpy(b.bssid, bssid, 6);
    b.interval     = 100;
    b.capabilities = 0x0431;
    b.dtim_period  = 1;
    memcpy(b.rates, rates, sizeof(rates));
    b.rate_count    = sizeof(rates);
    b.aid           = 3;
    b.ht            = true;
    b.qos           = true;
    b.ht_caps       = 0x11EF;
    b.ampdu         = 0x1B;
    b.rx_mcs[0]     = 0xFF;
    b.rx_mcs[1]     = 0xFF;
    b.ht_protection = 3;
    b.edca[0]       = {4, 6, 3, 0};   // Best effort.
    b.edca[1]       = {4, 10, 7, 0};  // Background.
    b.edca[2]       = {3, 4, 1, 94};  // Video.
    b.edca[3]       = {2, 3, 1, 47};  // Voice.
    return b;
}

TEST(IwxHt, CapabilitiesOfTheNvm)
{
    iwx_nvm     n = ax210();
    iwx_ht_caps h;

    // Two antennas: MCS 0 to 15, TX STBC.
    ASSERT_TRUE(iwx_ht_capabilities(&n, 3, 3, &h));
    EXPECT_TRUE(h.ht);
    EXPECT_TRUE(h.mimo);
    EXPECT_TRUE(h.tx_stbc);
    EXPECT_EQ(h.capabilities, 0x01EE);  // With 40 MHz and its short guard interval, as iwx_attach().
    EXPECT_EQ(h.ampdu, 0x17);
    EXPECT_EQ(h.mcs[0], 0xFF);
    EXPECT_EQ(h.mcs[1], 0xFF);
    EXPECT_EQ(h.mcs[2], 0x00);
    EXPECT_EQ(h.mcs[12], 0x01);

    // One antenna receiving: MCS 0 to 7; one sending: no TX STBC.
    ASSERT_TRUE(iwx_ht_capabilities(&n, 1, 1, &h));
    EXPECT_FALSE(h.mimo);
    EXPECT_FALSE(h.tx_stbc);
    EXPECT_EQ(h.capabilities, 0x016E);
    EXPECT_EQ(h.mcs[1], 0x00);

    // MIMO disabled in the SKU.
    n.mimo_disabled = true;
    ASSERT_TRUE(iwx_ht_capabilities(&n, 3, 3, &h));
    EXPECT_FALSE(h.mimo);
    EXPECT_EQ(h.mcs[1], 0x00);

    // No 802.11n.
    n.ht = false;
    EXPECT_FALSE(iwx_ht_capabilities(&n, 3, 3, &h));
    EXPECT_FALSE(h.ht);
    EXPECT_EQ(h.mcs[0], 0x00);
}

TEST(IwxHt, PhyContextOfTwoChains)
{
    iwx_command c;

    // Without RLC_CONFIG: the chains in the PHY context, valid A and B, two idle and two active.
    ASSERT_TRUE(iwx_build_phy_context(&c, IWX_FW_CTXT_ACTION_MODIFY, &ch6, 3, false, true, 4, false, 2));

    iwx_phy_context_cmd p = as<iwx_phy_context_cmd>(c);

    EXPECT_EQ(p.rxchain_info, uint32_t(3 << IWX_PHY_RX_CHAIN_VALID_POS | 2 << IWX_PHY_RX_CHAIN_CNT_POS |
                                       2 << IWX_PHY_RX_CHAIN_MIMO_CNT_POS));
    EXPECT_EQ(p.ci.width, IWX_PHY_VHT_CHANNEL_MODE20);

    iwx_build_rlc(&c, 3, 2);

    iwx_rlc_config_cmd r = as<iwx_rlc_config_cmd>(c);

    EXPECT_EQ(r.rlc.rx_chain_info, p.rxchain_info);
}

TEST(IwxHt, TheAccessPointsStationAsAnHtNode)
{
    iwx_command c;
    iwx_nvm     n = ax210();
    iwx_ht_caps h;
    iwx_bss     b = ht_access_point();

    ASSERT_TRUE(iwx_ht_capabilities(&n, 3, 3, &h));
    iwx_build_ap_station(&c, bssid, true, &b, &h);
    ASSERT_EQ(c.length, 48u);

    // Modified; station_flags at 20, its mask at 24: MIMO2, 64 KiB A-MPDUs (3 << 19), 8 microseconds (6 << 23).
    EXPECT_EQ(c.data[0], 1);
    EXPECT_EQ(c.data[16], IWX_STATION_ID);
    EXPECT_EQ(u32(c.data + 20), 0x10000000u | 3u << 19 | 6u << 23);
    EXPECT_EQ(u32(c.data + 24), uint32_t(IWX_STA_FLG_FAT_EN_MSK | IWX_STA_FLG_MIMO_EN_MSK |
                                         IWX_STA_FLG_MAX_AGG_SIZE_MSK | IWX_STA_FLG_AGG_MPDU_DENS_MSK));
    EXPECT_EQ(u32(c.data + 20),
              uint32_t(IWX_STA_FLG_MIMO_EN_MIMO2 | IWX_STA_FLG_MAX_AGG_SIZE_64K | IWX_STA_FLG_AGG_MPDU_DENS_8US));

    // An access point of one stream: no MIMO2.
    b.rx_mcs[1] = 0;
    iwx_build_ap_station(&c, bssid, true, &b, &h);
    EXPECT_EQ(u32(c.data + 20), uint32_t(IWX_STA_FLG_MAX_AGG_SIZE_64K | IWX_STA_FLG_AGG_MPDU_DENS_8US));

    // A legacy network: none of it.
    b.ht = false;
    iwx_build_ap_station(&c, bssid, true, &b, &h);
    EXPECT_EQ(u32(c.data + 20), 0u);
    EXPECT_EQ(u32(c.data + 24), uint32_t(IWX_STA_FLG_FAT_EN_MSK | IWX_STA_FLG_MIMO_EN_MSK));
}

TEST(IwxHt, MacContextWithQosAndHtProtection)
{
    iwx_command c;
    iwx_bss     b = ht_access_point();

    iwx_build_station_mac(&c, IWX_FW_CTXT_ACTION_MODIFY, own, &b, 2437, true);

    iwx_mac_ctx_cmd m = as<iwx_mac_ctx_cmd>(c);

    // Mixed protection, 3: HT and FAT protection; HT and the network's EDCA, by FIFO: BK 1, BE 2, VI 3, VO 4.
    EXPECT_EQ(m.protection_flags, uint32_t(IWX_MAC_PROT_FLG_HT_PROT | IWX_MAC_PROT_FLG_FAT_PROT));
    EXPECT_EQ(m.qos_flags, uint32_t(IWX_MAC_QOS_FLG_UPDATE_EDCA | IWX_MAC_QOS_FLG_TGN));
    EXPECT_EQ(m.ac[IWX_GEN2_EDCA_TX_FIFO_BE].cw_min, 15);
    EXPECT_EQ(m.ac[IWX_GEN2_EDCA_TX_FIFO_BE].cw_max, 63);
    EXPECT_EQ(m.ac[IWX_GEN2_EDCA_TX_FIFO_BE].aifsn, 3);
    EXPECT_EQ(m.ac[IWX_GEN2_EDCA_TX_FIFO_BK].aifsn, 7);
    EXPECT_EQ(m.ac[IWX_GEN2_EDCA_TX_FIFO_VI].cw_min, 7);
    EXPECT_EQ(m.ac[IWX_GEN2_EDCA_TX_FIFO_VI].aifsn, 1);
    EXPECT_EQ(m.ac[IWX_GEN2_EDCA_TX_FIFO_VI].edca_txop, 94 * 32);
    EXPECT_EQ(m.ac[IWX_GEN2_EDCA_TX_FIFO_VO].cw_min, 3);
    EXPECT_EQ(m.ac[IWX_GEN2_EDCA_TX_FIFO_VO].edca_txop, 47 * 32);
    EXPECT_EQ(m.ac[IWX_GEN2_EDCA_TX_FIFO_VO].fifos_mask, 1 << IWX_GEN2_EDCA_TX_FIFO_VO);

    // No protection, 0, and 20 MHz protection, 2, which only a 40 MHz channel needs.
    b.ht_protection = 0;
    iwx_build_station_mac(&c, IWX_FW_CTXT_ACTION_MODIFY, own, &b, 2437, true);
    m = as<iwx_mac_ctx_cmd>(c);
    EXPECT_EQ(m.protection_flags, 0u);
    b.ht_protection = 2;
    iwx_build_station_mac(&c, IWX_FW_CTXT_ACTION_MODIFY, own, &b, 2437, true);
    m = as<iwx_mac_ctx_cmd>(c);
    EXPECT_EQ(m.protection_flags, 0u);

    // Non-member protection, 1, as mixed.
    b.ht_protection = 1;
    iwx_build_station_mac(&c, IWX_FW_CTXT_ACTION_MODIFY, own, &b, 2437, true);
    m = as<iwx_mac_ctx_cmd>(c);
    EXPECT_EQ(m.protection_flags, uint32_t(IWX_MAC_PROT_FLG_HT_PROT | IWX_MAC_PROT_FLG_FAT_PROT));

    // Without QoS nor HT: the defaults of Table 9-155, no QoS flags.
    b.ht  = false;
    b.qos = false;
    iwx_build_station_mac(&c, IWX_FW_CTXT_ACTION_MODIFY, own, &b, 2437, true);
    m = as<iwx_mac_ctx_cmd>(c);
    EXPECT_EQ(m.qos_flags, 0u);
    EXPECT_EQ(m.protection_flags, 0u);
    EXPECT_EQ(m.ac[IWX_GEN2_EDCA_TX_FIFO_BE].cw_max, 1023);
    EXPECT_EQ(m.ac[IWX_GEN2_EDCA_TX_FIFO_VI].aifsn, 2);
}

TEST(IwxHt, RateScalingOfAnHtNode)
{
    iwx_command c;
    iwx_nvm     n = ax210();
    iwx_ht_caps h;
    iwx_bss     b = ht_access_point();

    ASSERT_TRUE(iwx_ht_capabilities(&n, 3, 3, &h));

    // Version 4, byte for byte: station 0, 20 MHz, HT, chains A and B, short GI at 20 MHz, STBC, the twelve rates,
    // MCS 0 to 7 and 8 to 15 in the first entry of each stream's, 3839-byte MPDUs.
    ASSERT_TRUE(iwx_build_tlc(&c, 4, &b, &h, nullptr, nullptr));
    ASSERT_EQ(c.length, sizeof(iwx_tlc_config_cmd_v4));

    const uint8_t v4[] = {0x00,
                          0,
                          0,
                          0,
                          IWX_TLC_MNG_CH_WIDTH_20MHZ,
                          IWX_TLC_MNG_MODE_HT,
                          0x03,
                          0x01,
                          0x01,
                          0x00,
                          0xFF,
                          0x0F,
                          0xFF,
                          0x00,
                          0x00,
                          0x00,
                          0x00,
                          0x00,
                          0xFF,
                          0x00,
                          0x00,
                          0x00,
                          0x00,
                          0x00,
                          0xFF,
                          0x0E,
                          0x00,
                          0x00};

    ASSERT_EQ(sizeof(v4), sizeof(iwx_tlc_config_cmd_v4));
    EXPECT_EQ(memcmp(c.data, v4, sizeof(v4)), 0);

    // Version 3: its own layout, sgi_ch_width_supp after max_mpdu_len.
    ASSERT_TRUE(iwx_build_tlc(&c, 3, &b, &h, nullptr, nullptr));

    iwx_tlc_config_cmd_v3 t3 = as<iwx_tlc_config_cmd_v3>(c);

    EXPECT_EQ(t3.mode, IWX_TLC_MNG_MODE_HT);
    EXPECT_EQ(t3.chains, IWX_TLC_MNG_CHAIN_A_MSK | IWX_TLC_MNG_CHAIN_B_MSK);
    EXPECT_EQ(t3.ht_rates[IWX_TLC_NSS_1][IWX_TLC_MCS_PER_BW_80], 0x00FF);
    EXPECT_EQ(t3.ht_rates[IWX_TLC_NSS_2][IWX_TLC_MCS_PER_BW_80], 0x00FF);
    EXPECT_EQ(t3.ht_rates[IWX_TLC_NSS_1][IWX_TLC_MCS_PER_BW_160], 0);
    EXPECT_EQ(t3.max_mpdu_len, IWX_HT_MAX_LEN);
    EXPECT_EQ(t3.sgi_ch_width_supp, 1 << IWX_TLC_MNG_CH_WIDTH_20MHZ);
    EXPECT_EQ(t3.flags, IWX_TLC_MNG_CFG_FLAGS_STBC_MSK);

    // A device of one stream and one antenna sending, an access point without short GI nor STBC: MCS 0 to 7 alone.
    ASSERT_TRUE(iwx_ht_capabilities(&n, 1, 1, &h));
    b.ht_caps = 0x000C;
    ASSERT_TRUE(iwx_build_tlc(&c, 4, &b, &h, nullptr, nullptr));

    iwx_tlc_config_cmd_v4 t = as<iwx_tlc_config_cmd_v4>(c);

    EXPECT_EQ(t.chains, IWX_TLC_MNG_CHAIN_A_MSK);
    EXPECT_EQ(t.ht_rates[IWX_TLC_NSS_1][0], 0x00FF);
    EXPECT_EQ(t.ht_rates[IWX_TLC_NSS_2][0], 0);
    EXPECT_EQ(t.sgi_ch_width_supp, 0);
    EXPECT_EQ(t.flags, 0);

    // The access point's MCS meet the device's: one that receives MCS 0 to 3.
    b.rx_mcs[0] = 0x0F;
    ASSERT_TRUE(iwx_build_tlc(&c, 4, &b, &h, nullptr, nullptr));
    t = as<iwx_tlc_config_cmd_v4>(c);
    EXPECT_EQ(t.ht_rates[IWX_TLC_NSS_1][0], 0x000F);

    // A legacy network, or a device without 802.11n: a non-HT node.
    b.ht = false;
    ASSERT_TRUE(iwx_build_tlc(&c, 4, &b, &h, nullptr, nullptr));
    t = as<iwx_tlc_config_cmd_v4>(c);
    EXPECT_EQ(t.mode, IWX_TLC_MNG_MODE_NON_HT);
    EXPECT_EQ(t.ht_rates[IWX_TLC_NSS_1][0], 0);
    EXPECT_EQ(t.max_mpdu_len, IWX_MAX_LEN);
    b.ht = true;
    ASSERT_TRUE(iwx_build_tlc(&c, 4, &b, nullptr, nullptr, nullptr));
    t = as<iwx_tlc_config_cmd_v4>(c);
    EXPECT_EQ(t.mode, IWX_TLC_MNG_MODE_NON_HT);
}

TEST(IwxHt, SmartFifoOfTheStreams)
{
    iwx_command c;

    iwx_build_sf(&c, IWX_SF_FULL_ON, true, 1);
    EXPECT_EQ(as<iwx_sf_cfg_cmd>(c).watermark[IWX_SF_FULL_ON], uint32_t(IWX_SF_W_MARK_SISO));
    iwx_build_sf(&c, IWX_SF_FULL_ON, true, 2);
    EXPECT_EQ(as<iwx_sf_cfg_cmd>(c).watermark[IWX_SF_FULL_ON], uint32_t(IWX_SF_W_MARK_MIMO2));
}

TEST(IwxHt, RatesTheFirmwareTells)
{
    iwx_rate r;

    // The second version: HT, MCS 7, short GI, 20 MHz: 72.2 Mbit/s.
    iwx_rate_info(IWX_RATE_MCS_HT_MSK | IWX_RATE_MCS_SGI_MSK | 7, true, &r);
    EXPECT_EQ(r.mcs, 7);
    EXPECT_EQ(r.kbps, 72200u);
    EXPECT_TRUE(r.short_gi);
    EXPECT_FALSE(r.wide);

    // MCS 15, two streams: the NSS bit and code 7; long GI: 130 Mbit/s.
    iwx_rate_info(IWX_RATE_MCS_HT_MSK | IWX_RATE_MCS_NSS_MSK | 7, true, &r);
    EXPECT_EQ(r.mcs, 15);
    EXPECT_EQ(r.kbps, 130000u);

    // MCS 4 at 40 MHz: 81 Mbit/s.
    iwx_rate_info(IWX_RATE_MCS_HT_MSK | IWX_RATE_MCS_CHAN_WIDTH_40 | 4, true, &r);
    EXPECT_EQ(r.kbps, 81000u);
    EXPECT_TRUE(r.wide);

    // Legacy: OFDM's index 7, 54 Mbit/s; CCK's 3, 11 Mbit/s.
    iwx_rate_info(IWX_RATE_MCS_LEGACY_OFDM_MSK | 7, true, &r);
    EXPECT_EQ(r.mcs, 0xFF);
    EXPECT_EQ(r.kbps, 54000u);
    iwx_rate_info(IWX_RATE_MCS_CCK_MSK | 3, true, &r);
    EXPECT_EQ(r.kbps, 11000u);

    // VHT: VHT-MCS 9 of one stream at 20 MHz, 86.7 Mbit/s; of two at 80 MHz with the short guard interval, 866.7.
    iwx_rate_info(IWX_RATE_MCS_VHT_MSK | 9, true, &r);
    EXPECT_TRUE(r.vht);
    EXPECT_EQ(r.nss, 1);
    EXPECT_EQ(r.kbps, 86667u);
    iwx_rate_info(IWX_RATE_MCS_VHT_MSK | 9 | IWX_RATE_MCS_NSS_MSK | IWX_RATE_MCS_CHAN_WIDTH_80 | IWX_RATE_MCS_SGI_MSK,
                  true, &r);
    EXPECT_EQ(r.kbps, 866667u);
    iwx_rate_info(IWX_RATE_MCS_VHT_MSK_V1 | 7 | 1u << IWX_RATE_VHT_MCS_NSS_POS | IWX_RATE_MCS_CHAN_WIDTH_40_V1, false,
                  &r);
    EXPECT_EQ(r.nss, 2);
    EXPECT_EQ(r.kbps, 270000u);

    // The first version: HT bit, MCS 12 (MIMO2's code 4), short GI: 86.6 Mbit/s; a legacy PLCP, 24 Mbit/s.
    iwx_rate_info(IWX_RATE_MCS_HT_MSK_V1 | IWX_RATE_MCS_SGI_MSK_V1 | 12, false, &r);
    EXPECT_EQ(r.mcs, 12);
    EXPECT_EQ(r.kbps, 86600u);
    iwx_rate_info(IWX_RATE_24M_PLCP, false, &r);
    EXPECT_EQ(r.kbps, 24000u);
    EXPECT_EQ(r.mcs, 0xFF);
}

}  // namespace