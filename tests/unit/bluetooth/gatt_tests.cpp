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
 * @file gatt_tests.cpp
 * @brief Unit tests for the GATT client (drivers/bluetooth/gatt.c) against a GATT server's attribute table: the MTU,
 * services, characteristics and descriptors discovered across several responses, long values read and written,
 * notifications, indications confirmed, the server's own requests answered, and servers that answer wrongly.
 */

#include <gtest/gtest.h>

#include "gatt.h"
#include "gatt_server.h"

using test::bytes;
using test::GattServer;

namespace
{
struct Recorder
{
    std::vector<gatt_event> events;
    std::vector<bytes>      values;  ///< Each event's value, copied.

    static void callback(void *context, const gatt_event *e)
    {
        Recorder *r = static_cast<Recorder *>(context);

        r->events.push_back(*e);
        r->values.emplace_back(e->value, e->value + e->length);
    }

    std::vector<gatt_event> of(uint8_t type) const
    {
        std::vector<gatt_event> out;

        for(const gatt_event &e : events)
            if(e.type == type) out.push_back(e);

        return out;
    }

    const gatt_event &last() const { return events.back(); }
};

/// Runs a procedure to its end against @p server, starting from its first PDU: the PDUs exchanged.
int run(gatt_client *c, GattServer &server, uint8_t *out, size_t n)
{
    int exchanges = 0;

    while(n)
    {
        bytes rsp = server.receive(out, n);

        exchanges++;

        if(rsp.empty()) break;

        n = gatt_receive(c, rsp.data(), rsp.size(), out);

        if(exchanges > 1000) break;
    }

    return exchanges;
}

const att_uuid vendor = {
    {0x9E, 0xCA, 0xDC, 0x24, 0x0E, 0xE5, 0xA9, 0xE0, 0x93, 0xF3, 0xA3, 0xB5, 0x01, 0x00, 0x40, 0x6E}
};

/// A server with GAP, GATT, a vendor's 128-bit service and the Battery Service.
GattServer sample()
{
    GattServer s;

    s.service(0x1800);
    s.characteristic(0x2A00, GATT_PROP_READ, {'K', 'b', 'd'});
    s.characteristic(0x2A01, GATT_PROP_READ, {0xC1, 0x03});
    s.service(0x1801);
    s.service128(vendor);
    s.characteristic128(vendor, GATT_PROP_WRITE | GATT_PROP_NOTIFY, {0});
    s.add(GATT_UUID_CCC, {0, 0});
    s.service(0x180F);
    s.characteristic(0x2A19, GATT_PROP_READ | GATT_PROP_NOTIFY, {57});
    s.add(GATT_UUID_CCC, {0, 0});
    s.add(0x2904, {0x04, 0x00, 0xAD, 0x27, 0x01, 0x00, 0x00});
    return s;
}
}  // namespace

TEST(BluetoothGatt, ExchangeMtu)
{
    GattServer  s;
    gatt_client c;
    Recorder    r;
    uint8_t     out[ATT_MTU_MAX];

    s.server_mtu = 185;
    gatt_init(&c, 247, Recorder::callback, &r);
    EXPECT_EQ(c.mtu, ATT_MTU_DEFAULT);
    size_t n = gatt_exchange_mtu(&c, out);
    EXPECT_EQ(bytes(out, out + n), (bytes{0x02, 0xF7, 0x00}));
    run(&c, s, out, n);
    EXPECT_EQ(c.mtu, 185);
    EXPECT_EQ(s.mtu, 185);
    EXPECT_EQ(r.last().type, GATT_DONE);
    EXPECT_EQ(r.last().procedure, GATT_EXCHANGE_MTU);
    EXPECT_EQ(r.last().error, 0);
    EXPECT_FALSE(gatt_busy(&c));

    // A server that cannot take more than the default keeps it.
    GattServer small;
    gatt_init(&c, 247, Recorder::callback, &r);
    run(&c, small, out, gatt_exchange_mtu(&c, out));
    EXPECT_EQ(c.mtu, ATT_MTU_DEFAULT);
}

