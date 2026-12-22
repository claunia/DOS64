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
 * @file iso_tests.cpp
 * @brief Unit tests for isochronous streams' schedule and the host controllers' isochronous descriptors, from
 * drivers/usb/iso.c.
 */

#include <gtest/gtest.h>

#include "iso.h"

TEST(UsbIso, Interval)
{
    // Full speed: 2^(bInterval - 1) frames of 8 microframes.
    EXPECT_EQ(iso_interval(1, 1), 8u);
    EXPECT_EQ(iso_interval(1, 4), 64u);
    EXPECT_EQ(iso_interval(1, 0), 8u);

    // High speed and SuperSpeed: microframes.
    EXPECT_EQ(iso_interval(3, 1), 1u);
    EXPECT_EQ(iso_interval(3, 4), 8u);
    EXPECT_EQ(iso_interval(4, 2), 2u);
    EXPECT_EQ(iso_interval(3, 16), 32768u);
    EXPECT_EQ(iso_interval(3, 200), 32768u);
}

TEST(UsbIso, FrameExtend)
{
    // UHCI's 11 bits, OHCI's 16, EHCI's and xHCI's 14: each wrap carries into the bits above.
    EXPECT_EQ(iso_frame_extend(0, 5, 11), 5u);
    EXPECT_EQ(iso_frame_extend(2040, 3, 11), 2051u);
    EXPECT_EQ(iso_frame_extend(0x10FFFF, 0x0001, 16), 0x110001u);
    EXPECT_EQ(iso_frame_extend(0x3FFF, 0x3FFF, 14), 0x3FFFu);
    EXPECT_EQ(iso_frame_extend(0x7FFE, 0x0002, 14), 0x8002u);
}

TEST(UsbIso, Schedule)
{
    iso_clock clock = {0, 1};

    // The first packet goes in the first frame the controller can still be given, then one each interval.
    EXPECT_EQ(iso_schedule(&clock, 100), 100u);
    EXPECT_EQ(iso_schedule(&clock, 100), 101u);
    EXPECT_EQ(iso_schedule(&clock, 101), 102u);

    // A stream that fell behind starts again at the earliest.
    EXPECT_EQ(iso_schedule(&clock, 200), 200u);
    EXPECT_EQ(clock.next, 201u);

    // A longer interval keeps its phase: multiples of it.
    iso_clock slow = {0, 8};

    EXPECT_EQ(iso_schedule(&slow, 13), 16u);
    EXPECT_EQ(iso_schedule(&slow, 13), 24u);
    EXPECT_EQ(iso_schedule(&slow, 40), 40u);
    EXPECT_EQ(iso_schedule(&slow, 41), 48u);
}

TEST(UsbIso, XhciControl)
{
    // Full speed audio: one packet of 192 bytes, as soon as possible, an event at its end.
    uint32_t control = iso_xhci_control(192, 192, 0, false);

    EXPECT_EQ(control >> 10 & 63, 5u);    // Isoch TRB.
    EXPECT_TRUE(control & ISO_XHCI_SIA);  // Start Isoch ASAP.
    EXPECT_TRUE(control & 1u << 5);       // IOC.
    EXPECT_FALSE(control & 1u << 2);      // No ISP on an OUT.
    EXPECT_EQ(control >> 7 & 3, 0u);      // TBC: one burst.
    EXPECT_EQ(control >> 16 & 15, 0u);    // TLBPC: one packet in it.
    EXPECT_FALSE(control & 1u);           // The cycle bit is enqueue's.
    EXPECT_TRUE(iso_xhci_control(0, 192, 0, true) & 1u << 2);

    // A high speed endpoint of 3 transactions of 1024 bytes: 2500 bytes are 3 packets in one burst.
    control = iso_xhci_control(2500, 1024, 2, true);
    EXPECT_EQ(control >> 7 & 3, 0u);
    EXPECT_EQ(control >> 16 & 15, 2u);

    // SuperSpeed, bursts of 2: 5 packets are 3 bursts, the last of one packet.
    control = iso_xhci_control(5 * 1024, 1024, 1, true);
    EXPECT_EQ(control >> 7 & 3, 2u);
    EXPECT_EQ(control >> 16 & 15, 0u);

    // A TD of no bytes is still one packet.
    control = iso_xhci_control(0, 1024, 1, false);
    EXPECT_EQ(control >> 7 & 3, 0u);
    EXPECT_EQ(control >> 16 & 15, 0u);
}

TEST(UsbIso, Itd)
{
    uint32_t itd[ISO_ITD_DWORDS];

    memset(itd, 0xAA, sizeof(itd));
    iso_itd_setup(itd, 5, 2, true, 1024 | 2 << 11, 3, 0x123456000ULL);

    EXPECT_EQ(itd[0], 0xAAAAAAAAu);  // The link is left as it is.

    for(int t = 1; t <= 8; t++) EXPECT_EQ(itd[t], 0u);

    EXPECT_EQ(itd[9], 0x23456000u | 2u << 8 | 5u);
    EXPECT_EQ(itd[10], 0x23457000u | 1u << 11 | 1024u);
    EXPECT_EQ(itd[11], 0x23458000u | 3u);
    EXPECT_EQ(itd[15], 0x2345C000u);
    EXPECT_EQ(itd[16], 1u);
    EXPECT_EQ(itd[22], 1u);

    // A transaction at 5000 bytes in, in page 1, of 192 bytes.
    uint32_t t = iso_itd_transaction(5000, 192, true);

    EXPECT_TRUE(t & ISO_ITD_ACTIVE);
    EXPECT_EQ(t >> 16 & 0xFFF, 192u);
    EXPECT_TRUE(t & 1u << 15);
    EXPECT_EQ(t >> 12 & 7, 1u);
    EXPECT_EQ(t & 0xFFF, 5000u - 4096u);

    // Retired: 100 bytes came, without an error; then one with a transaction error.
    uint32_t length = 0;

    EXPECT_TRUE(iso_itd_result((t & ~(ISO_ITD_ACTIVE | 0xFFF0000u)) | 100u << 16, &length));
    EXPECT_EQ(length, 100u);
    EXPECT_FALSE(iso_itd_result(1u << 28 | 50u << 16, &length));
}

