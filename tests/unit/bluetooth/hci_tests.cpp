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
 * @file hci_tests.cpp
 * @brief Unit tests for Bluetooth's HCI (drivers/bluetooth/hci.c): commands, packets put together from pieces,
 * command results, inquiry results, LE advertising reports, extended inquiry responses and remote names.
 *
 * The addresses and names are made up.
 */

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "hci.h"

namespace
{
struct Packets
{
    std::vector<std::vector<uint8_t>> got;

    static void add(void *context, uint8_t, const uint8_t *packet, size_t length)
    { static_cast<Packets *>(context)->got.emplace_back(packet, packet + length); }
};
}  // namespace

TEST(Hci, Command)
{
    uint8_t out[16];

    ASSERT_EQ(hci_command(out, HCI_RESET, nullptr, 0), 3u);
    EXPECT_EQ(out[0], 0x03);
    EXPECT_EQ(out[1], 0x0C);
    EXPECT_EQ(out[2], 0x00);

    const uint8_t inquiry[] = {0x33, 0x8B, 0x9E, 0x08, 0x00};

    ASSERT_EQ(hci_command(out, HCI_INQUIRY, inquiry, sizeof(inquiry)), 8u);
    EXPECT_EQ(out[0], 0x01);
    EXPECT_EQ(out[1], 0x04);
    EXPECT_EQ(out[2], 5);
    EXPECT_EQ(out[3], 0x33);
    EXPECT_EQ(out[7], 0x00);

    EXPECT_EQ(HCI_LE_SET_SCAN_ENABLE, 0x200C);
    EXPECT_EQ(HCI_READ_BD_ADDR, 0x1009);
}

TEST(Hci, EventMask)
{
    // Every event but the reserved ones, up to LE Meta (bit 61).
    EXPECT_EQ(hci_event_mask(), 0x3DBFF807FFFB9FFFULL);
}

TEST(Hci, ReassemblesEventsInPieces)
{
    hci_reassembly r;
    Packets        p;

    hci_reassembly_init(&r, HCI_EVENT_PACKET);

    // A Command Complete of Read BD_ADDR (12 bytes) and a Command Status, as 16-byte interrupt transfers give them.
    const uint8_t stream[] = {0x0E, 0x0A, 0x01, 0x09, 0x10, 0x00, 0x11, 0x22, 0x33,
                              0x44, 0x55, 0x66, 0x0F, 0x04, 0x00, 0x01, 0x01, 0x04};

    hci_reassemble(&r, stream, 16, Packets::add, &p);
    ASSERT_EQ(p.got.size(), 1u);
    EXPECT_EQ(p.got[0].size(), 12u);
    hci_reassemble(&r, stream + 16, 2, Packets::add, &p);
    ASSERT_EQ(p.got.size(), 2u);
    EXPECT_EQ(p.got[1], std::vector<uint8_t>(stream + 12, stream + 18));

    // One byte at a time, and an event without parameters.
    const uint8_t empty[] = {0x10, 0x00};

    for(uint8_t b : empty) hci_reassemble(&r, &b, 1, Packets::add, &p);

    ASSERT_EQ(p.got.size(), 3u);
    EXPECT_EQ(p.got[2].size(), 2u);
}

TEST(Hci, ReassemblesAclAndDropsWhatIsTooLong)
{
    hci_reassembly r;
    Packets        p;

    hci_reassembly_init(&r, HCI_ACL_PACKET);

    std::vector<uint8_t> big = {0x01, 0x20, 0x00, 0x08};  // 2048 bytes: more than kept.

    big.resize(4 + 2048, 0xAA);

    const uint8_t small[] = {0x01, 0x20, 0x02, 0x00, 0x12, 0x34};

    big.insert(big.end(), small, small + sizeof(small));

    for(size_t at = 0; at < big.size(); at += 64)
        hci_reassemble(&r, big.data() + at, std::min<size_t>(64, big.size() - at), Packets::add, &p);

    EXPECT_EQ(r.dropped, 1u);
    ASSERT_EQ(p.got.size(), 1u);
    EXPECT_EQ(p.got[0], std::vector<uint8_t>(small, small + sizeof(small)));
}

