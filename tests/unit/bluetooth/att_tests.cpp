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
 * @file att_tests.cpp
 * @brief Unit tests for ATT's PDUs (drivers/bluetooth/att.c): each one's bytes as volume 3, part F, section 3.4 of
 * the Core Specification lays them out, the MTU kept, and malformed PDUs refused.
 */

#include <gtest/gtest.h>

#include <vector>

#include "att.h"

namespace
{
using bytes = std::vector<uint8_t>;

bytes pdu(const uint8_t *out, size_t n) { return bytes(out, out + n); }

/// A vendor's 128-bit UUID, little-endian.
const att_uuid vendor = {
    {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10}
};
}  // namespace

TEST(BluetoothAtt, Uuids)
{
    att_uuid u = att_uuid16(0x2A4D);
    uint16_t v;

    // 00002A4D-0000-1000-8000-00805F9B34FB, little-endian.
    const uint8_t expect[16] = {0xFB, 0x34, 0x9B, 0x5F, 0x80, 0x00, 0x00, 0x80,
                                0x00, 0x10, 0x00, 0x00, 0x4D, 0x2A, 0x00, 0x00};
    EXPECT_EQ(bytes(u.bytes, u.bytes + 16), bytes(expect, expect + 16));
    EXPECT_TRUE(att_uuid_is(&u, 0x2A4D));
    EXPECT_FALSE(att_uuid_short(&vendor, &v));
    EXPECT_FALSE(att_uuid_is(&vendor, 0x0D0E));
    EXPECT_TRUE(att_uuid_equal(&vendor, &vendor));
    EXPECT_FALSE(att_uuid_equal(&u, &vendor));
}

TEST(BluetoothAtt, Requests)
{
    uint8_t out[ATT_MTU_MAX];
    att_pdu p;

    EXPECT_EQ(pdu(out, att_exchange_mtu(out, ATT_EXCHANGE_MTU_REQ, 517)), (bytes{0x02, 0x05, 0x02}));
    EXPECT_EQ(pdu(out, att_find_information_req(out, 0x0001, 0xFFFF)), (bytes{0x04, 0x01, 0x00, 0xFF, 0xFF}));

    const uint8_t hid[] = {0x12, 0x18};
    EXPECT_EQ(pdu(out, att_find_by_type_value_req(out, 23, 1, 0xFFFF, 0x2800, hid, 2)),
              (bytes{0x06, 0x01, 0x00, 0xFF, 0xFF, 0x00, 0x28, 0x12, 0x18}));
    EXPECT_EQ(att_find_by_type_value_req(out, 23, 1, 0xFFFF, 0x2800, out, 17), 0u);

    att_uuid characteristic = att_uuid16(0x2803);
    EXPECT_EQ(pdu(out, att_read_by_type_req(out, ATT_READ_BY_TYPE_REQ, 0x0010, 0x0020, &characteristic)),
              (bytes{0x08, 0x10, 0x00, 0x20, 0x00, 0x03, 0x28}));
    size_t n = att_read_by_type_req(out, ATT_READ_BY_GROUP_TYPE_REQ, 1, 0xFFFF, &vendor);
    ASSERT_EQ(n, 21u);
    EXPECT_EQ(out[0], 0x10);
    ASSERT_TRUE(att_parse(out, n, &p));
    EXPECT_TRUE(att_uuid_equal(&p.uuid, &vendor));

    EXPECT_EQ(pdu(out, att_read_req(out, 0x002A)), (bytes{0x0A, 0x2A, 0x00}));
    EXPECT_EQ(pdu(out, att_read_blob_req(out, 0x002A, 22)), (bytes{0x0C, 0x2A, 0x00, 0x16, 0x00}));

    const uint16_t handles[] = {0x0003, 0x0005};
    EXPECT_EQ(pdu(out, att_read_multiple_req(out, 23, handles, 2)), (bytes{0x0E, 0x03, 0x00, 0x05, 0x00}));
    EXPECT_EQ(att_read_multiple_req(out, 23, handles, 1), 0u);

    const uint8_t on[] = {0x01, 0x00};
    EXPECT_EQ(pdu(out, att_write(out, 23, ATT_WRITE_REQ, 0x0021, on, 2)), (bytes{0x12, 0x21, 0x00, 0x01, 0x00}));
    EXPECT_EQ(pdu(out, att_write(out, 23, ATT_WRITE_CMD, 0x0021, on, 1)), (bytes{0x52, 0x21, 0x00, 0x01}));

    // A value that does not fit the MTU is not cut: the write is refused.
    uint8_t value[30] = {};
    EXPECT_EQ(att_write(out, 23, ATT_WRITE_REQ, 1, value, 20), 23u);
    EXPECT_EQ(att_write(out, 23, ATT_WRITE_REQ, 1, value, 21), 0u);
    EXPECT_EQ(att_prepare_write(out, 23, ATT_PREPARE_WRITE_REQ, 1, 0, value, 18), 23u);
    EXPECT_EQ(att_prepare_write(out, 23, ATT_PREPARE_WRITE_REQ, 1, 0, value, 19), 0u);
    EXPECT_EQ(pdu(out, att_prepare_write(out, 23, ATT_PREPARE_WRITE_REQ, 0x0030, 0x0012, on, 2)),
              (bytes{0x16, 0x30, 0x00, 0x12, 0x00, 0x01, 0x00}));
    EXPECT_EQ(pdu(out, att_execute_write_req(out, ATT_EXECUTE_WRITE)), (bytes{0x18, 0x01}));
    EXPECT_EQ(pdu(out, att_opcode_only(out, ATT_HANDLE_VALUE_CFM)), (bytes{0x1E}));
}

