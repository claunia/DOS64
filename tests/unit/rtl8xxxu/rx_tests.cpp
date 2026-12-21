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
 * @brief Tests of RTL8XXXU.SYS's receive path: the frames of a bulk IN transfer, and their signal.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "rtl8xxxu.h"

namespace
{

void put32(std::vector<uint8_t> &b, size_t at, uint32_t v)
{
    for(int i = 0; i < 4; i++) b[at + i] = uint8_t(v >> (8 * i));
}

/** A frame for the chip to pack: its descriptor's flags, its rate, its PHY status' phydw1 and its bytes. */
struct Frame
{
    uint32_t             flags = R92C_RXDW0_PHYST;
    uint8_t              rate  = 4;
    uint32_t             phydw1;
    std::vector<uint8_t> bytes;
};

/** A transfer as the chip packs it: each frame 128 bytes aligned, the first descriptor telling how many there are. */
std::vector<uint8_t> pack(const std::vector<Frame> &frames, unsigned count)
{
    std::vector<uint8_t> t;

    for(size_t f = 0; f < frames.size(); f++)
    {
        size_t at = (t.size() + 127) & ~size_t(127);

        t.resize(at + 24 + 32 + frames[f].bytes.size(), 0);
        put32(t, at, uint32_t(frames[f].bytes.size()) | 4u << 16 | frames[f].flags);

        if(f == 0) put32(t, at + 8, count << 16);

        put32(t, at + 12, frames[f].rate);
        put32(t, at + 24 + 4, frames[f].phydw1);
        std::memcpy(&t[at + 24 + 32], frames[f].bytes.data(), frames[f].bytes.size());
    }

    return t;
}

struct Received
{
    std::vector<std::vector<uint8_t>> frames;
    std::vector<int>                  rssi;
    std::vector<uint8_t>              rates;

