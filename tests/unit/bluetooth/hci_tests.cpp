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

TEST(Hci, ConnectionCommands)
{
    const uint8_t address[6] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
    uint8_t       out[32];

    ASSERT_EQ(hci_create_connection(out, address, 1, 0x8123, true), 13u);
    EXPECT_EQ(out[0], 0x01);
    EXPECT_EQ(out[5], 0x06);
    EXPECT_EQ(out[6], 0x18);
    EXPECT_EQ(out[7], 0xCC);
    EXPECT_EQ(out[8], 1);
    EXPECT_EQ(out[9], 0);
    EXPECT_EQ(out[10], 0x23);
    EXPECT_EQ(out[11], 0x81);
    EXPECT_EQ(out[12], 1);

    ASSERT_EQ(hci_disconnect(out, 0x0042, HCI_ERROR_REMOTE_USER), 3u);
    EXPECT_EQ(out[0], 0x42);
    EXPECT_EQ(out[1], 0x00);
    EXPECT_EQ(out[2], 0x13);

    hci_le_parameters p = hci_le_default_parameters();

    EXPECT_TRUE(hci_le_parameters_valid(&p));
    ASSERT_EQ(hci_le_create_connection(out, address, BT_ADDRESS_LE_RANDOM, &p), 25u);
    EXPECT_EQ(out[0], 0x60);
    EXPECT_EQ(out[2], 0x30);
    EXPECT_EQ(out[4], 0);
    EXPECT_EQ(out[5], 1);
    EXPECT_EQ(out[6], 0x01);
    EXPECT_EQ(out[11], 0x06);
    EXPECT_EQ(out[12], 0);
    EXPECT_EQ(out[13], 0x18);
    EXPECT_EQ(out[15], 0x28);
    EXPECT_EQ(out[17], 0);
    EXPECT_EQ(out[19], 0x2A);
    EXPECT_EQ(out[21], 0);
    EXPECT_EQ(out[23], 0);

    ASSERT_EQ(hci_le_extended_create_connection(out, address, BT_ADDRESS_LE_PUBLIC, &p), 26u);
    EXPECT_EQ(out[0], 0);
    EXPECT_EQ(out[1], 0);
    EXPECT_EQ(out[2], 0);
    EXPECT_EQ(out[3], 0x01);
    EXPECT_EQ(out[9], 1);
    EXPECT_EQ(out[10], 0x60);
    EXPECT_EQ(out[12], 0x30);
    EXPECT_EQ(out[14], 0x18);
    EXPECT_EQ(out[20], 0x2A);

    ASSERT_EQ(hci_le_connection_update(out, 0x0040, &p), 14u);
    EXPECT_EQ(out[0], 0x40);
    EXPECT_EQ(out[2], 0x18);
    EXPECT_EQ(out[4], 0x28);
    EXPECT_EQ(out[8], 0x2A);

    EXPECT_EQ(HCI_LE_CREATE_CONNECTION, 0x200D);
    EXPECT_EQ(HCI_LE_EXTENDED_CREATE_CONNECTION, 0x2043);
    EXPECT_EQ(HCI_CREATE_CONNECTION, 0x0405);
    EXPECT_EQ(HCI_WRITE_PAGE_TIMEOUT, 0x0C18);
}

TEST(Hci, LeParametersChecked)
{
    hci_le_parameters p = {6, 3200, 0, 3200};

    EXPECT_TRUE(hci_le_parameters_valid(&p));
    p = {5, 10, 0, 100};
    EXPECT_FALSE(hci_le_parameters_valid(&p));
    p = {20, 10, 0, 100};
    EXPECT_FALSE(hci_le_parameters_valid(&p));
    p = {6, 10, 500, 3200};
    EXPECT_FALSE(hci_le_parameters_valid(&p));
    p = {6, 10, 0, 9};
    EXPECT_FALSE(hci_le_parameters_valid(&p));
    // 400 ms of interval, latency 4: the timeout must pass (1 + 4) * 400 * 2 = 4 s.
    p = {320, 320, 4, 400};
    EXPECT_FALSE(hci_le_parameters_valid(&p));
    p = {320, 320, 4, 401};
    EXPECT_TRUE(hci_le_parameters_valid(&p));
}

