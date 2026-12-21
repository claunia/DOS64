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
 * @file rx_tests.cpp
 * @brief Tests of IWX.SYS's notifications: packets in a receive buffer, frames received and the ALIVE notification.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "iwx.h"

namespace
{

/** An RX_MPDU payload of the AX210's layout: the descriptor, then the frame. */
std::vector<uint8_t> mpdu(const std::vector<uint8_t> &frame, uint32_t status, uint8_t flags2, uint8_t channel)
{
    iwx_rx_mpdu_desc d;

    memset(&d, 0, sizeof(d));
    d.mpdu_len        = uint16_t(frame.size());
    d.status          = status;
    d.mac_flags2      = flags2;
    d.v3.energy_a     = 60;
    d.v3.energy_b     = 45;
    d.v3.channel      = channel;
    d.v3.rate_n_flags = 0x1234;

    std::vector<uint8_t> v(sizeof(d));

    memcpy(v.data(), &d, sizeof(d));
    v.insert(v.end(), frame.begin(), frame.end());
    return v;
}

std::vector<uint8_t> beacon()
{
    std::vector<uint8_t> f(36, 0);

    f[0] = 0x80;

    for(int i = 0; i < 6; i++) f[10 + i] = uint8_t(0xA0 + i);

    return f;
}

const uint32_t good = IWX_RX_MPDU_RES_STATUS_CRC_OK | IWX_RX_MPDU_RES_STATUS_OVERRUN_OK;

}  // namespace

TEST(IwxRx, PacketsAreTold)
{
    iwx_rx_packet p;

    memset(&p, 0, sizeof(p));
    EXPECT_FALSE(iwx_packet_valid(&p));

    p.len_n_flags = 40;
    p.hdr.code    = IWX_ALIVE;
    p.hdr.qid     = 0x80;
    EXPECT_TRUE(iwx_packet_valid(&p));
    EXPECT_EQ(iwx_packet_code(&p), uint32_t(IWX_ALIVE));
    EXPECT_EQ(iwx_rx_packet_payload_len(&p), 36u);

    p.hdr.flags = IWX_REGULATORY_AND_NVM_GROUP;
    p.hdr.code  = IWX_NVM_GET_INFO;
    EXPECT_EQ(iwx_packet_code(&p), uint32_t(IWX_WIDE_ID(IWX_REGULATORY_AND_NVM_GROUP, IWX_NVM_GET_INFO)));

    p.len_n_flags = IWX_FH_RSCSR_FRAME_INVALID;
    EXPECT_FALSE(iwx_packet_valid(&p));
}

TEST(IwxRx, AFrameIsTakenOut)
{
    std::vector<uint8_t> v = mpdu(beacon(), good, 0, 11);
    iwx_rx_frame         f;

    ASSERT_TRUE(iwx_parse_mpdu(v.data(), v.size(), true, &f));
    EXPECT_EQ(f.length, 36u);
    EXPECT_EQ(f.frame, v.data() + sizeof(iwx_rx_mpdu_desc));
    EXPECT_EQ(f.frame[0], 0x80);
    EXPECT_EQ(f.channel, 11);
    EXPECT_EQ(f.signal, -45);
    EXPECT_EQ(f.rate_n_flags, 0x1234u);
}

TEST(IwxRx, BadFramesAreDropped)
{
    iwx_rx_frame         f;
    std::vector<uint8_t> v = mpdu(beacon(), IWX_RX_MPDU_RES_STATUS_OVERRUN_OK, 0, 1);

    EXPECT_FALSE(iwx_parse_mpdu(v.data(), v.size(), true, &f));

    v = mpdu(beacon(), good, 0, 1);
    EXPECT_FALSE(iwx_parse_mpdu(v.data(), v.size() - 1, true, &f));
    EXPECT_FALSE(iwx_parse_mpdu(v.data(), 10, true, &f));
}

TEST(IwxRx, APaddedHeaderMovesUp)
{
    // A QoS data frame, 26 bytes of header, then the device's 2 bytes of padding, then its body.
    std::vector<uint8_t> f(26 + 2 + 4, 0);

    f[0]  = 0x88;
    f[4]  = 0x11;
    f[25] = 0x77;
    f[28] = 0xB0;
    f[31] = 0xB3;

    std::vector<uint8_t> v = mpdu(f, good, IWX_RX_MPDU_MFLG2_PAD, 6);
    iwx_rx_frame         r;

    ASSERT_TRUE(iwx_parse_mpdu(v.data(), v.size(), true, &r));
    EXPECT_EQ(r.length, 30u);
    EXPECT_EQ(r.frame[0], 0x88);
    EXPECT_EQ(r.frame[4], 0x11);
    EXPECT_EQ(r.frame[25], 0x77);
    EXPECT_EQ(r.frame[26], 0xB0);
    EXPECT_EQ(r.frame[29], 0xB3);
}

TEST(IwxRx, TheAx200sDescriptorIsShorter)
{
    std::vector<uint8_t> v  = mpdu(beacon(), good, 0, 1);
    size_t               v1 = IWX_RX_DESC_SIZE_V1;

    // The same bytes, with the frame right after the shorter descriptor.
    std::vector<uint8_t> w(v.begin(), v.begin() + long(v1));
    std::vector<uint8_t> b = beacon();

    w.insert(w.end(), b.begin(), b.end());

    iwx_rx_frame f;

    ASSERT_TRUE(iwx_parse_mpdu(w.data(), w.size(), false, &f));
    EXPECT_EQ(f.frame, w.data() + v1);
    EXPECT_EQ(f.length, 36u);
}

TEST(IwxRx, AliveOfVersion6)
{
    iwx_alive_resp_v6 r;
    iwx_alive         a;

    memset(&r, 0, sizeof(r));
    r.status                                      = IWX_ALIVE_STATUS_OK;
    r.lmac_data[0].dbg_ptrs.error_event_table_ptr = 0x8044A000;
    r.umac_data.dbg_ptrs.error_info_addr          = 0x80456789;
    r.sku_id.data[0]                              = 0x000610D0;

    ASSERT_TRUE(iwx_parse_alive(&r, sizeof(r), 6, &a));
    EXPECT_TRUE(a.ok);
    EXPECT_EQ(a.lmac_error_table, 0x8044A000u);
    EXPECT_EQ(a.umac_error_table, 0x80456789u);
    EXPECT_EQ(a.sku_id[0], 0x000610D0u);

    r.status = 0x1234;
    ASSERT_TRUE(iwx_parse_alive(&r, sizeof(r), 7, &a));
    EXPECT_FALSE(a.ok);
    EXPECT_FALSE(iwx_parse_alive(&r, sizeof(r) - 1, 6, &a));

    // Before version 5, the size tells it.
    iwx_alive_resp_v4 r4;

    memset(&r4, 0, sizeof(r4));
    r4.status = IWX_ALIVE_STATUS_OK;
    ASSERT_TRUE(iwx_parse_alive(&r4, sizeof(r4), IWX_FW_CMD_VER_UNKNOWN, &a));
    EXPECT_EQ(a.version, 4);
    EXPECT_TRUE(a.ok);
}