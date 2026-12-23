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
 * @file leiso_tests.cpp
 * @brief Unit tests for BTAUDIO.SYS's HCI commands and events of LE's connected isochronous channels, from its own
 * leiso.c: parameters byte for byte as the Core Specification lays them out, and LE CIS Established read (D386).
 */

#include <gtest/gtest.h>
#include <vector>

#include "leiso.h"

using bytes = std::vector<uint8_t>;

TEST(leiso, SetsACigUp)
{
    // BAP's 48_4: 10 ms, 120 bytes a channel, both channels in one SDU, a microphone of 80 bytes; 2M, 2
    // retransmissions.
    bap_cig_params cig = {};

    cig.interval       = 10000;
    cig.phy            = 2;
    cig.rtn            = 2;
    cig.source_rtn     = 2;
    cig.latency        = 20;
    cig.source_latency = 20;
    cig.count          = 1;
    cig.sdu[0]         = 240;
    cig.source_sdu[0]  = 80;

    uint8_t out[LEISO_PARAMETERS_MAX];
    size_t  n = leiso_set_cig(out, 1, &cig);

    EXPECT_EQ(bytes(out, out + n),
              (bytes{1, 0x10, 0x27, 0x00, 0x10, 0x27, 0x00, 0, 0, 0, 20, 0, 20, 0, 1, 0, 240, 0, 80, 0, 2, 2, 2, 2}));

    // Two CISes, the second without a microphone.
    cig.count  = 2;
    cig.sdu[1] = 120;
    n          = leiso_set_cig(out, 1, &cig);
    ASSERT_EQ(n, 15u + 18u);
    EXPECT_EQ(bytes(out + 24, out + 33), (bytes{1, 120, 0, 0, 0, 2, 2, 2, 2}));
}

TEST(leiso, CreatesCises)
{
    const uint16_t cis[2] = {0x060, 0x061}, acl[2] = {0x040, 0x040};
    uint8_t        out[16];
    size_t         n = leiso_create_cis(out, 2, cis, acl);

    EXPECT_EQ(bytes(out, out + n), (bytes{2, 0x60, 0x00, 0x40, 0x00, 0x61, 0x00, 0x40, 0x00}));
}

TEST(leiso, SetsDataPathsOverHci)
{
    uint8_t out[16];
    size_t  n = leiso_setup_path(out, 0x060, LEISO_INPUT);

    EXPECT_EQ(bytes(out, out + n), (bytes{0x60, 0x00, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0}));

    n = leiso_remove_path(out, 0x060, 3);
    EXPECT_EQ(bytes(out, out + n), (bytes{0x60, 0x00, 3}));
    n = leiso_disconnect(out, 0x061, 0x13);
    EXPECT_EQ(bytes(out, out + n), (bytes{0x61, 0x00, 0x13}));
    n = leiso_remove_cig(out, 1);
    EXPECT_EQ(bytes(out, out + n), (bytes{1}));
}

TEST(leiso, ReadsTheCigsHandles)
{
    const bytes reply = {1, 2, 0x60, 0x00, 0x61, 0x00};
    uint8_t     cig;
    uint16_t    handles[2];

    EXPECT_EQ(leiso_cig_handles(reply.data(), reply.size(), &cig, handles, 2), 2);
    EXPECT_EQ(cig, 1);
    EXPECT_EQ(handles[1], 0x061);
    EXPECT_EQ(leiso_cig_handles(reply.data(), 4, &cig, handles, 2), -1);
}

TEST(leiso, ReadsCisEstablished)
{
    // Handle 060h; delays of 1000 and 1500 µs; latencies 20000 and 21000 µs; 2M both ways; NSE 3, BN 1, FT 2; PDUs of
    // 240 and 80 bytes; an ISO interval of 8 (10 ms).
    bytes     event = {0x3E, 29,   0x19, 0x00, 0x60, 0x00, 0xE8, 0x03, 0x00, 0xDC, 0x05, 0x00, 0x20, 0x4E, 0x00, 0x08,
                       0x52, 0x00, 2,    2,    3,    1,    1,    2,    2,    240,  0,    80,   0,    8,    0};
    leiso_cis cis;

    ASSERT_TRUE(leiso_cis_established(event.data(), event.size(), &cis));
    EXPECT_EQ(cis.status, 0);
    EXPECT_EQ(cis.handle, 0x060);
    EXPECT_EQ(cis.cig_sync_delay, 1000u);
    EXPECT_EQ(cis.cis_sync_delay, 1500u);
    EXPECT_EQ(cis.latency_c_to_p, 20000u);
    EXPECT_EQ(cis.latency_p_to_c, 21000u);
    EXPECT_EQ(cis.nse, 3);
    EXPECT_EQ(cis.max_pdu_c_to_p, 240);
    EXPECT_EQ(cis.max_pdu_p_to_c, 80);
    EXPECT_EQ(cis.iso_interval, 8);

    // Cut, or another event.
    EXPECT_FALSE(leiso_cis_established(event.data(), event.size() - 1, &cis));
    event[2] = 0x1A;
    EXPECT_FALSE(leiso_cis_established(event.data(), event.size(), &cis));
}

TEST(leiso, ReadsDisconnections)
{
    const bytes event = {0x05, 4, 0x00, 0x61, 0x00, 0x13};
    uint16_t    handle;
    uint8_t     reason;

    ASSERT_TRUE(leiso_disconnected(event.data(), event.size(), &handle, &reason));
    EXPECT_EQ(handle, 0x061);
    EXPECT_EQ(reason, 0x13);
}