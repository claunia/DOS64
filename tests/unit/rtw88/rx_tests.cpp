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
 * @brief Tests of RTW88.SYS's receive path: the frames of a bulk IN transfer, and their signal.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "rtw88.h"

namespace
{

void put32(uint8_t *p, uint32_t v)
{
    p[0] = uint8_t(v);
    p[1] = uint8_t(v >> 8);
    p[2] = uint8_t(v >> 16);
    p[3] = uint8_t(v >> 24);
}

/**
 * Appends a frame of @p body bytes and its FCS to @p t, after its descriptor and, with @p phy, a PHY status of
 * page @p page and @p power, 8 bytes aligned. @p w0_extra goes in the descriptor's first word.
 */
void append(std::vector<uint8_t> &t, size_t body, bool phy, uint8_t page, uint8_t power, uint8_t rate,
            uint32_t w0_extra = 0, bool c2h = false)
{
    size_t  start                  = t.size();
    uint8_t d[RTW88_RX_DESCRIPTOR] = {};
    size_t  len                    = body + RTW88_FCS;

    put32(d, uint32_t(len) | (phy ? (4u << 16) | (1u << 26) : 0) | w0_extra);
    put32(d + 8, c2h ? 1u << 28 : 0);
    put32(d + 12, rate);
    t.insert(t.end(), d, d + sizeof(d));

    if(phy)
    {
        uint8_t s[32] = {};

        s[0] = page;
        s[1] = power;
        t.insert(t.end(), s, s + sizeof(s));
    }

    for(size_t i = 0; i < len; i++) t.push_back(uint8_t(i == 0 ? 0x80 : i));

    while((t.size() - start) % 8) t.push_back(0xEE);
}

struct Seen
{ std::vector<rtw88_rx_frame> frames; };

void handler(void *c, const rtw88_rx_frame *f) { static_cast<Seen *>(c)->frames.push_back(*f); }

TEST(Rtw88Rx, TakesTheFramesOfATransfer)
{
    std::vector<uint8_t> t;

    append(t, 60, true, 1, 60, RTW88_RATE_6M);  // A beacon at OFDM 6, -50 dBm.
    append(t, 37, false, 0, 0, RTW88_RATE_1M);  // No PHY status.

    Seen           s;
    rtw88_rx_stats st = {};

    EXPECT_EQ(rtw88_rx_transfer(t.data(), uint32_t(t.size()), 0, handler, &s, &st), 2u);
    ASSERT_EQ(s.frames.size(), 2u);
    EXPECT_EQ(s.frames[0].length, 60u);
    EXPECT_EQ(s.frames[0].frame[0], 0x80);
    EXPECT_EQ(s.frames[0].frame, t.data() + RTW88_RX_DESCRIPTOR + 32);
    EXPECT_TRUE(s.frames[0].signal_known);
    EXPECT_EQ(s.frames[0].signal, -50);
    EXPECT_EQ(s.frames[1].length, 37u);
    EXPECT_FALSE(s.frames[1].signal_known);
    EXPECT_EQ(st.frames, 2u);
}

TEST(Rtw88Rx, DropsBadFramesAndReports)
{
    std::vector<uint8_t> t;

    append(t, 40, true, 1, 50, RTW88_RATE_6M, 1u << 14);  // Bad FCS.
    append(t, 40, true, 1, 50, RTW88_RATE_6M, 1u << 15);  // Bad ICV: handed on, as rtw88 does.
    append(t, 16, false, 0, 0, RTW88_RATE_1M, 0, true);   // The firmware's report.
    append(t, 40, true, 1, 50, RTW88_RATE_6M);

    Seen           s;
    rtw88_rx_stats st = {};

    EXPECT_EQ(rtw88_rx_transfer(t.data(), uint32_t(t.size()), 0, handler, &s, &st), 2u);
    ASSERT_EQ(s.frames.size(), 2u);
    EXPECT_TRUE(s.frames[0].icv_error);
    EXPECT_FALSE(s.frames[1].icv_error);
    EXPECT_EQ(st.crc_errors, 1u);
    EXPECT_EQ(st.icv_errors, 1u);
    EXPECT_EQ(st.c2h, 1u);
}

TEST(Rtw88Rx, PassesProtectedFramesAsReceived)
{
    std::vector<uint8_t> t;

    // A protected data frame left to the host (SWDEC), CCMP's header and MIC in its 64 bytes, and one the chip says it
    // decrypted (security type 4, CCMP, without SWDEC), which it can only do with a key.
    append(t, 64, true, 1, 50, RTW88_RATE_6M, 1u << 27);
    append(t, 64, true, 1, 50, RTW88_RATE_6M, 4u << 20);

    Seen           s;
    rtw88_rx_stats st = {};

    EXPECT_EQ(rtw88_rx_transfer(t.data(), uint32_t(t.size()), 0, handler, &s, &st), 2u);
    ASSERT_EQ(s.frames.size(), 2u);

    // The whole frame, less only its FCS.
    EXPECT_EQ(s.frames[0].length, 64u);
    EXPECT_TRUE(s.frames[0].swdec);
    EXPECT_FALSE(s.frames[0].decrypted);
    EXPECT_EQ(s.frames[0].enc_type, 0);
    EXPECT_EQ(s.frames[1].enc_type, 4);
    EXPECT_TRUE(s.frames[1].decrypted);
    EXPECT_EQ(st.decrypted, 1u);
}

TEST(Rtw88Rx, StopsAtWhatItCannotTrust)
{
    std::vector<uint8_t> t;

    append(t, 40, true, 1, 50, RTW88_RATE_MAX);  // No such rate.

    Seen           s;
    rtw88_rx_stats st = {};

    EXPECT_EQ(rtw88_rx_transfer(t.data(), uint32_t(t.size()), 0, handler, &s, &st), 0u);
    EXPECT_EQ(st.invalid, 1u);

    // A frame that runs past the transfer.
    t.clear();
    append(t, 100, false, 0, 0, RTW88_RATE_1M);
    st = {};
    EXPECT_EQ(rtw88_rx_transfer(t.data(), 60, 0, handler, &s, &st), 0u);
    EXPECT_EQ(st.truncated, 1u);
}

TEST(Rtw88Rx, ReckonsTheSignalOfCck)
{
    uint8_t s[32] = {};
    int8_t  dbm   = 0;

    // Page 0: VGA 5 (bits 8-12 of word 3), LNA 2 (bits 13-15), the LNA's high bit clear.
    put32(s + 12, (5u << 8) | (2u << 13));
    ASSERT_TRUE(rtw88_rx_signal(s, 0, &dbm));
    EXPECT_EQ(dbm, -6 - 10);

    // The other LNA table, its index 10 with the high bit.
    put32(s + 12, (1u << 8) | (2u << 13) | (1u << 23));
    ASSERT_TRUE(rtw88_rx_signal(s, 2, &dbm));
    EXPECT_EQ(dbm, -28 - 2);

    // An index past the first table.
    put32(s + 12, 1u << 23);
    ASSERT_TRUE(rtw88_rx_signal(s, 0, &dbm));
    EXPECT_EQ(dbm, -120);

    s[0] = 2;
    EXPECT_FALSE(rtw88_rx_signal(s, 0, &dbm));
}

struct Reports
{
    std::vector<std::vector<uint8_t>> c2h;
    std::vector<rtw88_rx_frame>       frames;
};

void report(void *c, const uint8_t *c2h, uint32_t length)
{ static_cast<Reports *>(c)->c2h.emplace_back(c2h, c2h + length); }

void frame(void *c, const rtw88_rx_frame *f) { static_cast<Reports *>(c)->frames.push_back(*f); }

TEST(Rtw88Rx, HandsTheFirmwaresReportsOnAndTheWidth)
{
    std::vector<uint8_t> t;

    // An RA report: its ID 0Ch, sequence 1, VHT-MCS 9 of one stream with the short GI, MAC ID 0, ratio 50, 80 MHz.
    const uint8_t c2h[]                  = {0x0C, 0x01, 0xB5, 0x00, 0x00, 0x00, 0x00, 50, 0x02};
    uint8_t       d[RTW88_RX_DESCRIPTOR] = {};

    put32(d, sizeof(c2h));
    put32(d + 8, 1u << 28);
    t.insert(t.end(), d, d + sizeof(d));
    t.insert(t.end(), c2h, c2h + sizeof(c2h));

    while(t.size() % 8) t.push_back(0xEE);

    // A frame of VHT-MCS 7 at 80 MHz.
    size_t start = t.size();

    append(t, 40, false, 0, 0, RTW88_RATE_VHT1SS_MCS0 + 7);
    put32(t.data() + start + 16, 2u << 4);

    Reports        r;
    rtw88_rx_stats st = {};

    EXPECT_EQ(rtw88_rx_transfer_c2h(t.data(), uint32_t(t.size()), 0, frame, report, &r, &st), 1u);
    ASSERT_EQ(r.c2h.size(), 1u);
    EXPECT_EQ(r.c2h[0], std::vector<uint8_t>(c2h, c2h + sizeof(c2h)));
    ASSERT_EQ(r.frames.size(), 1u);
    EXPECT_EQ(r.frames[0].rate, RTW88_RATE_VHT1SS_MCS0 + 7);
    EXPECT_EQ(r.frames[0].bw, RTW88_BW_80);
    EXPECT_EQ(st.c2h, 1u);
}

}  // namespace