TEST(BluetoothGatt, DiscoverServices)
{
    GattServer  s = sample();
    gatt_client c;
    Recorder    r;
    uint8_t     out[ATT_MTU_MAX];

    gatt_init(&c, 23, Recorder::callback, &r);
    int exchanges = run(&c, s, out, gatt_discover_services(&c, out));

    auto services = r.of(GATT_SERVICE);
    ASSERT_EQ(services.size(), 4u);
    EXPECT_TRUE(att_uuid_is(&services[0].uuid, 0x1800));
    EXPECT_EQ(services[0].handle, 1);
    EXPECT_EQ(services[0].end, 5);
    EXPECT_TRUE(att_uuid_is(&services[1].uuid, 0x1801));
    EXPECT_EQ(services[1].end, 6);
    EXPECT_TRUE(att_uuid_equal(&services[2].uuid, &vendor));
    EXPECT_EQ(services[2].handle, 7);
    EXPECT_EQ(services[2].end, 10);
    EXPECT_TRUE(att_uuid_is(&services[3].uuid, 0x180F));
    EXPECT_EQ(services[3].end, 0xFFFF);
    EXPECT_EQ(r.last().type, GATT_DONE);
    EXPECT_EQ(r.last().error, 0);
    // The 16-bit services in one response, the 128-bit one in its own, the last 16-bit one after.
    EXPECT_EQ(exchanges, 3);

    // By UUID: only the Battery Service.
    r                = Recorder();
    att_uuid battery = att_uuid16(0x180F);
    size_t   n       = gatt_discover_service_by_uuid(&c, &battery, out);
    EXPECT_EQ(bytes(out, out + n), (bytes{0x06, 0x01, 0x00, 0xFF, 0xFF, 0x00, 0x28, 0x0F, 0x18}));
    run(&c, s, out, n);
    services = r.of(GATT_SERVICE);
    ASSERT_EQ(services.size(), 1u);
    EXPECT_EQ(services[0].handle, 11);
    EXPECT_EQ(r.last().error, 0);

    r = Recorder();
    run(&c, s, out, gatt_discover_service_by_uuid(&c, &vendor, out));
    services = r.of(GATT_SERVICE);
    ASSERT_EQ(services.size(), 1u);
    EXPECT_EQ(services[0].handle, 7);
}

TEST(BluetoothGatt, DiscoverCharacteristicsAndDescriptors)
{
    GattServer  s = sample();
    gatt_client c;
    Recorder    r;
    uint8_t     out[ATT_MTU_MAX];

    gatt_init(&c, 23, Recorder::callback, &r);
    run(&c, s, out, gatt_discover_characteristics(&c, 1, 0xFFFF, out));

    auto chars = r.of(GATT_CHARACTERISTIC);
    ASSERT_EQ(chars.size(), 4u);
    EXPECT_EQ(chars[0].handle, 2);
    EXPECT_EQ(chars[0].value_handle, 3);
    EXPECT_TRUE(att_uuid_is(&chars[0].uuid, 0x2A00));
    EXPECT_EQ(chars[0].properties, GATT_PROP_READ);
    EXPECT_TRUE(att_uuid_equal(&chars[2].uuid, &vendor));
    EXPECT_EQ(chars[2].value_handle, 9);
    EXPECT_EQ(chars[2].properties, GATT_PROP_WRITE | GATT_PROP_NOTIFY);
    EXPECT_TRUE(att_uuid_is(&chars[3].uuid, 0x2A19));
    EXPECT_EQ(chars[3].value_handle, 13);
    EXPECT_EQ(r.last().error, 0);

    r = Recorder();
    run(&c, s, out, gatt_discover_descriptors(&c, 14, 0xFFFF, out));
    auto descriptors = r.of(GATT_DESCRIPTOR);
    ASSERT_EQ(descriptors.size(), 2u);
    EXPECT_EQ(descriptors[0].handle, 14);
    EXPECT_TRUE(att_uuid_is(&descriptors[0].uuid, GATT_UUID_CCC));
    EXPECT_TRUE(att_uuid_is(&descriptors[1].uuid, 0x2904));

    // A range ending on its last handle needs no more requests; an empty range none at all.
    r = Recorder();
    EXPECT_EQ(run(&c, s, out, gatt_discover_descriptors(&c, 10, 10, out)), 1);
    ASSERT_EQ(r.of(GATT_DESCRIPTOR).size(), 1u);
    r = Recorder();
    EXPECT_EQ(gatt_discover_descriptors(&c, 11, 10, out), 0u);
    ASSERT_EQ(r.events.size(), 1u);
    EXPECT_EQ(r.last().type, GATT_DONE);
    EXPECT_FALSE(gatt_busy(&c));
}

