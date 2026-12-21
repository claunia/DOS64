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
 * @brief Tests of RTW88.SYS's transmit path: the descriptors of a management frame, of a data frame and of the
 * reserved pages, their checksum, the rates, and the queues of data frames.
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

/** A data frame to the access point, To DS, of @p length bytes, with QoS and its TID when @p tid >= 0. */
std::vector<uint8_t> data_frame(size_t length, int tid = -1)
{
    std::vector<uint8_t> f(length, 0x5A);

    f[0] = tid >= 0 ? 0x88 : 0x08;
    f[1] = 0x01;
    std::memcpy(f.data() + 4, "\x00\x11\x22\x33\x44\x55", 6);
    std::memcpy(f.data() + 10, "\x02\x00\x00\x00\x00\x01", 6);
    std::memcpy(f.data() + 16, "\x00\x11\x22\x33\x44\x55", 6);
    // Sequence number 123h, fragment 0.
    f[22] = 0x30;
    f[23] = 0x12;

    if(tid >= 0)
    {
        f[24] = uint8_t(tid);
        f[25] = 0;
    }

    return f;
}

TEST(Rtw88Tx, TellsDataFromManagement)
{
    auto d = data_frame(60);
    auto m = probe_request(60);

    EXPECT_TRUE(rtw88_tx_is_data(d.data(), d.size()));
    EXPECT_FALSE(rtw88_tx_is_data(m.data(), m.size()));
    EXPECT_FALSE(rtw88_tx_is_data(d.data(), 20));
}

TEST(Rtw88Tx, QueuesDataByItsTid)
{
    // Without QoS, best effort: TID 0.
    auto f = data_frame(60);

    EXPECT_EQ(rtw88_tx_data_qsel(f.data(), f.size()), 0u);

    // With QoS, the TID of its QoS Control field, of 0 to 7.
    for(int tid = 0; tid < 8; tid++)
    {
        auto q = data_frame(60, tid);

        EXPECT_EQ(rtw88_tx_data_qsel(q.data(), q.size()), unsigned(tid));
    }

    auto q = data_frame(60, 0x0E);

    EXPECT_EQ(rtw88_tx_data_qsel(q.data(), q.size()), 6u);

    // Too short for its QoS Control field.
    EXPECT_EQ(rtw88_tx_data_qsel(q.data(), 25), 0u);

    // Each TID's endpoint with three, as rtw_usb_parse() maps them: best effort and background by the normal queue's,
    // video and voice by the high's.
    rtw88_rqpn       rqpn;
    rtw88_page_table pages;

    ASSERT_TRUE(rtw88_queues(3, &rqpn, &pages));

    const int expected[8] = {2, 2, 2, 2, 1, 1, 1, 1};

    for(unsigned tid = 0; tid < 8; tid++) EXPECT_EQ(rtw88_qsel_endpoint(&rqpn, tid), expected[tid]) << tid;
}

TEST(Rtw88Tx, DescriptorOfADataFrameAt24Ghz)
{
    auto    f = data_frame(100);
    uint8_t d[RTW88_TX_DESCRIPTOR];

    // 24 Mbit/s, 48 in 500 kbit/s.
    int rate = rtw88_tx_rate(48, false);

    ASSERT_EQ(rate, 8);
    ASSERT_EQ(rtw88_tx_data_descriptor(d, f.data(), f.size(), unsigned(rate), false), size_t(RTW88_TX_DESCRIPTOR));

    // 100 bytes after 48, unicast, last segment, one sequence counter.
    EXPECT_EQ(le32(d + 0), 0x84300064u);
    // MAC ID 0, best effort's TID 0, 802.11b and g's rate table (6), no security type.
    EXPECT_EQ(le32(d + 4), 0x00060000u);
    EXPECT_EQ(le32(d + 8), 0u);
    // The rate used as given, no fall back, hardware sequence number 0.
    EXPECT_EQ(le32(d + 12), 0x00000500u);
    EXPECT_EQ(le32(d + 16), 8u);
    EXPECT_EQ(le32(d + 20), 0u);
    EXPECT_EQ(le32(d + 24), 0u);
    EXPECT_EQ(le32(d + 28) & 0xFFFF0000u, 0x01000000u);
    // The chip's sequence numbers; the frame's in the software's field.
    EXPECT_EQ(le32(d + 32), 0x00008000u);
    EXPECT_EQ(le32(d + 36), 0x00123000u);
    EXPECT_EQ(le32(d + 40), 0u);
    EXPECT_EQ(le32(d + 44), 0u);
    EXPECT_EQ(xor16(d), 0);
}

