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
 * @file ba_tests.cpp
 * @brief Tests of IWX.SYS's Block Ack sessions of A-MPDUs received (D342): RX_BAID_ALLOCATION_CONFIG and ADD_STA as
 * OpenBSD's iwx_sta_rx_agg() builds them, the BAID of their answers, and the Block Ack Request a BAR_FRAME_RELEASE
 * notification becomes for the 802.11 layer.
 */

#include <gtest/gtest.h>

#include <cstring>

#include "iwx.h"

namespace
{

const uint8_t own[6]   = {0x4C, 0x03, 0x4F, 0xA0, 0x06, 0xA9};
const uint8_t bssid[6] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};

template <typename T>
T as(const iwx_command &c)
{
    T t;

    EXPECT_EQ(c.length, sizeof(T));
    memcpy(&t, c.data, sizeof(t));
    return t;
}

TEST(IwxBlockAck, AddStaStartsAndEndsASession)
{
    iwx_command c;

    iwx_build_rx_ba(&c, false, 0, true, 0, 1234, 64, IWX_NO_BAID);
    EXPECT_EQ(c.id, (uint32_t)IWX_ADD_STA);

    auto a = as<iwx_add_sta_cmd>(c);

    EXPECT_EQ(a.sta_id, IWX_STATION_ID);
    EXPECT_EQ(a.add_modify, IWX_STA_MODE_MODIFY);
    EXPECT_EQ(a.modify_mask, IWX_STA_MODIFY_ADD_BA_TID);
    EXPECT_EQ(a.add_immediate_ba_tid, 0);
    EXPECT_EQ(a.add_immediate_ba_ssn, 1234);
    EXPECT_EQ(a.rx_ba_window, 64);

    // ADD_STA's status: success, the BAID valid, BAID 3.
    EXPECT_EQ(iwx_rx_ba_baid(false, IWX_ADD_STA_SUCCESS | IWX_ADD_STA_BAID_VALID_MASK | 3u << IWX_ADD_STA_BAID_SHIFT),
              3);
    EXPECT_EQ(iwx_rx_ba_baid(false, IWX_ADD_STA_SUCCESS | 3u << IWX_ADD_STA_BAID_SHIFT), -1);  // Not valid.
    EXPECT_EQ(iwx_rx_ba_baid(false, IWX_ADD_STA_BAID_VALID_MASK | 0x7Fu << IWX_ADD_STA_BAID_SHIFT), -1);

    iwx_build_rx_ba(&c, false, 0, false, 5, 0, 0, 3);
    a = as<iwx_add_sta_cmd>(c);
    EXPECT_EQ(a.modify_mask, IWX_STA_MODIFY_REMOVE_BA_TID);
    EXPECT_EQ(a.remove_immediate_ba_tid, 5);
}

TEST(IwxBlockAck, RxBaidAllocationConfig)
{
    iwx_command c;

    iwx_build_rx_ba(&c, true, 2, true, 6, 4095, 32, IWX_NO_BAID);
    EXPECT_EQ(c.id, (uint32_t)IWX_WIDE_ID(IWX_DATA_PATH_GROUP, IWX_RX_BAID_ALLOCATION_CONFIG_CMD));

    auto b = as<iwx_rx_baid_cfg_cmd>(c);

    EXPECT_EQ(b.action, (uint32_t)IWX_RX_BAID_ACTION_ADD);
    EXPECT_EQ(b.alloc.sta_id_mask, 1u << IWX_STATION_ID);
    EXPECT_EQ(b.alloc.tid, 6);
    EXPECT_EQ(b.alloc.ssn, 4095);
    EXPECT_EQ(b.alloc.win_size, 32);
    EXPECT_EQ(iwx_rx_ba_baid(true, 7), 7);
    EXPECT_EQ(iwx_rx_ba_baid(true, IWX_MAX_BAID), -1);

    // Its end: of version 1 by the BAID, of version 2 by the station and the TID.
    iwx_build_rx_ba(&c, true, 1, false, 6, 0, 0, 7);
    b = as<iwx_rx_baid_cfg_cmd>(c);
    EXPECT_EQ(b.action, (uint32_t)IWX_RX_BAID_ACTION_REMOVE);
    EXPECT_EQ(b.remove_v1.baid, 7u);

    iwx_build_rx_ba(&c, true, 2, false, 6, 0, 0, 7);
    b = as<iwx_rx_baid_cfg_cmd>(c);
    EXPECT_EQ(b.remove.sta_id_mask, 1u << IWX_STATION_ID);
    EXPECT_EQ(b.remove.tid, 6u);
}

