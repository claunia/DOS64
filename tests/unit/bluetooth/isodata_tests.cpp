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
 * @file isodata_tests.cpp
 * @brief Unit tests for the kernel's ISO data of LE's isochronous channels, from drivers/bluetooth/isodata.c: packets
 * built byte for byte as the Core Specification lays them out, cut to the controller's length and put together again,
 * malformed ones refused, and the return parameters of LE Read Buffer Size [v2] and LE Set CIG Parameters (D386).
 */

#include <gtest/gtest.h>
#include <cstring>
#include <vector>

#include "isodata.h"

TEST(isodata, BuildsACompleteSdu)
{
    const uint8_t sdu[5] = {1, 2, 3, 4, 5};
    uint8_t       packet[64];
    size_t        size;

    // Handle 060h, PB 10b (complete), TS 0; load of 9 bytes: sequence 0102h, SDU length 5.
    EXPECT_EQ(iso_fragment(packet, &size, 0x060, 0x0102, sdu, 5, 0, 251), 5u);
    ASSERT_EQ(size, 13u);

    const uint8_t expected[13] = {0x60, 0x20, 0x09, 0x00, 0x02, 0x01, 0x05, 0x00, 1, 2, 3, 4, 5};

    EXPECT_EQ(memcmp(packet, expected, 13), 0);
}

TEST(isodata, CutsAnSduToTheControllersLength)
{
    std::vector<uint8_t> sdu(300);

    for(size_t i = 0; i < sdu.size(); i++) sdu[i] = (uint8_t)i;

    iso_reassembly r       = {};
    size_t         offset  = 0, size;
    int            packets = 0;
    bool           ended   = false;
    uint8_t        packet[ISO_HEADER + 120];

    while(offset < sdu.size())
    {
        size_t take = iso_fragment(packet, &size, 0x0EF, 7, sdu.data(), sdu.size(), offset, 120);

        ASSERT_GT(take, 0u);
        ASSERT_LE(size, ISO_HEADER + 120u);

        iso_packet p;

        ASSERT_TRUE(iso_parse(packet, size, &p));
        EXPECT_EQ(p.handle, 0x0EF);
        EXPECT_EQ(p.boundary, offset == 0 ? ISO_PB_FIRST : offset + take >= sdu.size() ? ISO_PB_LAST : ISO_PB_CONTINUE);
        EXPECT_FALSE(ended);
        ended = iso_reassemble(&r, &p);
        offset += take;
        packets++;
    }

    // 116 bytes in the first, after the SDU's header, then 120 and 64.
    EXPECT_EQ(packets, 3);
    ASSERT_TRUE(ended);
    EXPECT_EQ(r.sequence, 7);
    EXPECT_EQ(r.status, ISO_STATUS_VALID);
    ASSERT_EQ(r.length, sdu.size());
    EXPECT_EQ(memcmp(r.sdu, sdu.data(), sdu.size()), 0);
}

TEST(isodata, ParsesTheControllersPackets)
{
    // From the controller: a time stamp, sequence 3, 4 bytes, possibly invalid.
    const uint8_t stamped[16] = {0x61, 0x60, 0x0C, 0x00, 0x10, 0x20, 0x30, 0x40, 0x03, 0x00, 0x04, 0x40, 9, 8, 7, 6};
    iso_packet    p;

    ASSERT_TRUE(iso_parse(stamped, sizeof(stamped), &p));
    EXPECT_EQ(p.handle, 0x061);
    EXPECT_EQ(p.boundary, ISO_PB_COMPLETE);
    EXPECT_TRUE(p.has_timestamp);
    EXPECT_EQ(p.timestamp, 0x40302010u);
    EXPECT_EQ(p.sequence, 3);
    EXPECT_EQ(p.sdu_length, 4);
    EXPECT_EQ(p.status, ISO_STATUS_INVALID);
    ASSERT_EQ(p.length, 4u);
    EXPECT_EQ(p.data[0], 9);

    // A lost SDU: its length 0, status 10b.
    const uint8_t lost[8] = {0x61, 0x20, 0x04, 0x00, 0x05, 0x00, 0x00, 0x80};

    ASSERT_TRUE(iso_parse(lost, sizeof(lost), &p));
    EXPECT_EQ(p.status, ISO_STATUS_LOST);
    EXPECT_EQ(p.length, 0u);

    iso_reassembly r = {};

    EXPECT_TRUE(iso_reassemble(&r, &p));
    EXPECT_EQ(r.status, ISO_STATUS_LOST);
}