TEST(BluetoothGatt, ReadLongValues)
{
    GattServer  s;
    gatt_client c;
    Recorder    r;
    uint8_t     out[ATT_MTU_MAX];
    uint8_t     buffer[ATT_VALUE_MAX];

    s.service(0x1812);
    bytes value(63);
    for(size_t i = 0; i < value.size(); i++) value[i] = (uint8_t)(i * 7);
    uint16_t handle = s.characteristic(0x2A4B, GATT_PROP_READ, value);
    uint16_t exact  = s.characteristic(0x2A4B, GATT_PROP_READ, bytes(44, 0x5A));

    gatt_init(&c, 23, Recorder::callback, &r);
    EXPECT_EQ(run(&c, s, out, gatt_read(&c, handle, buffer, sizeof(buffer), out)), 3);
    ASSERT_EQ(r.of(GATT_VALUE).size(), 1u);
    EXPECT_EQ(r.values[0], value);
    EXPECT_EQ(s.log[1], (bytes{0x0C, (uint8_t)handle, 0x00, 22, 0x00}));
    EXPECT_EQ(s.log[2], (bytes{0x0C, (uint8_t)handle, 0x00, 44, 0x00}));

    // A value of exactly two parts: the third Read Blob comes back empty, or with Attribute Not Long.
    for(bool not_long : {false, true})
    {
        r          = Recorder();
        s.not_long = not_long;
        EXPECT_EQ(run(&c, s, out, gatt_read(&c, exact, buffer, sizeof(buffer), out)), 3);
        ASSERT_EQ(r.of(GATT_VALUE).size(), 1u);
        EXPECT_EQ(r.of(GATT_VALUE)[0].length, 44u);
        EXPECT_EQ(r.last().error, 0);
    }

    // A buffer too short.
    r = Recorder();
    run(&c, s, out, gatt_read(&c, handle, buffer, 30, out));
    EXPECT_EQ(r.of(GATT_VALUE).size(), 0u);
    EXPECT_EQ(r.last().error, GATT_ERROR_TOO_LONG);

    // An attribute that needs authentication tells so.
    s.find(handle)->authenticated = true;
    r                             = Recorder();
    run(&c, s, out, gatt_read(&c, handle, buffer, sizeof(buffer), out));
    EXPECT_EQ(r.last().error, ATT_ERROR_INSUFFICIENT_AUTHENTICATION);

    // With a larger MTU, one read.
    s.find(handle)->authenticated = false;
    s.server_mtu                  = 100;
    gatt_init(&c, 100, Recorder::callback, &r);
    run(&c, s, out, gatt_exchange_mtu(&c, out));
    size_t before = s.log.size();
    r             = Recorder();
    run(&c, s, out, gatt_read(&c, handle, buffer, sizeof(buffer), out));
    EXPECT_EQ(s.log.size() - before, 1u);
    EXPECT_EQ(r.values[0], value);
}