TEST(BluetoothAtt, ResponsesParsed)
{
    att_pdu p;

    const uint8_t error[] = {0x01, 0x0A, 0x2A, 0x00, 0x05};
    ASSERT_TRUE(att_parse(error, sizeof(error), &p));
    EXPECT_EQ(p.request, ATT_READ_REQ);
    EXPECT_EQ(p.handle, 0x002A);
    EXPECT_EQ(p.error, ATT_ERROR_INSUFFICIENT_AUTHENTICATION);

    const uint8_t mtu[] = {0x03, 0xB9, 0x00};
    ASSERT_TRUE(att_parse(mtu, sizeof(mtu), &p));
    EXPECT_EQ(p.mtu, 185);

    // Find Information: two 16-bit entries, then one 128-bit entry.
    const uint8_t info16[] = {0x05, 0x01, 0x22, 0x00, 0x02, 0x29, 0x23, 0x00, 0x08, 0x29};
    ASSERT_TRUE(att_parse(info16, sizeof(info16), &p));
    size_t    cursor = 0;
    att_entry e;
    ASSERT_TRUE(att_next(&p, &cursor, &e));
    EXPECT_EQ(e.handle, 0x22);
    EXPECT_TRUE(att_uuid_is(&e.uuid, 0x2902));
    ASSERT_TRUE(att_next(&p, &cursor, &e));
    EXPECT_TRUE(att_uuid_is(&e.uuid, 0x2908));
    EXPECT_FALSE(att_next(&p, &cursor, &e));

    bytes info128 = {0x05, 0x02, 0x40, 0x00};
    info128.insert(info128.end(), vendor.bytes, vendor.bytes + 16);
    ASSERT_TRUE(att_parse(info128.data(), info128.size(), &p));
    cursor = 0;
    ASSERT_TRUE(att_next(&p, &cursor, &e));
    EXPECT_TRUE(att_uuid_equal(&e.uuid, &vendor));

    const uint8_t found[] = {0x07, 0x10, 0x00, 0x2F, 0x00};
    ASSERT_TRUE(att_parse(found, sizeof(found), &p));
    cursor = 0;
    ASSERT_TRUE(att_next(&p, &cursor, &e));
    EXPECT_EQ(e.handle, 0x10);
    EXPECT_EQ(e.end, 0x2F);

    // Read By Type: characteristic declarations of 7 bytes each.
    const uint8_t chars[] = {0x09, 0x07, 0x11, 0x00, 0x02, 0x12, 0x00, 0x4A,
                             0x2A, 0x13, 0x00, 0x12, 0x14, 0x00, 0x4D, 0x2A};
    ASSERT_TRUE(att_parse(chars, sizeof(chars), &p));
    cursor = 0;
    ASSERT_TRUE(att_next(&p, &cursor, &e));
    EXPECT_EQ(e.handle, 0x11);
    ASSERT_EQ(e.value_length, 5u);
    EXPECT_EQ(e.value[0], 0x02);
    ASSERT_TRUE(att_next(&p, &cursor, &e));
    EXPECT_EQ(e.handle, 0x13);
    EXPECT_EQ(e.value[3], 0x4D);
    EXPECT_FALSE(att_next(&p, &cursor, &e));

    const uint8_t groups[] = {0x11, 0x06, 0x01, 0x00, 0x07, 0x00, 0x00, 0x18, 0x10, 0x00, 0x2F, 0x00, 0x12, 0x18};
    ASSERT_TRUE(att_parse(groups, sizeof(groups), &p));
    cursor = 0;
    ASSERT_TRUE(att_next(&p, &cursor, &e));
    EXPECT_EQ(e.end, 7);
    ASSERT_TRUE(att_next(&p, &cursor, &e));
    EXPECT_EQ(e.handle, 0x10);
    EXPECT_EQ(e.end, 0x2F);
    EXPECT_EQ(e.value[0], 0x12);

    const uint8_t read[] = {0x0B, 0x11, 0x01, 0x00, 0x02};
    ASSERT_TRUE(att_parse(read, sizeof(read), &p));
    EXPECT_EQ(p.value_length, 4u);

    const uint8_t notification[] = {0x1B, 0x14, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00};
    ASSERT_TRUE(att_parse(notification, sizeof(notification), &p));
    EXPECT_EQ(p.handle, 0x14);
    EXPECT_EQ(p.value_length, 8u);
    EXPECT_EQ(p.value[2], 0x04);

    const uint8_t prepared[] = {0x17, 0x30, 0x00, 0x12, 0x00, 0xAA};
    ASSERT_TRUE(att_parse(prepared, sizeof(prepared), &p));
    EXPECT_EQ(p.offset, 0x12);
    EXPECT_EQ(p.value_length, 1u);

    const uint8_t alone[] = {0x13};
    ASSERT_TRUE(att_parse(alone, 1, &p));
    EXPECT_EQ(p.opcode, ATT_WRITE_RSP);
}