    static void handler(void *context, const rtl8xxxu_rx_frame *f)
    {
        auto *r = static_cast<Received *>(context);

        r->frames.emplace_back(f->frame, f->frame + f->length);
        r->rssi.push_back(f->rssi_known ? f->rssi : 999);
        r->rates.push_back(f->rate);
    }
};

std::vector<uint8_t> bytes(size_t n, uint8_t first)
{
    std::vector<uint8_t> b(n);

    for(size_t i = 0; i < n; i++) b[i] = uint8_t(first + i);

    return b;
}

TEST(Rtl8xxxuRx, SeveralFramesInATransfer)
{
    Frame a, b, c;

    a.bytes  = bytes(100, 0x10);
    a.phydw1 = 60 << 1;  // -50 dBm.
    b.bytes  = bytes(300, 0x40);
    b.phydw1 = 30 << 1;  // -80 dBm.
    b.rate   = 12;
    c.bytes  = bytes(24, 0x80);
    c.phydw1 = 100 << 1;

    auto              t = pack({a, b, c}, 3);
    Received          r;
    rtl8xxxu_rx_stats stats{};

    EXPECT_EQ(rtl8xxxu_rx_transfer(t.data(), uint32_t(t.size()), false, Received::handler, &r, &stats), 3u);
    ASSERT_EQ(r.frames.size(), 3u);
    EXPECT_EQ(r.frames[0], a.bytes);
    EXPECT_EQ(r.frames[1], b.bytes);
    EXPECT_EQ(r.frames[2], c.bytes);
    EXPECT_EQ(r.rssi[0], -50);
    EXPECT_EQ(r.rssi[1], -80);
    EXPECT_EQ(r.rssi[2], -10);
    EXPECT_EQ(r.rates[1], 12);
    EXPECT_EQ(stats.transfers, 1u);
    EXPECT_EQ(stats.frames, 3u);
}

TEST(Rtl8xxxuRx, CrcAndIcvErrorsAreDropped)
{
    Frame good, crc, icv;

    good.bytes = bytes(40, 1);
    crc.bytes  = bytes(40, 2);
    crc.flags |= R92C_RXDW0_CRCERR;
    icv.bytes = bytes(40, 3);
    icv.flags |= R92C_RXDW0_ICVERR;

    auto              t = pack({crc, good, icv}, 3);
    Received          r;
    rtl8xxxu_rx_stats stats{};

    EXPECT_EQ(rtl8xxxu_rx_transfer(t.data(), uint32_t(t.size()), false, Received::handler, &r, &stats), 1u);
    ASSERT_EQ(r.frames.size(), 1u);
    EXPECT_EQ(r.frames[0], good.bytes);
    EXPECT_EQ(stats.crc_errors, 1u);
    EXPECT_EQ(stats.icv_errors, 1u);
}

TEST(Rtl8xxxuRx, WithoutPhyStatusNoSignal)
{
    Frame f;

    f.flags = 0;
    f.bytes = bytes(30, 9);

    auto              t = pack({f}, 1);
    Received          r;
    rtl8xxxu_rx_stats stats{};

    rtl8xxxu_rx_transfer(t.data(), uint32_t(t.size()), false, Received::handler, &r, &stats);
    ASSERT_EQ(r.frames.size(), 1u);
    EXPECT_EQ(r.rssi[0], 999);
}

TEST(Rtl8xxxuRx, TruncatedAndShortTransfers)
{
    Frame f;

    f.bytes = bytes(200, 0);

    auto              t = pack({f, f}, 2);
    Received          r;
    rtl8xxxu_rx_stats stats{};

    // The second frame is cut short: the first is taken.
    EXPECT_EQ(rtl8xxxu_rx_transfer(t.data(), uint32_t(t.size() - 10), false, Received::handler, &r, &stats), 1u);
    EXPECT_EQ(stats.truncated, 1u);

    // Shorter than a descriptor.
    EXPECT_EQ(rtl8xxxu_rx_transfer(t.data(), 20, false, Received::handler, &r, &stats), 0u);
    EXPECT_EQ(stats.truncated, 2u);

    // A descriptor that tells more frames than the transfer has.
    auto one = pack({f}, 5);

    r.frames.clear();
    EXPECT_EQ(rtl8xxxu_rx_transfer(one.data(), uint32_t(one.size()), false, Received::handler, &r, &stats), 1u);
    EXPECT_EQ(r.frames.size(), 1u);

    // No frame at all.
    auto none = pack({f}, 0);

    EXPECT_EQ(rtl8xxxu_rx_transfer(none.data(), uint32_t(none.size()), false, Received::handler, &r, &stats), 0u);
    EXPECT_EQ(stats.empty, 1u);
}

TEST(Rtl8xxxuRx, TooShortFramesAreDropped)
{
    Frame f;

    f.bytes = bytes(9, 0);

    auto              t = pack({f}, 1);
    Received          r;
    rtl8xxxu_rx_stats stats{};

    EXPECT_EQ(rtl8xxxu_rx_transfer(t.data(), uint32_t(t.size()), false, Received::handler, &r, &stats), 0u);
    EXPECT_EQ(stats.too_short, 1u);
}

TEST(Rtl8xxxuRx, CckSignal)
{
    uint8_t phy[32] = {};

    // Without CCK's high power: the report in bits 6-7, the gain in bits 1-5.
    phy[5] = 0x4A;
    EXPECT_EQ(rtl8xxxu_rssi(0, phy, false), -12 - 0x0A);

    // With it: the report in bits 5-6, the gain in bits 0-4, doubled.
    phy[5] = 0x2A;
    EXPECT_EQ(rtl8xxxu_rssi(3, phy, true), -12 - 20);

    phy[5] = 0x00;
    EXPECT_EQ(rtl8xxxu_rssi(1, phy, false), 16);
}

TEST(Rtl8xxxuRx, OfdmSignal)
{
    uint8_t phy[32] = {};

    phy[4] = 70 << 1;
    EXPECT_EQ(rtl8xxxu_rssi(4, phy, false), -40);
    EXPECT_EQ(rtl8xxxu_rssi(20, phy, true), -40);
}

}  // namespace