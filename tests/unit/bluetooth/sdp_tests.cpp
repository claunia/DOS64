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
 * @file sdp_tests.cpp
 * @brief Unit tests for SDP's client (drivers/bluetooth/sdp.c): data elements of every type and size, malformed ones
 * refused, the ServiceSearchAttributeRequest's bytes, responses put together across continuation states, and the
 * records of a HID gamepad and an A2DP sink.
 *
 * The gamepad's record carries what FreeBSD's bthidcontrol read from a Sony DualShock 4 (054C:09CC), as published in
 * "Bluetooth game controller with bthidd(8)" on the FreeBSD forums (vidmak, 19 February 2025): its PSMs and its flags,
 * with the report descriptor of vectors.h. The record's shape is the HID profile 1.1.1's (section 5.3), the sink's
 * A2DP 1.3's (table 5.2).
 */

#include <gtest/gtest.h>

#include <vector>

#include "sdp.h"
#include "vectors.h"

using test::ds4_descriptor;

namespace
{
using bytes = std::vector<uint8_t>;

bytes cat(std::initializer_list<bytes> parts)
{
    bytes out;

    for(const bytes &p : parts) out.insert(out.end(), p.begin(), p.end());

    return out;
}

bytes u8(uint8_t v) { return {0x08, v}; }

bytes u16(uint16_t v) { return {0x09, (uint8_t)(v >> 8), (uint8_t)v}; }

bytes uuid16(uint16_t v) { return {0x19, (uint8_t)(v >> 8), (uint8_t)v}; }

bytes boolean(bool v) { return {0x28, (uint8_t)v}; }

bytes text(const bytes &data)
{
    bytes out = {0x25, (uint8_t)data.size()};

    out.insert(out.end(), data.begin(), data.end());
    return out;
}

bytes seq(std::initializer_list<bytes> parts)
{
    bytes inner = cat(parts);
    bytes out;

    if(inner.size() < 256)
        out = {0x35, (uint8_t)inner.size()};
    else
        out = {0x36, (uint8_t)(inner.size() >> 8), (uint8_t)inner.size()};

    out.insert(out.end(), inner.begin(), inner.end());
    return out;
}

bytes attribute(uint16_t id, const bytes &value) { return cat({u16(id), value}); }

/// The DualShock 4's HID record, then its Device ID record, as a ServiceSearchAttributeResponse's lists hold them.
bytes ds4_lists()
{
    bytes hid = seq({
        attribute(0x0000, {0x0A, 0x00, 0x01, 0x00, 0x01}),
        attribute(0x0001, seq({uuid16(0x1124)})),
        attribute(0x0004, seq({seq({uuid16(0x0100), u16(0x0011)}), seq({uuid16(0x0011)})})),
        attribute(0x0005, seq({uuid16(0x1002)})),
        attribute(0x0009, seq({seq({uuid16(0x1124), u16(0x0100)})})),
        attribute(0x000D, seq({seq({seq({uuid16(0x0100), u16(0x0013)}), seq({uuid16(0x0011)})})})),
        attribute(0x0100, text({'W', 'i', 'r', 'e', 'l', 'e', 's', 's', ' ', 'C', 'o', 'n', 't', 'r', 'o', 'l', 'l',
                                'e', 'r'})),
        attribute(0x0201, u16(0x0111)),
        attribute(0x0202, u8(0x08)),
        attribute(0x0203, u8(0x00)),
        attribute(0x0204, boolean(false)),
        attribute(0x0205, boolean(true)),
        attribute(0x0206, seq({seq({u8(0x22), text(ds4_descriptor)})})),
        attribute(0x0207, seq({seq({u16(0x0409), u16(0x0100)})})),
        attribute(0x0209, boolean(true)),
        attribute(0x020A, boolean(true)),
        attribute(0x020C, u16(0x0C80)),
        attribute(0x020D, boolean(false)),
        attribute(0x020E, boolean(false)),
    });
    bytes pnp = seq({
        attribute(0x0001, seq({uuid16(0x1200)})),
        attribute(0x0201, u16(0x054C)),
        attribute(0x0202, u16(0x09CC)),
        attribute(0x0203, u16(0x0100)),
    });

    return seq({pnp, hid});
}

/// An A2DP sink's record: L2CAP's PSM 0x0019 to AVDTP 1.3, Advanced Audio Distribution 1.3, a headphone.
bytes sink_lists()
{
    return seq({seq({
        attribute(0x0000, {0x0A, 0x00, 0x01, 0x00, 0x05}),
        attribute(0x0001, seq({uuid16(0x110B)})),
        attribute(0x0004, seq({seq({uuid16(0x0100), u16(0x0019)}), seq({uuid16(0x0019), u16(0x0103)})})),
        attribute(0x0009, seq({seq({uuid16(0x110D), u16(0x0103)})})),
        attribute(0x0311, u16(0x0001)),
    })});
}

/// A response to @p transaction, carrying @p part and continuation state @p continuation.
bytes response(uint16_t transaction, const bytes &part, const bytes &continuation)
{
    size_t parameters = 2 + part.size() + 1 + continuation.size();
    bytes  out        = {0x07,
                         (uint8_t)(transaction >> 8),
                         (uint8_t)transaction,
                         (uint8_t)(parameters >> 8),
                         (uint8_t)parameters,
                         (uint8_t)(part.size() >> 8),
                         (uint8_t)part.size()};

    out.insert(out.end(), part.begin(), part.end());
    out.push_back((uint8_t)continuation.size());
    out.insert(out.end(), continuation.begin(), continuation.end());
    return out;
}
}  // namespace

