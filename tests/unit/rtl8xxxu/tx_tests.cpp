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
 * @brief Tests of RTL8XXXU.SYS's transmit path: the descriptors of a management frame and of a data frame, their rates
 * and their endpoints.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "rtl8xxxu.h"

namespace
{

uint32_t le32(const uint8_t *p)
{ return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

/** A probe request of @p length bytes, to everyone, with sequence number @p sequence. */
std::vector<uint8_t> probe_request(size_t length, uint16_t sequence)
{
    std::vector<uint8_t> f(length, 0);

    f[0] = 0x40;
    std::memset(f.data() + 4, 0xFF, 6);
    f[10] = 0x02;
    std::memset(f.data() + 16, 0xFF, 6);
    f[22] = uint8_t(sequence << 4);
    f[23] = uint8_t(sequence >> 4);
    return f;
}

TEST(Rtl8xxxuTx, DescriptorOfABroadcastProbeRequest)
{
    auto    f = probe_request(60, 5);
    uint8_t d[RTL8XXXU_TX_DESCRIPTOR];

    ASSERT_EQ(rtl8xxxu_tx_descriptor(d, f.data(), f.size(), 0), size_t(RTL8XXXU_TX_DESCRIPTOR));

    // 60 bytes after a descriptor of 32, owned by the chip, first and last segment, to a group.
    EXPECT_EQ(le32(d + 0), 0x8D20003Cu);
    // MAC ID 0, the management queue (0x12), 802.11b's rates (6).
    EXPECT_EQ(le32(d + 4), 0x00061200u);
    EXPECT_EQ(le32(d + 8), 0u);
    // TXDW3, then the sequence number with the chip's numbering on.
    EXPECT_EQ(d[12] | d[13] << 8, 0);
    EXPECT_EQ(d[14] | d[15] << 8, 0x8005);
    // The driver's rate, CCK 1 Mbit/s, and the chip's sequence numbers.
    EXPECT_EQ(le32(d + 16), 0x00000180u);
    EXPECT_EQ(le32(d + 20), 0u);
    EXPECT_EQ(le32(d + 24), 0u);
    // The 16-bit words exclusive-ored: 003C 8D20 1200 0006 8005 0180.
    EXPECT_EQ(d[28] | d[29] << 8, 0x1E9F);
    EXPECT_EQ(d[30] | d[31] << 8, 0);
}

TEST(Rtl8xxxuTx, UnicastAtAnotherRate)
{
    auto    f = probe_request(40, 0);
    uint8_t d[RTL8XXXU_TX_DESCRIPTOR];

    f[4] = 0x02;  // To one station.
    rtl8xxxu_tx_descriptor(d, f.data(), f.size(), unsigned(rtl8xxxu_tx_rate(12)));

    EXPECT_EQ(le32(d + 0), 0x8C200028u);
    EXPECT_EQ(le32(d + 20), 4u);  // OFDM 6 Mbit/s.

    // The checksum makes the words' exclusive-or 0.
    uint16_t sum = 0;

    for(int i = 0; i < 16; i++) sum ^= uint16_t(d[2 * i] | d[2 * i + 1] << 8);

    EXPECT_EQ(sum, 0);
}

/** A data frame to the access point, To DS, of @p length bytes, QoS data when @p qos, with sequence number 9. */
std::vector<uint8_t> data_frame(size_t length, bool qos)
{
    std::vector<uint8_t> f(length, 0);

    f[0]  = qos ? 0x88 : 0x08;
    f[1]  = 0x41;  // To DS, protected.
    f[4]  = 0x02;
    f[22] = 0x90;
    return f;
}

TEST(Rtl8xxxuTx, DescriptorOfADataFrame)
{
    auto    f = data_frame(100, false);
    uint8_t d[RTL8XXXU_TX_DESCRIPTOR];

    ASSERT_TRUE(rtl8xxxu_tx_is_data(f.data(), f.size()));
    ASSERT_EQ(rtl8xxxu_tx_data_descriptor(d, f.data(), f.size(), unsigned(rtl8xxxu_tx_rate(48))),
              size_t(RTL8XXXU_TX_DESCRIPTOR));

    // 100 bytes after the descriptor, to one station: no BMCAST.
    EXPECT_EQ(le32(d + 0), 0x8C200064u);
    // The BSS's MAC ID 0, the best effort queue (0), 802.11b and g's rates (4), no aggregation.
    EXPECT_EQ(le32(d + 4), 0x00040040u);
    // The chip's sequence numbers.
    EXPECT_EQ(d[14] | d[15] << 8, 0x8009);
    // RTS at OFDM 24 (8), the driver's rate, the chip's sequence numbers; OFDM 24 Mbit/s (8) with its fallback limits.
    EXPECT_EQ(le32(d + 16), 0x00000188u);
    EXPECT_EQ(le32(d + 20), 0x0001FF08u);

    uint16_t sum = 0;

    for(int i = 0; i < 16; i++) sum ^= uint16_t(d[2 * i] | d[2 * i + 1] << 8);

    EXPECT_EQ(sum, 0);
}

TEST(Rtl8xxxuTx, DataFrameAtACckRateAndWithQos)
{
    auto    f = data_frame(60, true);
    uint8_t d[RTL8XXXU_TX_DESCRIPTOR];

    rtl8xxxu_tx_data_descriptor(d, f.data(), f.size(), unsigned(rtl8xxxu_tx_rate(22)));

    // 802.11b's rate table (6), RTS at CCK 1 Mbit/s; QoS data numbers its own frames.
    EXPECT_EQ(le32(d + 4), 0x00060040u);
    EXPECT_EQ(le32(d + 16), 0x00000140u);
    EXPECT_EQ(le32(d + 20), 0x0001FF03u);
    EXPECT_EQ(d[14] | d[15] << 8, 0x0009);
}

TEST(Rtl8xxxuTx, WhichFramesAreData)
{
    auto f = data_frame(40, false);

    EXPECT_TRUE(rtl8xxxu_tx_is_data(f.data(), f.size()));
    f[4] = 0x01;  // To a group.
    EXPECT_FALSE(rtl8xxxu_tx_is_data(f.data(), f.size()));

    auto probe = probe_request(40, 0);

    probe[4] = 0x02;
    EXPECT_FALSE(rtl8xxxu_tx_is_data(probe.data(), probe.size()));
}

TEST(Rtl8xxxuTx, Rates)
{
    EXPECT_EQ(rtl8xxxu_tx_rate(0), 0);
    EXPECT_EQ(rtl8xxxu_tx_rate(2), 0);
    EXPECT_EQ(rtl8xxxu_tx_rate(11), 2);
    EXPECT_EQ(rtl8xxxu_tx_rate(22), 3);
    EXPECT_EQ(rtl8xxxu_tx_rate(12), 4);
    EXPECT_EQ(rtl8xxxu_tx_rate(108), 11);
    EXPECT_EQ(rtl8xxxu_tx_rate(13), -1);
}

TEST(Rtl8xxxuTx, EndpointsOfTheAccessCategories)
{
    // Voice, and management frames, by the first endpoint, whatever their number.
    for(unsigned ntx = 1; ntx <= 3; ntx++) EXPECT_EQ(rtl8xxxu_tx_pipe(ntx, RTL8XXXU_AC_VO), 0u);

    EXPECT_EQ(rtl8xxxu_tx_pipe(3, RTL8XXXU_AC_VI), 1u);
    EXPECT_EQ(rtl8xxxu_tx_pipe(3, RTL8XXXU_AC_BE), 2u);
    EXPECT_EQ(rtl8xxxu_tx_pipe(3, RTL8XXXU_AC_BK), 2u);
    EXPECT_EQ(rtl8xxxu_tx_pipe(2, RTL8XXXU_AC_VI), 0u);
    EXPECT_EQ(rtl8xxxu_tx_pipe(2, RTL8XXXU_AC_BE), 1u);
    EXPECT_EQ(rtl8xxxu_tx_pipe(1, RTL8XXXU_AC_BK), 0u);
}

}  // namespace