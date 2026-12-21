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
 * @file tx_tests.cpp
 * @brief Tests of RTW88.SYS's transmit path: the descriptor of a management frame and of the reserved pages, its
 * checksum, and the rates.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "rtw88.h"

namespace
{

uint32_t le32(const uint8_t *p)
{ return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

std::vector<uint8_t> probe_request(size_t length)
{
    std::vector<uint8_t> f(length, 0);

    f[0] = 0x40;
    std::memset(f.data() + 4, 0xFF, 6);
    f[10] = 0x02;
    std::memset(f.data() + 16, 0xFF, 6);
    return f;
}

/** The XOR of the descriptor's first 16 16-bit words is 0 once its checksum is in. */
uint16_t xor16(const uint8_t *d)
{
    uint16_t x = 0;

    for(int i = 0; i < 32; i += 2) x ^= uint16_t(d[i] | d[i + 1] << 8);

    return x;
}

TEST(Rtw88Tx, ChoosesTheRates)
{
    EXPECT_EQ(rtw88_tx_rate(0, false), RTW88_RATE_1M);
    EXPECT_EQ(rtw88_tx_rate(0, true), RTW88_RATE_6M);
    EXPECT_EQ(rtw88_tx_rate(22, false), RTW88_RATE_11M);
    EXPECT_EQ(rtw88_tx_rate(12, true), RTW88_RATE_6M);
    EXPECT_EQ(rtw88_tx_rate(108, false), RTW88_RATE_54M);
    // No CCK at 5 GHz, and no such rate.
    EXPECT_EQ(rtw88_tx_rate(2, true), -1);
    EXPECT_EQ(rtw88_tx_rate(13, false), -1);
}

TEST(Rtw88Tx, DescriptorOfABroadcastProbeRequest)
{
    auto    f = probe_request(60);
    uint8_t d[RTW88_TX_DESCRIPTOR];

    ASSERT_EQ(rtw88_tx_descriptor(d, f.data(), f.size(), RTW88_RATE_1M, false), size_t(RTW88_TX_DESCRIPTOR));

    // 60 bytes after 48, to a group, last segment, the queue selection's sequence off.
    EXPECT_EQ(le32(d + 0), 0x8530003Cu);
    // The management queue (18), 802.11b's rate table (8).
    EXPECT_EQ(le32(d + 4), 0x00081200u);
    // The rate used as given, no fall back.
    EXPECT_EQ(le32(d + 12), 0x00000500u);
    EXPECT_EQ(le32(d + 16), 0u);
    // One frame in the transfer; the chip's sequence numbers.
    EXPECT_EQ(le32(d + 28) >> 24, 1u);
    EXPECT_EQ(le32(d + 32), 0x00008000u);
    EXPECT_EQ(xor16(d), 0);
}

TEST(Rtw88Tx, DescriptorOfAUnicastFrameAt5Ghz)
{
    auto    f = probe_request(40);
    uint8_t d[RTW88_TX_DESCRIPTOR];

    f[4] = 0x00;
    rtw88_tx_descriptor(d, f.data(), f.size(), RTW88_RATE_6M, true);

    EXPECT_EQ(le32(d + 0) & (1u << 24), 0u);
    EXPECT_EQ((le32(d + 4) >> 16) & 0x1F, 7u);
    EXPECT_EQ(le32(d + 16), uint32_t(RTW88_RATE_6M));
    EXPECT_EQ(xor16(d), 0);
}

TEST(Rtw88Tx, DescriptorOfTheReservedPages)
{
    uint8_t d[RTW88_TX_DESCRIPTOR];

    rtw88_tx_reserved_descriptor(d, 4096);
    EXPECT_EQ(le32(d + 0), 0x04301000u);
    EXPECT_EQ(le32(d + 4), uint32_t(RTW88_QSEL_BEACON) << 8);
    EXPECT_EQ(xor16(d), 0);
}

}  // namespace