TEST(BluetoothSdp, ElementTypesAndSizes)
{
    sdp_element e;
    uint64_t    u;
    int64_t     i;

    const uint8_t nil[] = {0x00};
    ASSERT_TRUE(sdp_element_parse(nil, sizeof(nil), &e));
    EXPECT_EQ(e.type, SDP_NIL);
    EXPECT_EQ(e.size, 1u);

    const uint8_t sizes[][2] = {
        {0x08,  1},
        {0x09,  2},
        {0x0A,  4},
        {0x0B,  8},
        {0x0C, 16}
    };

    for(const auto &s : sizes)
    {
        uint8_t element[17] = {s[0]};

        element[s[1]] = 0x5A;
        ASSERT_TRUE(sdp_element_parse(element, 1u + s[1], &e));
        EXPECT_EQ(e.type, SDP_UINT);
        EXPECT_EQ(e.length, s[1]);
        EXPECT_EQ(sdp_uint(&e, &u), s[1] <= 8);

        if(s[1] <= 8) EXPECT_EQ(u, 0x5Au);
    }

    const uint8_t negative[] = {0x11, 0xFF, 0xFE};
    ASSERT_TRUE(sdp_element_parse(negative, sizeof(negative), &e));
    ASSERT_TRUE(sdp_int(&e, &i));
    EXPECT_EQ(i, -2);
    EXPECT_FALSE(sdp_uint(&e, &u));

    const uint8_t uuid32[] = {0x1A, 0x00, 0x00, 0x11, 0x24};
    ASSERT_TRUE(sdp_element_parse(uuid32, sizeof(uuid32), &e));
    EXPECT_TRUE(sdp_uuid_is(&e, 0x1124));

    const uint8_t uuid128[] = {0x1C, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x10, 0x00,
                               0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB};
    ASSERT_TRUE(sdp_element_parse(uuid128, sizeof(uuid128), &e));
    EXPECT_TRUE(sdp_uuid_is(&e, 0x0100));
    EXPECT_FALSE(sdp_uuid_is(&e, 0x0101));

    // A vendor's 128-bit UUID is no 16-bit one.
    uint8_t vendor[17];
    std::copy(uuid128, uuid128 + 17, vendor);
    vendor[16] = 0xFC;
    ASSERT_TRUE(sdp_element_parse(vendor, sizeof(vendor), &e));
    EXPECT_FALSE(sdp_uuid_is(&e, 0x0100));

    const uint8_t yes[] = {0x28, 0x01};
    ASSERT_TRUE(sdp_element_parse(yes, sizeof(yes), &e));
    ASSERT_TRUE(sdp_uint(&e, &u));
    EXPECT_EQ(u, 1u);

    // Text, sequence, alternative and URL with 8-, 16- and 32-bit lengths.
    const uint8_t text8[] = {0x25, 0x02, 'h', 'i'};
    const uint8_t seq16[] = {0x36, 0x00, 0x02, 0x08, 0x07};
    const uint8_t alt32[] = {0x3F, 0x00, 0x00, 0x00, 0x02, 0x08, 0x07};
    const uint8_t url8[]  = {0x45, 0x01, 'x'};
    ASSERT_TRUE(sdp_element_parse(text8, sizeof(text8), &e));
    EXPECT_EQ(e.type, SDP_TEXT);
    EXPECT_EQ(e.length, 2u);
    ASSERT_TRUE(sdp_element_parse(seq16, sizeof(seq16), &e));
    EXPECT_EQ(e.type, SDP_SEQUENCE);
    EXPECT_EQ(e.size, sizeof(seq16));
    ASSERT_TRUE(sdp_element_parse(alt32, sizeof(alt32), &e));
    EXPECT_EQ(e.type, SDP_ALTERNATIVE);
    EXPECT_EQ(e.size, sizeof(alt32));
    ASSERT_TRUE(sdp_element_parse(url8, sizeof(url8), &e));
    EXPECT_EQ(e.type, SDP_URL);

    size_t      cursor = 0;
    sdp_element inner;
    ASSERT_TRUE(sdp_element_parse(alt32, sizeof(alt32), &e));
    ASSERT_TRUE(sdp_next(&e, &cursor, &inner));
    ASSERT_TRUE(sdp_uint(&inner, &u));
    EXPECT_EQ(u, 7u);
    EXPECT_FALSE(sdp_next(&e, &cursor, &inner));
}

