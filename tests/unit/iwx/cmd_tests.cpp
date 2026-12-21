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
 * @file cmd_tests.cpp
 * @brief Tests of IWX.SYS's commands: their sizes, the PHY context, binding, listener, station, queue and TX ones.
 */

#include <gtest/gtest.h>

#include <cstring>

#include "iwx.h"

namespace
{

/// 20 MHz channels: 2.4 GHz's 6 and 1, 5 GHz's 149.
const iwx_chandef ch6 = {2437, 20, 2437}, ch1 = {2412, 20, 2412}, ch149 = {5745, 20, 5745};

template <typename T>
T as(const iwx_command &c)
{
    T t;

    EXPECT_EQ(c.length, sizeof(T));
    memcpy(&t, c.data, sizeof(T));
    return t;
}

}  // namespace

TEST(IwxCommands, SizesAreTheFirmwares)
{
    // The firmware's API: any padding would shift what follows.
    EXPECT_EQ(sizeof(iwx_phy_context_cmd), 28u);
    EXPECT_EQ(sizeof(iwx_phy_context_cmd_uhb), 32u);
    EXPECT_EQ(sizeof(iwx_binding_cmd), 28u);
    EXPECT_EQ(sizeof(iwx_add_sta_cmd), 48u);
    EXPECT_EQ(sizeof(iwx_tx_queue_cfg_cmd), 24u);
    EXPECT_EQ(sizeof(iwx_scd_queue_cfg_cmd), 36u);
    EXPECT_EQ(sizeof(iwx_tx_cmd_gen2), 20u);
    EXPECT_EQ(sizeof(iwx_tx_cmd_gen3), 28u);
    EXPECT_EQ(sizeof(iwx_tfh_tfd), 256u);
    EXPECT_EQ(sizeof(iwx_cmd_header_wide), 8u);
    EXPECT_LE(sizeof(iwx_mac_ctx_cmd), size_t(IWX_DEF_CMD_PAYLOAD_SIZE));
    EXPECT_LE(sizeof(iwx_sf_cfg_cmd), size_t(IWX_DEF_CMD_PAYLOAD_SIZE));
}

TEST(IwxCommands, PhyContextOnA20MhzChannel)
{
    iwx_command c;

    ASSERT_TRUE(iwx_build_phy_context(&c, IWX_FW_CTXT_ACTION_ADD, &ch6, 3, false, true, 4, false, 1));
    EXPECT_EQ(c.id, uint32_t(IWX_PHY_CONTEXT_CMD));

    iwx_phy_context_cmd p = as<iwx_phy_context_cmd>(c);

    EXPECT_EQ(p.action, uint32_t(IWX_FW_CTXT_ACTION_ADD));
    EXPECT_EQ(p.ci.channel, 6);
    EXPECT_EQ(p.ci.band, IWX_PHY_BAND_24);
    EXPECT_EQ(p.ci.width, IWX_PHY_VHT_CHANNEL_MODE20);
    EXPECT_EQ(p.lmac_id, uint32_t(IWX_LMAC_24G_INDEX));
    EXPECT_EQ(p.rxchain_info,
              3u << IWX_PHY_RX_CHAIN_VALID_POS | 1u << IWX_PHY_RX_CHAIN_CNT_POS | 1u << IWX_PHY_RX_CHAIN_MIMO_CNT_POS);

    // At 5 GHz the larger structure, on the 5 GHz LMAC with CDB, the chains left to the RLC command.
    ASSERT_TRUE(iwx_build_phy_context(&c, IWX_FW_CTXT_ACTION_MODIFY, &ch149, 3, true, true, 4, true, 1));

    iwx_phy_context_cmd_uhb u = as<iwx_phy_context_cmd_uhb>(c);

    EXPECT_EQ(u.ci.channel, 149u);
    EXPECT_EQ(u.ci.band, IWX_PHY_BAND_5);
    EXPECT_EQ(u.lmac_id, uint32_t(IWX_LMAC_5G_INDEX));
    EXPECT_EQ(u.rxchain_info, 0u);

    // A version iwx does not know.
    EXPECT_FALSE(iwx_build_phy_context(&c, IWX_FW_CTXT_ACTION_ADD, &ch1, 3, false, false, 5, false, 1));
}