TEST(isodata, RefusesMalformedPackets)
{
    iso_packet p;
    uint8_t    packet[13] = {0x60, 0x20, 0x09, 0x00, 0x02, 0x01, 0x05, 0x00, 1, 2, 3, 4, 5};

    ASSERT_TRUE(iso_parse(packet, sizeof(packet), &p));

    // Cut short, or longer than its header says.
    for(size_t n = 0; n < sizeof(packet); n++) EXPECT_FALSE(iso_parse(packet, n, &p)) << n;

    // The flags' RFU bit; the load length's RFU bits; an SDU length that disagrees.
    packet[1] |= 0x80;
    EXPECT_FALSE(iso_parse(packet, sizeof(packet), &p));
    packet[1] &= 0x7F;
    packet[3] |= 0x40;
    EXPECT_FALSE(iso_parse(packet, sizeof(packet), &p));
    packet[3] &= 0x3F;
    packet[6] = 6;
    EXPECT_FALSE(iso_parse(packet, sizeof(packet), &p));
    packet[6] = 5;

    // A continuation with a time stamp.
    const uint8_t continued[9] = {0x60, 0x50, 0x05, 0x00, 1, 2, 3, 4, 5};

    EXPECT_FALSE(iso_parse(continued, sizeof(continued), &p));
}

TEST(isodata, DropsAnSduThatDoesNotAddUp)
{
    iso_reassembly r = {};
    iso_packet     p;
    uint8_t        first[12] = {0x60, 0x00, 0x08, 0x00, 0x01, 0x00, 0x06, 0x00, 1, 2, 3, 4};
    uint8_t        last[7]   = {0x60, 0x30, 0x03, 0x00, 5, 6, 7};

    // Six bytes announced, seven come: given as lost.
    ASSERT_TRUE(iso_parse(first, sizeof(first), &p));
    EXPECT_FALSE(iso_reassemble(&r, &p));
    ASSERT_TRUE(iso_parse(last, sizeof(last), &p));
    EXPECT_TRUE(iso_reassemble(&r, &p));
    EXPECT_EQ(r.status, ISO_STATUS_LOST);
    EXPECT_EQ(r.length, 0u);

    // A continuation with no first packet before it is dropped.
    EXPECT_FALSE(iso_reassemble(&r, &p));
}

TEST(isodata, ReadsTheBufferSizes)
{
    // LE Read Buffer Size v2: LE ACL 251 bytes, 6 packets; ISO 310 bytes, 4 packets.
    const uint8_t v2[6] = {0xFB, 0x00, 0x06, 0x36, 0x01, 0x04};
    uint16_t      le_mtu, iso_mtu;
    uint8_t       le_packets, iso_packets;

    ASSERT_TRUE(iso_buffer_size(v2, 6, &le_mtu, &le_packets, &iso_mtu, &iso_packets));
    EXPECT_EQ(le_mtu, 251);
    EXPECT_EQ(le_packets, 6);
    EXPECT_EQ(iso_mtu, 310);
    EXPECT_EQ(iso_packets, 4);

    // Version 1's: no ISO.
    ASSERT_TRUE(iso_buffer_size(v2, 3, &le_mtu, &le_packets, &iso_mtu, &iso_packets));
    EXPECT_EQ(iso_packets, 0);
    EXPECT_FALSE(iso_buffer_size(v2, 2, &le_mtu, &le_packets, &iso_mtu, &iso_packets));
}

TEST(isodata, ReadsTheCigsHandles)
{
    const uint8_t reply[6] = {0x01, 0x02, 0x60, 0x00, 0x61, 0x00};
    uint8_t       cig;
    uint16_t      handles[8];

    EXPECT_EQ(iso_cig_handles(reply, 6, &cig, handles, 8), 2);
    EXPECT_EQ(cig, 1);
    EXPECT_EQ(handles[0], 0x060);
    EXPECT_EQ(handles[1], 0x061);
    EXPECT_EQ(iso_cig_handles(reply, 5, &cig, handles, 8), -1);
    EXPECT_EQ(iso_cig_handles(reply, 6, &cig, handles, 1), 1);
}