TEST(UsbIso, Sitd)
{
    uint32_t sitd[ISO_SITD_DWORDS] = {0x12345678};

    // An OUT of 400 bytes: three start splits, from microframe 0, the first its beginning.
    iso_sitd_fill(sitd, 7, 1, false, 3, 4, 0x200000F00ULL, 400);
    EXPECT_EQ(sitd[0], 0x12345678u);
    EXPECT_EQ(sitd[1], 4u << 24 | 3u << 16 | 1u << 8 | 7u);
    EXPECT_EQ(sitd[2], 0x07u);
    EXPECT_EQ(sitd[3], 400u << 16 | ISO_SITD_ACTIVE);
    EXPECT_EQ(sitd[4], 0x00000F00u);
    EXPECT_EQ(sitd[5], 0x00001000u | 1u << 3 | 3u);
    EXPECT_EQ(sitd[6], 1u);
    EXPECT_EQ(sitd[7], 2u);
    EXPECT_EQ(sitd[8], 2u);

    // An OUT of 188 bytes or fewer is all of it in one split.
    iso_sitd_fill(sitd, 7, 1, false, 3, 4, 0x1000, 188);
    EXPECT_EQ(sitd[2], 0x01u);
    EXPECT_EQ(sitd[5], 0x2000u | 1u);

    // An IN: a start split in microframe 0, complete splits in 2 to 7.
    iso_sitd_fill(sitd, 7, 1, true, 3, 4, 0x1000, 192);
    EXPECT_EQ(sitd[1] >> 31, 1u);
    EXPECT_EQ(sitd[2], 0xFC01u);
    EXPECT_EQ(sitd[5], 0x2000u);

    // 192 asked, 92 left: 100 came.
    uint32_t length = 0;

    sitd[3] = 92u << 16;
    EXPECT_TRUE(iso_sitd_result(sitd, 192, &length));
    EXPECT_EQ(length, 100u);

    sitd[3] = 1u << 2;  // A missed microframe.
    EXPECT_FALSE(iso_sitd_result(sitd, 192, &length));
}

TEST(UsbIso, Ohci)
{
    uint32_t td[ISO_OHCI_TD_DWORDS];

    // A packet of 192 bytes that crosses into the next page.
    iso_ohci_fill(td, 0x1234, 0x10000FC0, 192, 0x20000);
    EXPECT_EQ(td[0], 0xFu << 28 | 7u << 21 | 0x1234u);
    EXPECT_EQ(td[1], 0x10000000u);
    EXPECT_EQ(td[2], 0x20000u);
    EXPECT_EQ(td[3], 0x10000FC0u + 191u);
    EXPECT_EQ(td[4], 0xE000u | 0xFC0u);
    EXPECT_FALSE(iso_ohci_retired(td));

    // Retired: an IN of 100 bytes (a data underrun), an OUT that went, and one that was not sent in time.
    uint32_t length = 0;

    td[0] = (td[0] & 0x0FFFFFFF) | 0u << 28;
    td[4] = 9u << 12 | 100u;
    EXPECT_TRUE(iso_ohci_retired(td));
    EXPECT_TRUE(iso_ohci_result(td, true, 192, &length));
    EXPECT_EQ(length, 100u);

    td[4] = 0;
    EXPECT_TRUE(iso_ohci_result(td, false, 192, &length));
    EXPECT_EQ(length, 192u);

    td[0] = 8u << 28;  // Data overrun: its frame had passed.
    td[4] = 0xE000u;
    EXPECT_TRUE(iso_ohci_retired(td));
    EXPECT_FALSE(iso_ohci_result(td, false, 192, &length));
    EXPECT_EQ(length, 0u);
}

TEST(UsbIso, Uhci)
{
    uint32_t status = iso_uhci_status();

    EXPECT_TRUE(status & 1u << 25);   // IOS.
    EXPECT_TRUE(status & 1u << 23);   // Active.
    EXPECT_FALSE(status & 3u << 27);  // No retries.
    EXPECT_EQ(iso_uhci_token(5, 1, false, 192), 191u << 21 | 1u << 15 | 5u << 8 | 0xE1u);
    EXPECT_EQ(iso_uhci_token(5, 2, true, 0), 0x7FFu << 21 | 2u << 15 | 5u << 8 | 0x69u);

    uint32_t length = 0;

    EXPECT_TRUE(iso_uhci_result(99, &length));
    EXPECT_EQ(length, 100u);
    EXPECT_TRUE(iso_uhci_result(0x7FF, &length));
    EXPECT_EQ(length, 0u);
    EXPECT_FALSE(iso_uhci_result(1u << 18 | 10, &length));  // A CRC error or a timeout.
}