TEST(Rtw88Tx, DescriptorOfAProtectedQosFrameAt5Ghz)
{
    auto    f = data_frame(120, 6);
    uint8_t d[RTW88_TX_DESCRIPTOR];

    // Protected: the layer encrypted it, and the descriptor says nothing of it.
    f[1] |= 0x40;
    rtw88_tx_data_descriptor(d, f.data(), f.size(), RTW88_RATE_6M, true);

    // A QoS data frame keeps the layer's sequence number: neither DISQSELSEQ nor EN_HWSEQ.
    EXPECT_EQ(le32(d + 0), 0x04300078u);
    EXPECT_EQ(le32(d + 32), 0u);
    EXPECT_EQ(le32(d + 36), 0x00123000u);
    // Voice's TID 6, 802.11g's rate table (7), security type 0.
    EXPECT_EQ(le32(d + 4), 0x00070600u);
    EXPECT_EQ(le32(d + 16), uint32_t(RTW88_RATE_6M));
    EXPECT_EQ(xor16(d), 0);
}

TEST(Rtw88Tx, DescriptorOfADataFrameToAGroup)
{
    auto    f = data_frame(80);
    uint8_t d[RTW88_TX_DESCRIPTOR];

    f[4] = 0xFF;
    rtw88_tx_data_descriptor(d, f.data(), f.size(), RTW88_RATE_1M, false);
    EXPECT_NE(le32(d + 0) & (1u << 24), 0u);
}

TEST(Rtw88Tx, DescriptorOfTheReservedPages)
{
    uint8_t d[RTW88_TX_DESCRIPTOR];

    rtw88_tx_reserved_descriptor(d, 4096);
    EXPECT_EQ(le32(d + 0), 0x04301000u);
    EXPECT_EQ(le32(d + 4), uint32_t(RTW88_QSEL_BEACON) << 8);
    EXPECT_EQ(xor16(d), 0);
}

TEST(Rtw88Tx, DescriptorOfAQosFrameAtTheFirmwaresRate)
{
    auto              f = data_frame(100, 6);
    uint8_t           d[RTW88_TX_DESCRIPTOR];
    const rtw88_tx_rc rc = {0, 10, RTW88_RATE_VHT1SS_MCS9, RTW88_BW_80, false, false};

    ASSERT_EQ(rtw88_tx_data_descriptor_rc(d, f.data(), f.size(), &rc), size_t(RTW88_TX_DESCRIPTOR));

    // The layer's sequence number, a QoS data frame's: neither DISQSELSEQ nor EN_HWSEQ.
    EXPECT_EQ(le32(d + 0), 0x04300064u);
    // MAC ID 0, voice's TID 6, the RA's rate table 10 (ARFR1_AC_1SS).
    EXPECT_EQ(le32(d + 4), 0x000A0600u);
    // Neither USE_RATE nor DISDATAFB: the firmware's RA, starting from VHT-MCS 9 of one stream, at 80 MHz.
    EXPECT_EQ(le32(d + 12), 0u);
    EXPECT_EQ(le32(d + 16), 0x35u);
    EXPECT_EQ(le32(d + 20), 0x40u);
    EXPECT_EQ(le32(d + 32), 0u);
    EXPECT_EQ(le32(d + 36), 0x00123000u);
    EXPECT_EQ(xor16(d), 0);

    // One without QoS, at the RA too, is numbered by the chip.
    auto n = data_frame(100);

    rtw88_tx_data_descriptor_rc(d, n.data(), n.size(), &rc);
    EXPECT_EQ(le32(d + 0), 0x84300064u);
    EXPECT_EQ(le32(d + 32), 0x00008000u);
    EXPECT_EQ(xor16(d), 0);

    // Best effort, 802.11n at 20 MHz from MCS 7.
    auto              g   = data_frame(60, 0);
    const rtw88_tx_rc rc2 = {0, 3, RTW88_RATE_MCS7, RTW88_BW_20, false, false};

    rtw88_tx_data_descriptor_rc(d, g.data(), g.size(), &rc2);
    EXPECT_EQ(le32(d + 4), 0x00030000u);
    EXPECT_EQ(le32(d + 16), 0x13u);
    EXPECT_EQ(le32(d + 20), 0u);
}