TEST(BluetoothAtt, Malformed)
{
    att_pdu p;

    const bytes bad[] = {
        {},
        {0x01, 0x0A, 0x2A, 0x00}, // Error Response too short.
        {0x03, 0x17}, // MTU cut.
        {0x05, 0x03, 0x01, 0x00, 0x00, 0x28}, // Unknown format.
        {0x05, 0x01, 0x01, 0x00, 0x00}, // An entry cut.
        {0x05, 0x01}, // No entries.
        {0x07, 0x01, 0x00, 0x02}, // Find By Type Value Response cut.
        {0x08, 0x01, 0x00, 0xFF, 0xFF, 0x00, 0x28, 0x00}, // A UUID of 3 bytes.
        {0x09, 0x01, 0x01}, // Entries shorter than a handle.
        {0x09, 0x07, 0x11, 0x00, 0x02, 0x12, 0x00, 0x4A, 0x2A, 0x00}, // Entries that do not divide the list.
        {0x11, 0x03, 0x01, 0x00, 0x07}, // Group entries shorter than two handles.
        {0x0E, 0x01, 0x00}, // Read Multiple of one handle.
        {0x12, 0x01}, // Write cut.
        {0x18, 0x02}, // Execute Write of unknown flags.
        {0x13, 0x00}, // Write Response with bytes after it.
        {0x1B, 0x01}, // Notification cut.
        {0xD2, 0x01, 0x00}, // Signed Write Command, not taken.
        {0x7F}, // Unknown.
    };

    for(const bytes &b : bad) EXPECT_FALSE(att_parse(b.data(), b.size(), &p)) << b.size();
}