TEST(BluetoothSdp, MalformedElements)
{
    sdp_element e;

    // Size indices a type does not take, and reserved types.
    const uint8_t bad[][1] = {{0x01}, {0x0D}, {0x18}, {0x1B}, {0x29}, {0x20}, {0x30}, {0x48}};

    for(const auto &b : bad)
    {
        uint8_t element[8] = {b[0], 4, 0, 0, 0, 0, 0, 0};
        EXPECT_FALSE(sdp_element_parse(element, sizeof(element), &e)) << std::hex << (int)b[0];
    }

    const uint8_t reserved[] = {0x48, 0x00};
    EXPECT_FALSE(sdp_element_parse(reserved, sizeof(reserved), &e));

    // Values and lengths running past the bytes there are.
    const uint8_t short_uint[] = {0x0A, 0x00, 0x00};
    const uint8_t short_len[]  = {0x36, 0x00};
    const uint8_t long_text[]  = {0x25, 0x05, 'a'};
    const uint8_t huge[]       = {0x37, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
    EXPECT_FALSE(sdp_element_parse(short_uint, sizeof(short_uint), &e));
    EXPECT_FALSE(sdp_element_parse(short_len, sizeof(short_len), &e));
    EXPECT_FALSE(sdp_element_parse(long_text, sizeof(long_text), &e));
    EXPECT_FALSE(sdp_element_parse(huge, sizeof(huge), &e));
    EXPECT_FALSE(sdp_element_parse(huge, 0, &e));

    // A sequence whose element overruns it, though not the buffer.
    const uint8_t overrun[] = {0x35, 0x02, 0x09, 0x00, 0x01};
    EXPECT_FALSE(sdp_validate(overrun, sizeof(overrun)));
    ASSERT_TRUE(sdp_element_parse(overrun, sizeof(overrun), &e));
    size_t      cursor = 0;
    sdp_element inner;
    EXPECT_FALSE(sdp_next(&e, &cursor, &inner));

    // Bytes left over after the element, and nesting deeper than SDP_DEPTH_MAX.
    const uint8_t trailing[] = {0x35, 0x00, 0x00};
    EXPECT_FALSE(sdp_validate(trailing, sizeof(trailing)));

    bytes deep = {0x08, 0x01};
    for(int d = 0; d <= SDP_DEPTH_MAX; d++) deep = seq({deep});
    EXPECT_FALSE(sdp_validate(deep.data(), deep.size()));
    bytes fine = {0x08, 0x01};
    for(int d = 0; d < SDP_DEPTH_MAX; d++) fine = seq({fine});
    EXPECT_TRUE(sdp_validate(fine.data(), fine.size()));

    // Every cut of a real record is refused, without reading past it.
    bytes lists = ds4_lists();
    ASSERT_TRUE(sdp_validate(lists.data(), lists.size()));
    for(size_t n = 0; n < lists.size(); n++)
    {
        bytes cut(lists.begin(), lists.begin() + (long)n);
        EXPECT_FALSE(sdp_validate(cut.data(), cut.size())) << n;
    }
}

TEST(BluetoothSdp, SearchAttributeRequest)
{
    uint8_t        out[64];
    const uint16_t uuids[]  = {0x1124};
    const uint32_t all[]    = {0x0000FFFF};
    const uint8_t  expect[] = {0x06, 0x00, 0x01, 0x00, 0x0F, 0x35, 0x03, 0x19, 0x11, 0x24,
                               0x02, 0xA0, 0x35, 0x05, 0x0A, 0x00, 0x00, 0xFF, 0xFF, 0x00};

    size_t n = sdp_search_attribute_request(out, sizeof(out), 1, uuids, 1, all, 1, 0x02A0, nullptr, 0);
    ASSERT_EQ(n, sizeof(expect));
    EXPECT_EQ(bytes(out, out + n), bytes(expect, expect + n));

    // Single IDs as 16-bit integers, a range as a 32-bit one, and a continuation state.
    const uint16_t two[]          = {0x0100, 0x110B};
    const uint32_t some[]         = {0x00040004, 0x02000210};
    const uint8_t  continuation[] = {0xAA, 0xBB};
    const uint8_t  expect2[] = {0x06, 0x12, 0x34, 0x00, 0x17, 0x35, 0x06, 0x19, 0x01, 0x00, 0x19, 0x11, 0x0B, 0x00,
                                0x30, 0x35, 0x08, 0x09, 0x00, 0x04, 0x0A, 0x02, 0x00, 0x02, 0x10, 0x02, 0xAA, 0xBB};

    n = sdp_search_attribute_request(out, sizeof(out), 0x1234, two, 2, some, 2, 0x30, continuation, 2);
    ASSERT_EQ(n, sizeof(expect2));
    EXPECT_EQ(bytes(out, out + n), bytes(expect2, expect2 + n));

    // What does not fit, or asks too much.
    EXPECT_EQ(sdp_search_attribute_request(out, 19, 1, uuids, 1, all, 1, 0x02A0, nullptr, 0), 0u);
    EXPECT_EQ(sdp_search_attribute_request(out, sizeof(out), 1, uuids, 0, all, 1, 0x02A0, nullptr, 0), 0u);
    EXPECT_EQ(sdp_search_attribute_request(out, sizeof(out), 1, uuids, 1, all, 1, 6, nullptr, 0), 0u);
    EXPECT_EQ(sdp_search_attribute_request(out, sizeof(out), 1, uuids, 1, all, 1, 0x02A0, continuation, 17), 0u);
}

TEST(BluetoothSdp, ContinuedResponses)
{
    bytes          lists = ds4_lists();
    uint8_t        buffer[1024];
    uint8_t        out[64];
    sdp_query      q;
    const uint16_t uuids[]  = {0x0100};
    const uint32_t ranges[] = {0x0000FFFF};

    ASSERT_TRUE(sdp_query_init(&q, buffer, sizeof(buffer), uuids, 1, ranges, 1, 100));

    // The server sends the lists 100 bytes at a time, with a continuation state of its own making.
    size_t sent   = 0;
    int    rounds = 0, result = SDP_QUERY_MORE;
    bytes  expected_continuation;

    while(result == SDP_QUERY_MORE)
    {
        size_t n = sdp_query_request(&q, out, sizeof(out));
        ASSERT_GT(n, 0u);
        // The request's continuation state is the one the response before gave.
        EXPECT_EQ(out[n - 1 - expected_continuation.size()], expected_continuation.size());
        EXPECT_EQ(bytes(out + n - expected_continuation.size(), out + n), expected_continuation);

        size_t part = std::min<size_t>(100, lists.size() - sent);
        bytes  continuation;

        if(sent + part < lists.size()) continuation = {0x10, (uint8_t)rounds, 0x55};

        uint16_t transaction = (uint16_t)(out[1] << 8 | out[2]);
        bytes    rsp =
            response(transaction, bytes(lists.begin() + (long)sent, lists.begin() + (long)(sent + part)), continuation);
        sent += part;
        rounds++;
        expected_continuation = continuation;
        result                = sdp_query_response(&q, rsp.data(), rsp.size());
    }

    ASSERT_EQ(result, SDP_QUERY_DONE);
    EXPECT_EQ(rounds, (int)((lists.size() + 99) / 100));
    EXPECT_GE(rounds, 3);

    sdp_element  e;
    sdp_hid_info hid;
    ASSERT_TRUE(sdp_query_result(&q, &e));
    ASSERT_TRUE(sdp_hid_record(&e, &hid));
    EXPECT_EQ(hid.descriptor_length, ds4_descriptor.size());
}

TEST(BluetoothSdp, BadResponses)
{
    uint8_t        buffer[32];
    uint8_t        out[64];
    sdp_query      q;
    const uint16_t uuids[]  = {0x1124};
    const uint32_t ranges[] = {0x0000FFFF};

    ASSERT_TRUE(sdp_query_init(&q, buffer, sizeof(buffer), uuids, 1, ranges, 1, 0x100));
    ASSERT_GT(sdp_query_request(&q, out, sizeof(out)), 0u);

    // Another transaction, a wrong parameter length, a byte count past the PDU, a continuation state too long.
    bytes other = response(9, {0x35, 0x00}, {});
    EXPECT_EQ(sdp_query_response(&q, other.data(), other.size()), SDP_QUERY_MALFORMED);
    bytes ok           = response(1, {0x35, 0x00}, {});
    bytes wrong_length = ok;
    wrong_length[4]++;
    EXPECT_EQ(sdp_query_response(&q, wrong_length.data(), wrong_length.size()), SDP_QUERY_MALFORMED);
    bytes wrong_count = ok;
    wrong_count[6]    = 9;
    EXPECT_EQ(sdp_query_response(&q, wrong_count.data(), wrong_count.size()), SDP_QUERY_MALFORMED);
    bytes long_continuation = response(1, {0x35, 0x00}, bytes(17, 1));
    EXPECT_EQ(sdp_query_response(&q, long_continuation.data(), long_continuation.size()), SDP_QUERY_MALFORMED);

    // More than the buffer holds.
    bytes big = response(1, bytes(40, 0), {});
    EXPECT_EQ(sdp_query_response(&q, big.data(), big.size()), SDP_QUERY_TOO_LONG);

    // An Error Response: Invalid Continuation State (0005h).
    const uint8_t error[] = {0x01, 0x00, 0x01, 0x00, 0x02, 0x00, 0x05};
    EXPECT_EQ(sdp_query_response(&q, error, sizeof(error)), SDP_QUERY_ERROR);
    EXPECT_EQ(q.error, 5);

    EXPECT_EQ(sdp_query_response(&q, ok.data(), ok.size()), SDP_QUERY_DONE);
    sdp_element e;
    ASSERT_TRUE(sdp_query_result(&q, &e));
    sdp_hid_info hid;
    EXPECT_FALSE(sdp_hid_record(&e, &hid));
}

TEST(BluetoothSdp, DualShock4Record)
{
    bytes        lists = ds4_lists();
    sdp_element  e;
    sdp_hid_info hid;

    ASSERT_TRUE(sdp_element_parse(lists.data(), lists.size(), &e));
    ASSERT_TRUE(sdp_hid_record(&e, &hid));
    EXPECT_EQ(hid.control_psm, 0x11);
    EXPECT_EQ(hid.interrupt_psm, 0x13);
    EXPECT_TRUE(hid.reconnect_initiate);
    EXPECT_TRUE(hid.battery_power);
    EXPECT_FALSE(hid.normally_connectable);
    EXPECT_FALSE(hid.boot_device);
    EXPECT_FALSE(hid.virtual_cable);
    EXPECT_TRUE(hid.remote_wake);
    EXPECT_EQ(hid.subclass, 0x08);
    EXPECT_EQ(hid.parser_version, 0x0111);
    EXPECT_EQ(hid.profile_version, 0x0100);
    EXPECT_EQ(hid.supervision_timeout, 0x0C80);
    ASSERT_EQ(hid.descriptor_length, ds4_descriptor.size());
    EXPECT_EQ(bytes(hid.descriptor, hid.descriptor + hid.descriptor_length), ds4_descriptor);

    sdp_a2dp_info sink;
    EXPECT_FALSE(sdp_a2dp_sink_record(&e, &sink));
}

TEST(BluetoothSdp, HidRecordDefaultsAndOtherPsms)
{
    // A record with no protocol lists takes HID's PSMs; one with others takes those.
    bytes bare =
        seq({seq({attribute(0x0001, seq({uuid16(0x1124)})),
                  attribute(0x0206, seq({seq({u8(0x22), text({0x05, 0x01})})})), attribute(0x020E, boolean(true))})});
    sdp_element  e;
    sdp_hid_info hid;

    ASSERT_TRUE(sdp_element_parse(bare.data(), bare.size(), &e));
    ASSERT_TRUE(sdp_hid_record(&e, &hid));
    EXPECT_EQ(hid.control_psm, SDP_HID_CONTROL_PSM);
    EXPECT_EQ(hid.interrupt_psm, SDP_HID_INTERRUPT_PSM);
    EXPECT_TRUE(hid.boot_device);
    EXPECT_FALSE(hid.reconnect_initiate);

    bytes other = seq({seq({
        attribute(0x0001, seq({uuid16(0x1124)})),
        attribute(0x0004, seq({seq({uuid16(0x0100), u16(0x1001)}), seq({uuid16(0x0011)})})),
        attribute(0x000D, seq({seq({seq({uuid16(0x0100), u16(0x1003)}), seq({uuid16(0x0011)})})})),
        attribute(0x0206, seq({seq({u8(0x23), text({0x01})}), seq({u8(0x22), text({0x05, 0x0C})})})),
    })});

    ASSERT_TRUE(sdp_element_parse(other.data(), other.size(), &e));
    ASSERT_TRUE(sdp_hid_record(&e, &hid));
    EXPECT_EQ(hid.control_psm, 0x1001);
    EXPECT_EQ(hid.interrupt_psm, 0x1003);
    ASSERT_EQ(hid.descriptor_length, 2u);
    EXPECT_EQ(hid.descriptor[1], 0x0C);

    // Without a report descriptor, no HID record.
    bytes none = seq({seq({attribute(0x0001, seq({uuid16(0x1124)}))})});
    ASSERT_TRUE(sdp_element_parse(none.data(), none.size(), &e));
    EXPECT_FALSE(sdp_hid_record(&e, &hid));
}

TEST(BluetoothSdp, A2dpSinkRecord)
{
    bytes         lists = sink_lists();
    sdp_element   e;
    sdp_a2dp_info sink;

    ASSERT_TRUE(sdp_validate(lists.data(), lists.size()));
    ASSERT_TRUE(sdp_element_parse(lists.data(), lists.size(), &e));
    ASSERT_TRUE(sdp_a2dp_sink_record(&e, &sink));
    EXPECT_EQ(sink.psm, 0x0019);
    EXPECT_EQ(sink.avdtp_version, 0x0103);
    EXPECT_EQ(sink.a2dp_version, 0x0103);
    EXPECT_EQ(sink.features, 0x0001);

    sdp_hid_info hid;
    EXPECT_FALSE(sdp_hid_record(&e, &hid));
}

TEST(BluetoothSdp, RfcommServiceBuiltAndFound)
{
    // A headset's audio gateway, as HSP 1.2 describes it, on RFCOMM channel 5.
    const uint16_t classes[] = {SDP_UUID_HEADSET_AG, SDP_UUID_GENERIC_AUDIO};
    uint8_t        record[128];
    size_t n = sdp_rfcomm_service(record, sizeof(record), classes, 2, 5, SDP_UUID_HEADSET, 0x0102, "Voice Gateway", -1);
    const bytes expected = {0x35, 0x4B, 0x09, 0x00, 0x00, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x09, 0x00, 0x01,
                            0x35, 0x06, 0x19, 0x11, 0x12, 0x19, 0x12, 0x03, 0x09, 0x00, 0x04, 0x35, 0x0C,
                            0x35, 0x03, 0x19, 0x01, 0x00, 0x35, 0x05, 0x19, 0x00, 0x03, 0x08, 0x05, 0x09,
                            0x00, 0x05, 0x35, 0x03, 0x19, 0x10, 0x02, 0x09, 0x00, 0x09, 0x35, 0x08, 0x35,
                            0x06, 0x19, 0x11, 0x08, 0x09, 0x01, 0x02, 0x09, 0x01, 0x00, 0x25, 0x0D, 'V',
                            'o',  'i',  'c',  'e',  ' ',  'G',  'a',  't',  'e',  'w',  'a',  'y'};

    ASSERT_EQ(bytes(record, record + n), expected);
    ASSERT_TRUE(sdp_validate(record, n));

    // Found again in a list of records, by the first class asked for that it has.
    bytes lists = {0x35, (uint8_t)n};

    lists.insert(lists.end(), record, record + n);

    sdp_element     e;
    sdp_rfcomm_info info;
    const uint16_t  wanted[] = {SDP_UUID_HEADSET_HS, SDP_UUID_HEADSET_AG};

    ASSERT_TRUE(sdp_element_parse(lists.data(), lists.size(), &e));
    ASSERT_TRUE(sdp_rfcomm_record(&e, wanted, 2, SDP_UUID_HEADSET, &info));
    EXPECT_EQ(info.channel, 5);
    EXPECT_EQ(info.service_class, SDP_UUID_HEADSET_AG);
    EXPECT_EQ(info.version, 0x0102);
    EXPECT_EQ(info.features, 0);
    EXPECT_FALSE(info.remote_volume);
    EXPECT_FALSE(sdp_rfcomm_record(&e, wanted, 1, SDP_UUID_HEADSET, &info));

    // SupportedFeatures, as a hands-free unit's record has them; too little room.
    const uint16_t hf[] = {SDP_UUID_HANDSFREE, SDP_UUID_GENERIC_AUDIO};

    n = sdp_rfcomm_service(record, sizeof(record), hf, 2, 3, SDP_UUID_HANDSFREE, 0x0109, nullptr, 0x0024);
    ASSERT_TRUE(sdp_validate(record, n));
    lists = {0x35, (uint8_t)n};
    lists.insert(lists.end(), record, record + n);
    ASSERT_TRUE(sdp_element_parse(lists.data(), lists.size(), &e));
    ASSERT_TRUE(sdp_rfcomm_record(&e, hf, 1, SDP_UUID_HANDSFREE, &info));
    EXPECT_EQ(info.channel, 3);
    EXPECT_EQ(info.features, 0x0024);
    EXPECT_EQ(sdp_rfcomm_service(record, 40, hf, 2, 3, SDP_UUID_HANDSFREE, 0x0109, nullptr, 0x0024), 0u);
}

namespace
{
/** DOS64's records, as sdpserver.c has them: an A2DP source and an AVRCP controller. */
const uint8_t a2dp_source[]       = {0x35, 0x40, 0x09, 0x00, 0x00, 0x0A, 0x00, 0x01, 0x00, 0x01, 0x09, 0x00, 0x01, 0x35,
                                     0x03, 0x19, 0x11, 0x0A, 0x09, 0x00, 0x04, 0x35, 0x10, 0x35, 0x06, 0x19, 0x01, 0x00,
                                     0x09, 0x00, 0x19, 0x35, 0x06, 0x19, 0x00, 0x19, 0x09, 0x01, 0x03, 0x09, 0x00, 0x05,
                                     0x35, 0x03, 0x19, 0x10, 0x02, 0x09, 0x00, 0x09, 0x35, 0x08, 0x35, 0x06, 0x19, 0x11,
                                     0x0D, 0x09, 0x01, 0x03, 0x09, 0x03, 0x11, 0x09, 0x00, 0x01};
const uint8_t avrcp_controller[]  = {0x35, 0x43, 0x09, 0x00, 0x00, 0x0A, 0x00, 0x01, 0x00, 0x02, 0x09, 0x00, 0x01, 0x35,
                                     0x06, 0x19, 0x11, 0x0E, 0x19, 0x11, 0x0F, 0x09, 0x00, 0x04, 0x35, 0x10, 0x35, 0x06,
                                     0x19, 0x01, 0x00, 0x09, 0x00, 0x17, 0x35, 0x06, 0x19, 0x00, 0x17, 0x09, 0x01, 0x04,
                                     0x09, 0x00, 0x05, 0x35, 0x03, 0x19, 0x10, 0x02, 0x09, 0x00, 0x09, 0x35, 0x08, 0x35,
                                     0x06, 0x19, 0x11, 0x0E, 0x09, 0x01, 0x06, 0x09, 0x03, 0x11, 0x09, 0x00, 0x01};
const sdp_record server_records[] = {
    {     a2dp_source,      sizeof(a2dp_source)},
    {avrcp_controller, sizeof(avrcp_controller)}
};

/** A request: its PDU ID, transaction 0x1234, and its parameters. */
bytes request(uint8_t pdu, const bytes &parameters)
{
    bytes r = {pdu, 0x12, 0x34, (uint8_t)(parameters.size() >> 8), (uint8_t)parameters.size()};

    r.insert(r.end(), parameters.begin(), parameters.end());
    return r;
}

bytes serve(const bytes &r, size_t room = 1100)
{
    std::vector<uint8_t> out(room);
    size_t               n = sdp_server_answer(server_records, 2, r.data(), r.size(), out.data(), out.size());

    out.resize(n);
    return out;
}

/** The attribute lists' bytes of a ServiceSearchAttributeResponse or ServiceAttributeResponse, and its continuation. */
bytes lists_of(const bytes &answer, bytes *continuation)
{
    size_t count = (size_t)answer[5] << 8 | answer[6];

    *continuation = bytes(answer.begin() + 7 + (long)count, answer.end());
    return bytes(answer.begin() + 7, answer.begin() + 7 + (long)count);
}
}  // namespace

TEST(BluetoothSdpServer, SearchesByService)
{
    // Every attribute (0000h to FFFFh) of the records holding Audio Source: the A2DP source's alone.
    bytes all   = {0x0A, 0x00, 0x00, 0xFF, 0xFF};
    bytes param = {0x35, 0x03, 0x19, 0x11, 0x0A, 0xFF, 0xFF, 0x35, 0x05};

    param.insert(param.end(), all.begin(), all.end());
    param.push_back(0);

    bytes a = serve(request(SDP_SERVICE_SEARCH_ATTRIBUTE_REQUEST, param)), c;

    ASSERT_GE(a.size(), 8u);
    EXPECT_EQ(a[0], SDP_SERVICE_SEARCH_ATTRIBUTE_RESPONSE);
    EXPECT_EQ(a[1], 0x12);
    EXPECT_EQ(a[2], 0x34);

    bytes lists = lists_of(a, &c);

    EXPECT_EQ(c, bytes{0});

    sdp_element   e;
    sdp_a2dp_info sink;

    ASSERT_TRUE(sdp_validate(lists.data(), lists.size()));
    ASSERT_TRUE(sdp_element_parse(lists.data(), lists.size(), &e));

    size_t      cursor = 0;
    sdp_element record, value;

    ASSERT_TRUE(sdp_next(&e, &cursor, &record));
    EXPECT_FALSE(sdp_next(&e, &cursor, &value));
    EXPECT_EQ(bytes(record.data, record.data + record.length),
              bytes(a2dp_source + 2, a2dp_source + sizeof(a2dp_source)));
    EXPECT_FALSE(sdp_a2dp_sink_record(&e, &sink));

    // L2CAP is in both; HID (1124h) in none: an empty list of lists.
    param[3] = 0x01, param[4] = 0x00;

    lists = lists_of(serve(request(SDP_SERVICE_SEARCH_ATTRIBUTE_REQUEST, param)), &c);
    ASSERT_TRUE(sdp_element_parse(lists.data(), lists.size(), &e));
    cursor = 0;
    EXPECT_TRUE(sdp_next(&e, &cursor, &record));
    EXPECT_TRUE(sdp_next(&e, &cursor, &record));
    EXPECT_FALSE(sdp_next(&e, &cursor, &record));

    param[3] = 0x11, param[4] = 0x24;
    EXPECT_EQ(lists_of(serve(request(SDP_SERVICE_SEARCH_ATTRIBUTE_REQUEST, param)), &c), (bytes{0x36, 0x00, 0x00}));
}

TEST(BluetoothSdpServer, SearchesHandlesAndOneAttribute)
{
    // ServiceSearch for L2CAP: both handles.
    bytes a = serve(request(SDP_SERVICE_SEARCH_REQUEST, {0x35, 0x03, 0x19, 0x01, 0x00, 0x00, 0x10, 0x00}));

    EXPECT_EQ(a, (bytes{SDP_SERVICE_SEARCH_RESPONSE, 0x12, 0x34, 0x00, 0x0D, 0x00, 0x02, 0x00, 0x02, 0x00, 0x01, 0x00,
                        0x01, 0x00, 0x01, 0x00, 0x02, 0x00}));

    // The AVRCP controller's ProtocolDescriptorList alone, by its handle.
    bytes c, lists = lists_of(serve(request(SDP_SERVICE_ATTRIBUTE_REQUEST,
                                            {0x00, 0x01, 0x00, 0x02, 0x00, 0x40, 0x35, 0x03, 0x09, 0x00, 0x04, 0x00})),
                              &c);

    EXPECT_EQ(lists, (bytes{0x36, 0x00, 0x15, 0x09, 0x00, 0x04, 0x35, 0x10, 0x35, 0x06, 0x19, 0x01,
                            0x00, 0x09, 0x00, 0x17, 0x35, 0x06, 0x19, 0x00, 0x17, 0x09, 0x01, 0x04}));

    // No such record.
    EXPECT_EQ(serve(request(SDP_SERVICE_ATTRIBUTE_REQUEST,
                            {0x00, 0x09, 0x00, 0x09, 0x00, 0x40, 0x35, 0x03, 0x09, 0x00, 0x04, 0x00})),
              (bytes{SDP_ERROR_RESPONSE, 0x12, 0x34, 0x00, 0x02, 0x00, SDP_ERROR_INVALID_HANDLE}));
}

TEST(BluetoothSdpServer, AnswersInParts)
{
    // At most 20 bytes an answer: the parts, put together, are the whole answer.
    bytes whole, c, state = {0};

    for(int guard = 0; guard < 20; guard++)
    {
        bytes param = {0x35, 0x03, 0x19, 0x01, 0x00, 0x00, 0x14, 0x35, 0x05, 0x0A, 0x00, 0x00, 0xFF, 0xFF};

        param.insert(param.end(), state.begin(), state.end());

        bytes part = lists_of(serve(request(SDP_SERVICE_SEARCH_ATTRIBUTE_REQUEST, param)), &c);

        EXPECT_LE(part.size(), 20u);
        whole.insert(whole.end(), part.begin(), part.end());
        state = c;

        if(c == bytes{0}) break;
    }

    EXPECT_EQ(state, bytes{0});
    // Each record's list is given again with a 16-bit length: a byte more than the record's own 8-bit one.
    EXPECT_EQ(whole.size(), 3u + sizeof(a2dp_source) + 1 + sizeof(avrcp_controller) + 1);
    EXPECT_TRUE(sdp_validate(whole.data(), whole.size()));
}

TEST(BluetoothSdpServer, RefusesWhatItCannotRead)
{
    EXPECT_EQ(serve(request(0x7F, {})),
              (bytes{SDP_ERROR_RESPONSE, 0x12, 0x34, 0x00, 0x02, 0x00, SDP_ERROR_INVALID_SYNTAX}));

    // The parameters' length not the bytes there are.
    bytes r = request(SDP_SERVICE_SEARCH_REQUEST, {0x35, 0x03, 0x19, 0x01, 0x00, 0x00, 0x10, 0x00});

    r[4]++;
    EXPECT_EQ(serve(r), (bytes{SDP_ERROR_RESPONSE, 0x12, 0x34, 0x00, 0x02, 0x00, SDP_ERROR_INVALID_SIZE}));

    // A continuation state that is not ours.
    EXPECT_EQ(serve(request(SDP_SERVICE_SEARCH_ATTRIBUTE_REQUEST,
                            {0x35, 0x03, 0x19, 0x01, 0x00, 0xFF, 0xFF, 0x35, 0x03, 0x09, 0x00, 0x00, 0x01, 0x09})),
              (bytes{SDP_ERROR_RESPONSE, 0x12, 0x34, 0x00, 0x02, 0x00, SDP_ERROR_INVALID_STATE}));

    // Too short to have a transaction.
    EXPECT_TRUE(serve(bytes{0x02, 0x00}).empty());
}