TEST(Hci, AclPackets)
{
    const uint8_t data[] = {1, 2, 3};
    uint8_t       out[16];

    ASSERT_EQ(hci_acl(out, 0x0ABC, HCI_ACL_START, data, 3), 7u);
    EXPECT_EQ(out[0], 0xBC);
    EXPECT_EQ(out[1], 0x2A);
    EXPECT_EQ(out[2], 3);
    EXPECT_EQ(out[3], 0);
    EXPECT_EQ(out[6], 3);

    uint16_t       handle;
    uint8_t        boundary;
    const uint8_t *payload;
    size_t         length;

    ASSERT_TRUE(hci_acl_parse(out, 7, &handle, &boundary, &payload, &length));
    EXPECT_EQ(handle, 0x0ABC);
    EXPECT_EQ(boundary, HCI_ACL_START);
    EXPECT_EQ(length, 3u);
    EXPECT_EQ(payload, out + 4);
    EXPECT_FALSE(hci_acl_parse(out, 6, &handle, &boundary, &payload, &length));

    hci_acl(out, 0x0001, HCI_ACL_CONTINUATION, data, 1);
    ASSERT_TRUE(hci_acl_parse(out, 5, &handle, &boundary, &payload, &length));
    EXPECT_EQ(boundary, HCI_ACL_CONTINUATION);
}

TEST(Hci, ConnectionComplete)
{
    // Success, handle 0x0B, an address, ACL, not encrypted.
    const uint8_t  event[] = {0x03, 11, 0x00, 0x0B, 0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x01, 0x00};
    hci_connection c;

    ASSERT_TRUE(hci_connection_complete(event, sizeof(event), &c));
    EXPECT_EQ(c.status, 0);
    EXPECT_EQ(c.handle, 0x0B);
    EXPECT_EQ(c.address[0], 0x11);
    EXPECT_EQ(c.address[5], 0x66);
    EXPECT_EQ(c.address_type, BT_ADDRESS_BREDR);
    EXPECT_EQ(c.link_type, HCI_LINK_ACL);
    EXPECT_FALSE(c.le);
    EXPECT_FALSE(hci_connection_complete(event, sizeof(event) - 1, &c));

    // Page timeout.
    const uint8_t failed[] = {0x03, 11, 0x04, 0x00, 0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x01, 0x00};

    ASSERT_TRUE(hci_connection_complete(failed, sizeof(failed), &c));
    EXPECT_EQ(c.status, HCI_ERROR_PAGE_TIMEOUT);

    // LE: central, a random address, 45 ms (36 units), latency 0, 420 ms.
    const uint8_t le[] = {0x3E, 19,   0x01, 0x00, 0x40, 0x00, 0x00, 0x01, 0xA1, 0xA2, 0xA3,
                          0xA4, 0xA5, 0xC6, 0x24, 0x00, 0x00, 0x00, 0x2A, 0x00, 0x00};

    ASSERT_TRUE(hci_connection_complete(le, sizeof(le), &c));
    EXPECT_TRUE(c.le);
    EXPECT_EQ(c.handle, 0x40);
    EXPECT_EQ(c.role, HCI_ROLE_CENTRAL);
    EXPECT_EQ(c.address_type, BT_ADDRESS_LE_RANDOM);
    EXPECT_EQ(c.address[5], 0xC6);
    EXPECT_EQ(c.parameters.interval_max, 36);
    EXPECT_EQ(c.parameters.timeout, 42);

    // The enhanced one: a public address, two private addresses, 7.5 ms, latency 2, 1 s.
    const uint8_t enhanced[] = {0x3E, 31, 0x0A, 0x00, 0x41, 0x00, 0x00, 0x00, 1,    2,    3,
                                4,    5,  6,    0,    0,    0,    0,    0,    0,    0,    0,
                                0,    0,  0,    0,    0x06, 0x00, 0x02, 0x00, 0x64, 0x00, 0x00};

    ASSERT_TRUE(hci_connection_complete(enhanced, sizeof(enhanced), &c));
    EXPECT_EQ(c.handle, 0x41);
    EXPECT_EQ(c.address_type, BT_ADDRESS_LE_PUBLIC);
    EXPECT_EQ(c.address[0], 1);
    EXPECT_EQ(c.parameters.interval_min, 6);
    EXPECT_EQ(c.parameters.latency, 2);
    EXPECT_EQ(c.parameters.timeout, 100);

    // An advertising report is no connection.
    const uint8_t report[] = {0x3E, 3, 0x02, 0x00, 0x00};

    EXPECT_FALSE(hci_connection_complete(report, sizeof(report), &c));
}