/// The ring the transfers wait in.

namespace
{

/** A transfer of @p length bytes, each @p mark. */
std::vector<uint8_t> transfer_of(uint32_t length, uint8_t mark) { return std::vector<uint8_t>(length, mark); }

/** Takes the oldest transfer out of the ring: its bytes, or nothing for an empty ring. */
bool take(rtw88_ring *ring, std::vector<uint8_t> *out)
{
    uint32_t       length = 0;
    const uint8_t *data   = rtw88_ring_peek(ring, &length);

    if(!data) return false;

    out->assign(data, data + length);
    rtw88_ring_drop(ring);
    return true;
}

}  // namespace

TEST(Rtw88Ring, TransfersComeOutInTheirOrder)
{
    std::vector<uint8_t> memory(256), out;
    rtw88_ring           ring;

    rtw88_ring_init(&ring, memory.data(), 256);
    EXPECT_FALSE(take(&ring, &out));

    // Of any length, one of no bytes and one of an odd number too.
    ASSERT_TRUE(rtw88_ring_put(&ring, transfer_of(10, 1).data(), 10));
    ASSERT_TRUE(rtw88_ring_put(&ring, transfer_of(1, 2).data(), 0));
    ASSERT_TRUE(rtw88_ring_put(&ring, transfer_of(33, 3).data(), 33));
    ASSERT_TRUE(take(&ring, &out));
    EXPECT_EQ(out, transfer_of(10, 1));
    ASSERT_TRUE(take(&ring, &out));
    EXPECT_TRUE(out.empty());
    ASSERT_TRUE(take(&ring, &out));
    EXPECT_EQ(out, transfer_of(33, 3));
    EXPECT_FALSE(take(&ring, &out));
}