TEST(Hci, CommandResults)
{
    const uint8_t  complete[] = {0x0E, 0x0A, 0x01, 0x09, 0x10, 0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
    uint16_t       opcode;
    uint8_t        status;
    const uint8_t *parameters;
    size_t         length;

    ASSERT_TRUE(hci_command_result(complete, sizeof(complete), &opcode, &status, &parameters, &length));
    EXPECT_EQ(opcode, HCI_READ_BD_ADDR);
    EXPECT_EQ(status, 0);
    ASSERT_EQ(length, 6u);
    EXPECT_EQ(parameters[0], 0x11);

    const uint8_t command_status[] = {0x0F, 0x04, 0x0C, 0x01, 0x19, 0x04};

    ASSERT_TRUE(hci_command_result(command_status, sizeof(command_status), &opcode, &status, &parameters, &length));
    EXPECT_EQ(opcode, HCI_REMOTE_NAME_REQUEST);
    EXPECT_EQ(status, 0x0C);
    EXPECT_EQ(length, 0u);

    const uint8_t other[] = {0x01, 0x01, 0x00};

    EXPECT_FALSE(hci_command_result(other, sizeof(other), &opcode, &status, &parameters, &length));
    EXPECT_FALSE(hci_command_result(complete, 8, &opcode, &status, &parameters, &length));  // Cut short.
}

TEST(Hci, InquiryResults)
{
    // Inquiry Result: two reserved bytes after the page scan repetition mode.
    const uint8_t plain[] = {0x02, 0x0F, 0x01, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06,
                             0x01, 0x00, 0x00, 0x0C, 0x02, 0x5A, 0x34, 0x12};
    bt_heard      h[4];

    ASSERT_EQ(hci_inquiry_results(plain, sizeof(plain), h, 4), 1);
    EXPECT_EQ(h[0].address[0], 0x01);
    EXPECT_EQ(h[0].address[5], 0x06);
    EXPECT_EQ(h[0].address_type, BT_ADDRESS_BREDR);
    EXPECT_EQ(h[0].device_class, 0x5A020Cu);
    EXPECT_EQ(h[0].clock_offset, 0x1234);
    EXPECT_EQ(h[0].page_scan_repetition_mode, 1);
    EXPECT_FALSE(h[0].flags & BT_HEARD_RSSI);

    // With RSSI: one reserved byte, the RSSI at the end; two devices.
    const uint8_t rssi[] = {0x22, 0x1D, 0x02, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x01, 0x00,
                            0x04, 0x05, 0x24, 0x00, 0x00, 0xC4, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E,
                            0x0F, 0x02, 0x00, 0x40, 0x25, 0x00, 0x11, 0x80, 0xB0};

    ASSERT_EQ(hci_inquiry_results(rssi, sizeof(rssi), h, 4), 2);
    EXPECT_EQ(h[0].device_class, 0x240504u);
    EXPECT_EQ(h[0].rssi, -60);
    EXPECT_TRUE(h[0].flags & BT_HEARD_RSSI);
    EXPECT_EQ(h[1].address[0], 0x0A);
    EXPECT_EQ(h[1].device_class, 0x002540u);
    EXPECT_EQ(h[1].clock_offset, 0x8011);
    EXPECT_EQ(h[1].rssi, -80);
    EXPECT_EQ(hci_inquiry_results(rssi, sizeof(rssi), h, 1), 1);  // At most max.

    // Extended: the name in its response, padded with zeros.
    std::vector<uint8_t> eir    = {0x2F, 0xFF, 0x01, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06,
                                   0x02, 0x00, 0x0C, 0x02, 0x5A, 0x00, 0x00, 0xBA};
    const uint8_t        data[] = {0x02, 0x0A, 0x00,  // TX power.
                                   0x0C, 0x09, 'E',  'x', 'a', 'm', 'p', 'l', 'e', ' ', 'P', 'C'};

    eir.insert(eir.end(), data, data + sizeof(data));
    eir.resize(2 + 255, 0);
    ASSERT_EQ(hci_inquiry_results(eir.data(), eir.size(), h, 4), 1);
    EXPECT_STREQ(h[0].name, "Example PC");
    EXPECT_TRUE(h[0].flags & BT_HEARD_NAME_COMPLETE);
    EXPECT_EQ(h[0].rssi, -70);
    EXPECT_EQ(h[0].device_class, 0x5A020Cu);

    EXPECT_EQ(hci_inquiry_results(eir.data(), 100, h, 4), 0);  // Cut short.
}

TEST(Hci, AdvertisingReports)
{
    // ADV_IND from a random address: flags, a shortened name, an appearance (keyboard); RSSI -55.
    const uint8_t report[] = {0x3E, 0x1C, 0x02, 0x01, 0x00, 0x01, 0x11, 0x12, 0x13, 0x14, 0x15, 0xC6, 0x10, 0x02, 0x01,
                              0x06, 0x05, 0x08, 'K',  'e',  'y',  'b',  0x03, 0x19, 0xC1, 0x03, 0x00, 0x00, 0x00, 0xC9};
    bt_heard      h[4];

    ASSERT_EQ(hci_advertising_reports(report, sizeof(report), h, 4), 1);
    EXPECT_EQ(h[0].address_type, BT_ADDRESS_LE_RANDOM);
    EXPECT_EQ(h[0].address[5], 0xC6);
    EXPECT_TRUE(h[0].flags & BT_HEARD_CONNECTABLE);
    EXPECT_TRUE(h[0].flags & BT_HEARD_NAME);
    EXPECT_FALSE(h[0].flags & BT_HEARD_NAME_COMPLETE);
    EXPECT_STREQ(h[0].name, "Keyb");
    EXPECT_EQ(h[0].appearance, 0x03C1);
    EXPECT_EQ(h[0].rssi, -55);

    // A scan response from a public address, its complete name, and no RSSI (127).
    const uint8_t response[] = {0x3E, 0x13, 0x02, 0x01, 0x04, 0x00, 0x21, 0x22, 0x23, 0x24, 0x25,
                                0x26, 0x07, 0x06, 0x09, 'M',  'o',  'u',  's',  'e',  0x7F};

    ASSERT_EQ(hci_advertising_reports(response, sizeof(response), h, 4), 1);
    EXPECT_EQ(h[0].address_type, BT_ADDRESS_LE_PUBLIC);
    EXPECT_FALSE(h[0].flags & BT_HEARD_CONNECTABLE);
    EXPECT_FALSE(h[0].flags & BT_HEARD_RSSI);
    EXPECT_STREQ(h[0].name, "Mouse");

    // A report whose data runs past the event is not taken.
    EXPECT_EQ(hci_advertising_reports(response, sizeof(response) - 3, h, 4), 0);

    const uint8_t not_a_report[] = {0x3E, 0x02, 0x01, 0x00};

    EXPECT_EQ(hci_advertising_reports(not_a_report, sizeof(not_a_report), h, 4), 0);
}

TEST(Hci, RemoteName)
{
    std::vector<uint8_t> event = {0x07, 0xFF, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
    const std::string    name  = "Example Phone";

    event.insert(event.end(), name.begin(), name.end());
    event.resize(2 + 255, 0);

    uint8_t status, address[6];
    char    got[BT_NAME_MAX + 1];

    ASSERT_TRUE(hci_remote_name(event.data(), event.size(), &status, address, got));
    EXPECT_EQ(status, 0);
    EXPECT_EQ(address[5], 0x06);
    EXPECT_STREQ(got, "Example Phone");

    const uint8_t failed[] = {0x07, 0x07, 0x04, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06};

    ASSERT_TRUE(hci_remote_name(failed, sizeof(failed), &status, address, got));
    EXPECT_EQ(status, 0x04);  // Page Timeout.
    EXPECT_STREQ(got, "");
}

TEST(Hci, Names)
{
    char out[BT_NAME_MAX + 1];

    // UTF-8 kept; a stray continuation byte, a cut sequence and a control character become '?'.
    const uint8_t mixed[] = {'C', 0xC3, 0xA1, 'm', 0x80, 0x01, 'x', 0xE2, 0x82};

    EXPECT_EQ(bt_copy_name(out, mixed, sizeof(mixed)), 9u);
    EXPECT_STREQ(out, "C\xC3\xA1m??x??");

    // Cut at a character's boundary: 63 bytes, then a 2-byte character that does not fit.
    std::vector<uint8_t> longer(63, 'a');

    longer.push_back(0xC3);
    longer.push_back(0xA9);
    EXPECT_EQ(bt_copy_name(out, longer.data(), longer.size()), 63u);

    // A NUL ends it.
    const uint8_t nul[] = {'a', 'b', 0, 'c'};

    EXPECT_EQ(bt_copy_name(out, nul, sizeof(nul)), 2u);
}