TEST(Hci, ConnectionEvents)
{
    uint8_t  status, reason, role, link_type, address[6];
    uint16_t handle;
    uint32_t device_class;

    const uint8_t disconnected[] = {0x05, 4, 0x00, 0x0B, 0x00, 0x13};

    ASSERT_TRUE(hci_disconnection_complete(disconnected, sizeof(disconnected), &status, &handle, &reason));
    EXPECT_EQ(handle, 0x0B);
    EXPECT_EQ(reason, HCI_ERROR_REMOTE_USER);

    const uint8_t request[] = {0x04, 10, 1, 2, 3, 4, 5, 6, 0x40, 0x25, 0x00, 0x01};

    ASSERT_TRUE(hci_connection_request(request, sizeof(request), address, &device_class, &link_type));
    EXPECT_EQ(address[0], 1);
    EXPECT_EQ(device_class, 0x002540u);
    EXPECT_EQ(link_type, HCI_LINK_ACL);

    const uint8_t changed[] = {0x12, 8, 0x00, 1, 2, 3, 4, 5, 6, 0x01};

    ASSERT_TRUE(hci_role_change(changed, sizeof(changed), &status, address, &role));
    EXPECT_EQ(role, HCI_ROLE_PERIPHERAL);

    // Two handles, each with its count.
    const uint8_t completed[] = {0x13, 9, 2, 0x0B, 0x00, 0x03, 0x00, 0x40, 0x20, 0x01, 0x00};
    uint16_t      handles[4], counts[4];

    ASSERT_EQ(hci_completed_packets(completed, sizeof(completed), handles, counts, 4), 2);
    EXPECT_EQ(handles[0], 0x0B);
    EXPECT_EQ(counts[0], 3);
    EXPECT_EQ(handles[1], 0x40);  // The flags' bits are not the handle's.
    EXPECT_EQ(counts[1], 1);
    EXPECT_EQ(hci_completed_packets(completed, sizeof(completed), handles, counts, 1), 1);

    hci_le_parameters p;
    const uint8_t     update[] = {0x3E, 10, 0x03, 0x00, 0x40, 0x00, 0x0C, 0x00, 0x01, 0x00, 0xC8, 0x00};

    ASSERT_TRUE(hci_le_connection_update_complete(update, sizeof(update), &status, &handle, &p));
    EXPECT_EQ(handle, 0x40);
    EXPECT_EQ(p.interval_max, 12);
    EXPECT_EQ(p.latency, 1);
    EXPECT_EQ(p.timeout, 200);

    const uint8_t asked[] = {0x3E, 11, 0x06, 0x40, 0x00, 0x08, 0x00, 0x10, 0x00, 0x00, 0x00, 0x90, 0x01};

    ASSERT_TRUE(hci_le_parameter_request(asked, sizeof(asked), &handle, &p));
    EXPECT_EQ(p.interval_min, 8);
    EXPECT_EQ(p.interval_max, 16);
    EXPECT_EQ(p.timeout, 400);
}

TEST(Hci, BufferSizes)
{
    // 310 bytes, 64 of SCO, 10 ACL packets, 8 SCO.
    const uint8_t bredr[] = {0x36, 0x01, 0x40, 0x0A, 0x00, 0x08, 0x00};
    uint16_t      length, packets;

    ASSERT_TRUE(hci_buffer_size(bredr, sizeof(bredr), &length, &packets));
    EXPECT_EQ(length, 310);
    EXPECT_EQ(packets, 10);
    EXPECT_FALSE(hci_buffer_size(bredr, 6, &length, &packets));

    const uint8_t le[] = {0x1B, 0x00, 0x05};

    ASSERT_TRUE(hci_le_buffer_size(le, sizeof(le), &length, &packets));
    EXPECT_EQ(length, 27);
    EXPECT_EQ(packets, 5);

    // Shared with BR/EDR's.
    const uint8_t shared[] = {0x00, 0x00, 0x00};

    ASSERT_TRUE(hci_le_buffer_size(shared, sizeof(shared), &length, &packets));
    EXPECT_EQ(length, 0);
    EXPECT_EQ(packets, 0);
}