TEST(Rtw88Ring, AFullRingTakesNoMoreUntilItIsEmptied)
{
    std::vector<uint8_t> memory(256), out;
    rtw88_ring           ring;

    rtw88_ring_init(&ring, memory.data(), 256);

    // 60 bytes and their length are 64: three fit, and the fourth would have the head catch the tail up.
    for(uint8_t n = 0; n < 3; n++) ASSERT_TRUE(rtw88_ring_put(&ring, transfer_of(60, n).data(), 60));

    EXPECT_FALSE(rtw88_ring_put(&ring, transfer_of(60, 9).data(), 60));
    EXPECT_TRUE(rtw88_ring_put(&ring, transfer_of(56, 3).data(), 56));
    EXPECT_FALSE(rtw88_ring_put(&ring, transfer_of(0, 9).data(), 0));

    // One taken makes room at the start, for one that leaves the tail its place.
    ASSERT_TRUE(take(&ring, &out));
    EXPECT_EQ(out, transfer_of(60, 0));
    EXPECT_FALSE(rtw88_ring_put(&ring, transfer_of(60, 9).data(), 60));
    EXPECT_TRUE(rtw88_ring_put(&ring, transfer_of(56, 4).data(), 56));

    for(uint8_t n = 1; n < 5; n++)
    {
        ASSERT_TRUE(take(&ring, &out));
        EXPECT_EQ(out, transfer_of(n < 3 ? 60 : 56, n));
    }

    EXPECT_FALSE(take(&ring, &out));

    // One as large as the ring, or larger, never fits; in an empty ring, one of up to half of it always does,
    // wherever the ring's head is, and a longer one when the head is where it has room in one piece.
    EXPECT_FALSE(rtw88_ring_put(&ring, transfer_of(252, 9).data(), 252));
    EXPECT_TRUE(rtw88_ring_put(&ring, transfer_of(120, 5).data(), 120));
    ASSERT_TRUE(take(&ring, &out));
    EXPECT_EQ(out, transfer_of(120, 5));

    rtw88_ring_init(&ring, memory.data(), 256);
    EXPECT_FALSE(rtw88_ring_put(&ring, transfer_of(252, 9).data(), 252));
    EXPECT_TRUE(rtw88_ring_put(&ring, transfer_of(248, 6).data(), 248));
    ASSERT_TRUE(take(&ring, &out));
    EXPECT_EQ(out, transfer_of(248, 6));
}

TEST(Rtw88Ring, GoesRoundManyTimesWithTransfersOfEveryLength)
{
    std::vector<uint8_t>              memory(1024);
    std::vector<std::vector<uint8_t>> waiting;
    rtw88_ring                        ring;
    std::vector<uint8_t>              out;
    unsigned                          put = 0, taken = 0, refused = 0;

    rtw88_ring_init(&ring, memory.data(), 1023);
    EXPECT_EQ(ring.size, 1020u);

    // Lengths and marks that go through every place of the ring's end; two put for each one taken until it is
    // full, then as many taken as put.
    for(unsigned n = 0; n < 20000; n++)
    {
        auto t = transfer_of((n * 37) % 200, uint8_t(n));

        if(rtw88_ring_put(&ring, t.data(), uint32_t(t.size())))
        {
            waiting.push_back(t);
            put++;
        }
        else
            refused++;

        if(n % 2 || waiting.size() > 8)
        {
            ASSERT_TRUE(take(&ring, &out)) << n;
            ASSERT_EQ(out, waiting.front()) << n;
            waiting.erase(waiting.begin());
            taken++;
        }
    }

    while(take(&ring, &out))
    {
        ASSERT_FALSE(waiting.empty());
        ASSERT_EQ(out, waiting.front());
        waiting.erase(waiting.begin());
        taken++;
    }

    EXPECT_TRUE(waiting.empty());
    EXPECT_EQ(put, taken);
    EXPECT_GT(put, 15000u);
    EXPECT_EQ(ring.head, ring.tail);
    (void)refused;
}