TEST(BluetoothAtt, ServerPdus)
{
    uint8_t out[ATT_MTU_MAX];
    uint8_t value[600];

    for(size_t i = 0; i < sizeof(value); i++) value[i] = (uint8_t)i;

    EXPECT_EQ(pdu(out, att_error_rsp(out, ATT_READ_BY_TYPE_REQ, 0x0030, ATT_ERROR_ATTRIBUTE_NOT_FOUND)),
              (bytes{0x01, 0x08, 0x30, 0x00, 0x0A}));

    // A Read Response is cut to MTU - 1, a notification to MTU - 3.
    EXPECT_EQ(att_value(out, 23, ATT_READ_RSP, 0, value, 63), 23u);
    EXPECT_EQ(att_value(out, 23, ATT_READ_BLOB_RSP, 0, value + 22, 41), 23u);
    EXPECT_EQ(out[1], 22);
    EXPECT_EQ(att_value(out, 23, ATT_HANDLE_VALUE_NTF, 0x14, value, 30), 23u);
    EXPECT_EQ(pdu(out, att_value(out, 23, ATT_HANDLE_VALUE_IND, 0x14, value, 2)), (bytes{0x1D, 0x14, 0x00, 0, 1}));

    // Lists stop at the MTU.
    size_t    n     = att_list_start(out, ATT_FIND_INFORMATION_RSP, ATT_FORMAT_UUID16);
    att_entry e     = {};
    int       added = 0;

    for(uint16_t h = 1;; h++)
    {
        e.handle = h;
        e.uuid   = att_uuid16(0x2902);
        size_t m = att_list_add(out, n, 23, &e);
        if(!m) break;
        n = m;
        added++;
    }

    EXPECT_EQ(added, 5);
    EXPECT_EQ(n, 22u);

    att_pdu p;
    ASSERT_TRUE(att_parse(out, n, &p));
    size_t    cursor = 0;
    att_entry back;
    int       read = 0;
    while(att_next(&p, &cursor, &back)) read++;
    EXPECT_EQ(read, 5);

    // A 128-bit UUID does not go into a list of 16-bit ones.
    n      = att_list_start(out, ATT_FIND_INFORMATION_RSP, ATT_FORMAT_UUID16);
    e.uuid = vendor;
    EXPECT_EQ(att_list_add(out, n, 23, &e), 0u);

    // Read By Group Type entries of 6 bytes; another length is refused.
    n                     = att_list_start(out, ATT_READ_BY_GROUP_TYPE_RSP, 6);
    const uint8_t hid[]   = {0x12, 0x18};
    att_entry     service = {0x0010, 0x002F, {}, hid, 2};
    n                     = att_list_add(out, n, 23, &service);
    EXPECT_EQ(pdu(out, n), (bytes{0x11, 0x06, 0x10, 0x00, 0x2F, 0x00, 0x12, 0x18}));
    service.value_length = 16;
    EXPECT_EQ(att_list_add(out, n, 23, &service), 0u);

    n               = att_list_start(out, ATT_FIND_BY_TYPE_VALUE_RSP, 0);
    att_entry group = {0x0010, 0x002F, {}, nullptr, 0};
    EXPECT_EQ(pdu(out, att_list_add(out, n, 23, &group)), (bytes{0x07, 0x10, 0x00, 0x2F, 0x00}));
}