TEST(Rtw88Tx, DescriptorOfAFrameForAnAmpdu)
{
    auto              f = data_frame(100, 0);
    uint8_t           d[RTW88_TX_DESCRIPTOR];
    const rtw88_tx_rc rc = {0, 10, RTW88_RATE_VHT1SS_MCS9, RTW88_BW_80, false, false};

    // get_tx_ampdu_factor(): 8, 16, 32 and 64 KiB are 3, 7, 15 and 31 pairs of frames; half the window at most.
    EXPECT_EQ(rtw88_tx_max_agg(0x00, 64), 3u);
    EXPECT_EQ(rtw88_tx_max_agg(0x01, 64), 7u);
    EXPECT_EQ(rtw88_tx_max_agg(0x02, 64), 15u);
    EXPECT_EQ(rtw88_tx_max_agg(0x17, 64), 31u);
    EXPECT_EQ(rtw88_tx_max_agg(0x17, 32), 16u);
    EXPECT_EQ(rtw88_tx_max_agg(0x17, 8), 4u);
    EXPECT_EQ(rtw88_tx_max_agg(0x17, 1), 0u);

    // A-MPDUs of 64 KiB, 4 microseconds between their frames (density 5): AGG_EN, AMPDU_DEN 5, MAX_AGG_NUM 31.
    rtw88_tx_data_descriptor_rc(d, f.data(), f.size(), &rc);

    const uint32_t w1 = le32(d + 4), w4 = le32(d + 16), w5 = le32(d + 20), w9 = le32(d + 36);

    rtw88_tx_aggregate(d, 0x17, rtw88_tx_max_agg(0x17, 64));
    EXPECT_EQ(le32(d + 0), 0x04300064u);
    EXPECT_EQ(le32(d + 8), 0x00501000u);
    EXPECT_EQ(le32(d + 12), 0x003E0000u);
    EXPECT_EQ(le32(d + 32), 0u);
    // The rest as it was, the security type too once the chip encrypts it.
    EXPECT_EQ(le32(d + 4), w1);
    EXPECT_EQ(le32(d + 16), w4);
    EXPECT_EQ(le32(d + 20), w5);
    EXPECT_EQ(le32(d + 36), w9);
    EXPECT_EQ(xor16(d), 0);

    rtw88_tx_encrypt(d);
    EXPECT_EQ(le32(d + 4), w1 | 0x00C00000u);
    EXPECT_EQ(le32(d + 8), 0x00501000u);
    EXPECT_EQ(xor16(d), 0);
}

TEST(Rtw88Tx, TellsTheHandshakesFramesApart)
{
    // LLC/SNAP after the header: of a QoS data frame, 26 bytes; with CCMP's header, 8 more.
    auto f = data_frame(100, 0);

    EXPECT_FALSE(rtw88_tx_is_eapol(f.data(), f.size()));
    f[32] = 0x88;
    f[33] = 0x8E;
    EXPECT_TRUE(rtw88_tx_is_eapol(f.data(), f.size()));
    f[1] |= 0x40;
    EXPECT_FALSE(rtw88_tx_is_eapol(f.data(), f.size()));
    f[40] = 0x88;
    f[41] = 0x8E;
    EXPECT_TRUE(rtw88_tx_is_eapol(f.data(), f.size()));

    // Without QoS, 2 bytes before; and never a management frame, nor one cut short.
    auto n = data_frame(100);

    n[30] = 0x88;
    n[31] = 0x8E;
    EXPECT_TRUE(rtw88_tx_is_eapol(n.data(), n.size()));
    EXPECT_FALSE(rtw88_tx_is_eapol(n.data(), 31));

    auto p = probe_request(100);

    p[30] = 0x88;
    p[31] = 0x8E;
    EXPECT_FALSE(rtw88_tx_is_eapol(p.data(), p.size()));
}

TEST(Rtw88Tx, DescriptorOfAnH2cPacket)
{
    uint8_t d[RTW88_TX_DESCRIPTOR];

    ASSERT_EQ(rtw88_tx_h2c_descriptor(d, 32), size_t(RTW88_TX_DESCRIPTOR));
    // Its size alone, without an offset nor the last segment, as rtw_usb_write_data_h2c() fills it; the H2C queue.
    EXPECT_EQ(le32(d + 0), 32u);
    EXPECT_EQ(le32(d + 4), 0x00001300u);
    EXPECT_EQ(le32(d + 12), 0u);
    EXPECT_EQ(xor16(d), 0);
}

}  // namespace