TEST(BluetoothGatt, WritesAndNotifications)
{
    GattServer  s = sample();
    gatt_client c;
    Recorder    r;
    uint8_t     out[ATT_MTU_MAX];

    gatt_init(&c, 23, Recorder::callback, &r);

    // Notifications on through the CCC descriptor.
    size_t n = gatt_configure(&c, 14, GATT_CCC_NOTIFY, out);
    EXPECT_EQ(bytes(out, out + n), (bytes{0x12, 0x0E, 0x00, 0x01, 0x00}));
    run(&c, s, out, n);
    EXPECT_EQ(s.find(14)->value, (bytes{0x01, 0x00}));
    EXPECT_EQ(r.last().procedure, GATT_WRITE);
    EXPECT_EQ(r.last().error, 0);

    // A write too long for one request is refused; a long write takes it.
    bytes long_value(50);
    for(size_t i = 0; i < long_value.size(); i++) long_value[i] = (uint8_t)(0xA0 + i);
    EXPECT_EQ(gatt_write(&c, 9, long_value.data(), long_value.size(), out), 0u);
    r = Recorder();
    run(&c, s, out, gatt_write_long(&c, 9, long_value.data(), long_value.size(), out));
    EXPECT_EQ(s.find(9)->value, long_value);
    EXPECT_EQ(r.last().procedure, GATT_WRITE_LONG);
    EXPECT_EQ(r.last().error, 0);
    // Parts of 18 bytes, then the execution.
    ASSERT_GE(s.log.size(), 4u);
    EXPECT_EQ(s.log[s.log.size() - 1], (bytes{0x18, 0x01}));

    // An echo that differs cancels the queue.
    s.corrupt_prepare = true;
    r                 = Recorder();
    bytes other(30, 0x11);
    run(&c, s, out, gatt_write_long(&c, 9, other.data(), other.size(), out));
    EXPECT_EQ(r.last().error, GATT_ERROR_MISMATCH);
    EXPECT_EQ(s.log.back(), (bytes{0x18, 0x00}));
    EXPECT_EQ(s.find(9)->value, long_value);

    // A notification is reported; an indication is reported and confirmed.
    r              = Recorder();
    bytes notified = s.notify(ATT_HANDLE_VALUE_NTF, 13, {42});
    EXPECT_EQ(gatt_receive(&c, notified.data(), notified.size(), out), 0u);
    ASSERT_EQ(r.events.size(), 1u);
    EXPECT_EQ(r.events[0].type, GATT_NOTIFICATION);
    EXPECT_EQ(r.events[0].handle, 13);
    EXPECT_EQ(r.values[0], bytes{42});
    bytes indicated = s.notify(ATT_HANDLE_VALUE_IND, 9, {1, 2, 3});
    n               = gatt_receive(&c, indicated.data(), indicated.size(), out);
    EXPECT_EQ(bytes(out, out + n), bytes{0x1E});
    EXPECT_EQ(r.events[1].type, GATT_INDICATION);

    // A Write Command waits for nothing.
    const uint8_t mode = 1;
    n                  = gatt_write_command(&c, 3, &mode, 1, out);
    EXPECT_EQ(bytes(out, out + n), (bytes{0x52, 0x03, 0x00, 0x01}));
    EXPECT_FALSE(gatt_busy(&c));
}

TEST(BluetoothGatt, ServesTheServersClient)
{
    gatt_client c;
    Recorder    r;
    uint8_t     out[ATT_MTU_MAX];
    size_t      n;

    gatt_init(&c, 64, Recorder::callback, &r);

    const uint8_t mtu[] = {0x02, 0x40, 0x00};
    n                   = gatt_receive(&c, mtu, sizeof(mtu), out);
    EXPECT_EQ(bytes(out, out + n), (bytes{0x03, 0x40, 0x00}));
    EXPECT_EQ(c.mtu, 64);

    const uint8_t groups[] = {0x10, 0x01, 0x00, 0xFF, 0xFF, 0x00, 0x28};
    n                      = gatt_receive(&c, groups, sizeof(groups), out);
    EXPECT_EQ(bytes(out, out + n), (bytes{0x01, 0x10, 0x01, 0x00, 0x0A}));

    const uint8_t read[] = {0x0A, 0x03, 0x00};
    n                    = gatt_receive(&c, read, sizeof(read), out);
    EXPECT_EQ(bytes(out, out + n), (bytes{0x01, 0x0A, 0x03, 0x00, 0x01}));

    // A response with nothing asked is passed over.
    const uint8_t stray[] = {0x13};
    EXPECT_EQ(gatt_receive(&c, stray, sizeof(stray), out), 0u);
    EXPECT_TRUE(r.events.empty());
}