// The AX210's run: BAID 0 for TID 6 and BAID 1 for TID 0, both ended before the station goes.
TEST(IwxBlockAck, EverySessionEndsBeforeTheStation)
{
    uint8_t     baid[IWX_BA_TIDS];
    iwx_command ends[IWX_BA_TIDS];
    uint8_t     tids[IWX_BA_TIDS];

    memset(baid, IWX_NO_BAID, sizeof(baid));
    EXPECT_EQ(iwx_rx_ba_ends(baid, true, 1, ends, tids), 0u);

    baid[6] = 0;
    baid[0] = 1;
    ASSERT_EQ(iwx_rx_ba_ends(baid, true, 1, ends, tids), 2u);
    EXPECT_EQ(tids[0], 0);
    EXPECT_EQ(tids[1], 6);

    auto b = as<iwx_rx_baid_cfg_cmd>(ends[0]);

    EXPECT_EQ(ends[0].id, (uint32_t)IWX_WIDE_ID(IWX_DATA_PATH_GROUP, IWX_RX_BAID_ALLOCATION_CONFIG_CMD));
    EXPECT_EQ(b.action, (uint32_t)IWX_RX_BAID_ACTION_REMOVE);
    EXPECT_EQ(b.remove_v1.baid, 1u);
    b = as<iwx_rx_baid_cfg_cmd>(ends[1]);
    EXPECT_EQ(b.remove_v1.baid, 0u);

    // Without BAID_ML_SUPPORT, ADD_STA removes the TID.
    ASSERT_EQ(iwx_rx_ba_ends(baid, false, 0, ends, tids), 2u);
    EXPECT_EQ(ends[1].id, (uint32_t)IWX_ADD_STA);

    auto a = as<iwx_add_sta_cmd>(ends[1]);

    EXPECT_EQ(a.modify_mask, IWX_STA_MODIFY_REMOVE_BA_TID);
    EXPECT_EQ(a.remove_immediate_ba_tid, 6);
}

TEST(IwxBlockAck, AFrameReleaseBecomesABlockAckRequest)
{
    // BAR_FRAME_RELEASE: station 0, TID 0; BAID 3, the next sequence number 2049.
    const uint32_t release[2] = {0u << IWX_BAR_FRAME_RELEASE_STA_SHIFT | 0u, 3u << IWX_BAR_FRAME_RELEASE_BAID_SHIFT |
                                                                                 77u << IWX_BAR_FRAME_RELEASE_SN_SHIFT |
                                                                                 2049u};
    unsigned       sta = 9, tid = 9, baid = 9;
    uint16_t       nssn = 0;

    ASSERT_TRUE(iwx_parse_bar_release(release, sizeof(release), &sta, &tid, &baid, &nssn));
    EXPECT_EQ(sta, 0u);
    EXPECT_EQ(tid, 0u);
    EXPECT_EQ(baid, 3u);
    EXPECT_EQ(nssn, 2049);
    EXPECT_FALSE(iwx_parse_bar_release(release, 4, &sta, &tid, &baid, &nssn));

    // The compressed Block Ack Request the layer reads (wifi_parse_bar()): control frame of subtype 8, the station's
    // address and the access point's, BAR Control of a compressed bitmap and TID 5, the sequence number 2049.
    uint8_t bar[IWX_BAR_LENGTH];

    iwx_build_bar(bar, own, bssid, 5, 2049);
    EXPECT_EQ(bar[0], 0x84);
    EXPECT_EQ(bar[1], 0);
    EXPECT_EQ(memcmp(bar + 4, own, 6), 0);
    EXPECT_EQ(memcmp(bar + 10, bssid, 6), 0);
    EXPECT_EQ(bar[16] | bar[17] << 8, 0x5004);
    EXPECT_EQ((bar[18] | bar[19] << 8) >> 4, 2049);
    EXPECT_EQ((bar[18] | bar[19] << 8) & 0x0F, 0);
}

}  // namespace