TEST(IwxCommands, BindingListenerAndStation)
{
    iwx_command   c;
    const uint8_t mac[6] = {0x00, 0x1B, 0x21, 0x33, 0x44, 0x55};

    iwx_build_binding(&c, IWX_FW_CTXT_ACTION_ADD, 5180, false);

    iwx_binding_cmd b = as<iwx_binding_cmd>(c);

    EXPECT_EQ(b.lmac_id, uint32_t(IWX_LMAC_24G_INDEX));
    EXPECT_EQ(b.macs[0], uint32_t(IWX_FW_CMD_ID_AND_COLOR(IWX_MAC_ID, IWX_COLOR)));
    EXPECT_EQ(b.macs[1], IWX_FW_CTXT_INVALID);

    iwx_build_listener_mac(&c, IWX_FW_CTXT_ACTION_ADD, mac, false);

    iwx_mac_ctx_cmd m = as<iwx_mac_ctx_cmd>(c);

    EXPECT_EQ(m.mac_type, uint32_t(IWX_FW_MAC_TYPE_LISTENER));
    EXPECT_EQ(memcmp(m.node_addr, mac, 6), 0);
    EXPECT_EQ(m.bssid_addr[0], 0xFF);
    EXPECT_TRUE(m.filter_flags & IWX_MAC_FILTER_IN_PROMISC);
    EXPECT_TRUE(m.filter_flags & IWX_MAC_FILTER_IN_BEACON);
    EXPECT_FALSE(m.filter_flags & IWX_MAC_FILTER_IN_CRC32);
    EXPECT_EQ(m.sta.is_assoc, 0u);

    iwx_build_monitor_station(&c);

    iwx_add_sta_cmd s = as<iwx_add_sta_cmd>(c);

    EXPECT_EQ(c.id, uint32_t(IWX_ADD_STA));
    EXPECT_EQ(s.sta_id, IWX_MONITOR_STA_ID);
    EXPECT_EQ(s.station_type, IWX_STA_GENERAL_PURPOSE);
}

TEST(IwxCommands, QueueOfEitherVersion)
{
    iwx_command c;

    ASSERT_TRUE(iwx_build_queue(&c, 3, IWX_MONITOR_STA_ID, IWX_MGMT_TID, 256, 0x1000, 0x2000));
    EXPECT_EQ(c.id, uint32_t(IWX_WIDE_ID(IWX_DATA_PATH_GROUP, IWX_SCD_QUEUE_CONFIG_CMD)));

    iwx_scd_queue_cfg_cmd q = as<iwx_scd_queue_cfg_cmd>(c);

    EXPECT_EQ(q.u.add.sta_mask, 1u << IWX_MONITOR_STA_ID);
    EXPECT_EQ(q.u.add.cb_size, 5u);  // log2(256) - 3
    EXPECT_EQ(q.u.add.tfdq_dram_addr, 0x1000u);

    ASSERT_TRUE(iwx_build_queue(&c, IWX_FW_CMD_VER_UNKNOWN, 2, 15, 256, 0x1000, 0x2000));
    EXPECT_EQ(c.id, uint32_t(IWX_SCD_QUEUE_CFG));
    EXPECT_FALSE(iwx_build_queue(&c, 2, 2, 15, 256, 0, 0));
}

TEST(IwxCommands, RatesOfBothFormats)
{
    // 1 Mbit/s, CCK; 6 Mbit/s, OFDM.
    EXPECT_EQ(iwx_rate_n_flags(2, 1), uint32_t(IWX_RATE_MCS_ANT_A_MSK | IWX_RATE_MCS_CCK_MSK_V1 | IWX_RATE_1M_PLCP));
    EXPECT_EQ(iwx_rate_n_flags(12, 1), uint32_t(IWX_RATE_MCS_ANT_A_MSK | IWX_RATE_6M_PLCP));
    EXPECT_EQ(iwx_rate_n_flags(2, 2), uint32_t(IWX_RATE_MCS_ANT_A_MSK | IWX_RATE_MCS_CCK_MSK));
    EXPECT_EQ(iwx_rate_n_flags(22, 2), uint32_t(IWX_RATE_MCS_ANT_A_MSK | IWX_RATE_MCS_CCK_MSK | 3));
    EXPECT_EQ(iwx_rate_n_flags(108, 2), uint32_t(IWX_RATE_MCS_ANT_A_MSK | IWX_RATE_MCS_LEGACY_OFDM_MSK | 7));
}

TEST(IwxCommands, TxCommandHoldsTheHeader)
{
    uint8_t frame[40], cmd[128];

    for(int i = 0; i < 40; i++) frame[i] = uint8_t(i);

    size_t size = iwx_build_tx(cmd, true, frame, 24, sizeof(frame), 0x4000, IWX_TX_FLAGS_CMD_RATE, false);

    ASSERT_EQ(size, sizeof(iwx_tx_cmd_gen3));

    iwx_tx_cmd_gen3 t;

    memcpy(&t, cmd, sizeof(t));
    EXPECT_EQ(t.len, 40);
    EXPECT_EQ(t.flags, IWX_TX_FLAGS_CMD_RATE | IWX_TX_FLAGS_ENCRYPT_DIS);
    EXPECT_EQ(t.offload_assist, uint32_t(IWX_TX_CMD_OFFLD_MH_SIZE(12)));
    EXPECT_EQ(t.rate_n_flags, 0x4000u);
    EXPECT_EQ(memcmp(cmd + size, frame, 24), 0);

    size = iwx_build_tx(cmd, false, frame, 24, sizeof(frame), 0x4000, IWX_TX_FLAGS_CMD_RATE, false);
    ASSERT_EQ(size, sizeof(iwx_tx_cmd_gen2));

    iwx_tx_cmd_gen2 g;

    memcpy(&g, cmd, sizeof(g));
    EXPECT_EQ(g.flags, uint32_t(IWX_TX_FLAGS_CMD_RATE | IWX_TX_FLAGS_ENCRYPT_DIS));
}