TEST(BluetoothGatt, WrongAnswers)
{
    gatt_client c;
    Recorder    r;
    uint8_t     out[ATT_MTU_MAX];

    gatt_init(&c, 23, Recorder::callback, &r);

    // Another response than the one asked for.
    gatt_discover_services(&c, out);
    const uint8_t write_rsp[] = {0x13};
    EXPECT_EQ(gatt_receive(&c, write_rsp, sizeof(write_rsp), out), 0u);
    EXPECT_EQ(r.last().error, GATT_ERROR_PROTOCOL);
    EXPECT_FALSE(gatt_busy(&c));

    // A malformed response.
    gatt_discover_services(&c, out);
    const uint8_t cut[] = {0x11, 0x06, 0x01, 0x00};
    EXPECT_EQ(gatt_receive(&c, cut, sizeof(cut), out), 0u);
    EXPECT_EQ(r.last().error, GATT_ERROR_PROTOCOL);

    // A service whose end comes before its start, and one that does not move the discovery forward.
    gatt_discover_services(&c, out);
    const uint8_t backwards[] = {0x11, 0x06, 0x05, 0x00, 0x04, 0x00, 0x00, 0x18};
    gatt_receive(&c, backwards, sizeof(backwards), out);
    EXPECT_EQ(r.last().error, GATT_ERROR_PROTOCOL);
    gatt_discover_services(&c, out);
    const uint8_t first[] = {0x11, 0x06, 0x01, 0x00, 0x05, 0x00, 0x00, 0x18};
    ASSERT_GT(gatt_receive(&c, first, sizeof(first), out), 0u);
    EXPECT_EQ(gatt_receive(&c, first, sizeof(first), out), 0u);
    EXPECT_EQ(r.last().error, GATT_ERROR_PROTOCOL);

    // A characteristic outside the range asked.
    gatt_discover_characteristics(&c, 0x10, 0x20, out);
    const uint8_t outside[] = {0x09, 0x07, 0x30, 0x00, 0x02, 0x31, 0x00, 0x00, 0x2A};
    gatt_receive(&c, outside, sizeof(outside), out);
    EXPECT_EQ(r.last().error, GATT_ERROR_PROTOCOL);

    // An error for another request, and an error that ends a read.
    gatt_read(&c, 3, out + 100, 10, out);
    const uint8_t other_error[] = {0x01, 0x08, 0x03, 0x00, 0x0A};
    gatt_receive(&c, other_error, sizeof(other_error), out);
    EXPECT_EQ(r.last().error, GATT_ERROR_PROTOCOL);
    uint8_t buffer[10];
    gatt_read(&c, 3, buffer, sizeof(buffer), out);
    const uint8_t denied[] = {0x01, 0x0A, 0x03, 0x00, 0x02};
    gatt_receive(&c, denied, sizeof(denied), out);
    EXPECT_EQ(r.last().error, ATT_ERROR_READ_NOT_PERMITTED);

    // One procedure at a time, and a timeout.
    EXPECT_GT(gatt_discover_services(&c, out), 0u);
    EXPECT_EQ(gatt_read(&c, 3, buffer, sizeof(buffer), out), 0u);
    gatt_abort(&c);
    EXPECT_EQ(r.last().error, GATT_ERROR_TIMEOUT);
    EXPECT_FALSE(gatt_busy(&c));
}