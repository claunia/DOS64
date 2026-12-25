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
 * @file hogp_tests.cpp
 * @brief Unit tests for HID over GATT's report host (drivers/bluetooth/hogp.c) against a keyboard's attribute table
 * laid out as the HID over GATT Profile 1.0 and the HID Service 1.0 describe one: the services, the Report Map read
 * long, the reports with their references, HID Information, the Protocol Mode, the battery, notifications enabled,
 * and the reports then handed to USB's HID code.
 */

#include <gtest/gtest.h>

#include <usb/hid.h>
#include <usb/hidjoy.h>

#include <tuple>

#include "gatt_server.h"
#include "hogp.h"
#include "vectors.h"

using test::bytes;
using test::GattServer;

namespace
{
struct Reports
{
    std::vector<std::tuple<uint8_t, uint8_t, bytes>> got;

    static void callback(void *context, uint8_t kind, uint8_t id, const uint8_t *data, size_t length)
    { static_cast<Reports *>(context)->got.emplace_back(kind, id, bytes(data, data + length)); }
};

struct Keyboard
{
    GattServer s;
    uint16_t   battery_level, battery_ccc, report_map, input, input_ccc, output, protocol_mode, boot_input;

    Keyboard()
    {
        s.service(0x1800);
        s.characteristic(0x2A00, GATT_PROP_READ, {'K', 'e', 'y', 'b', 'o', 'a', 'r', 'd'});
        s.service(0x1801);
        s.service(HOGP_UUID_BATTERY_SERVICE);
        battery_level = s.characteristic(HOGP_UUID_BATTERY_LEVEL, GATT_PROP_READ | GATT_PROP_NOTIFY, {87});
        battery_ccc   = s.add(GATT_UUID_CCC, {0, 0});
        s.service(HOGP_UUID_HID_SERVICE);
        // HID 1.11, no country, normally connectable.
        s.characteristic(HOGP_UUID_HID_INFORMATION, GATT_PROP_READ, {0x11, 0x01, 0x00, 0x02});
        report_map = s.characteristic(HOGP_UUID_REPORT_MAP, GATT_PROP_READ, test::keyboard_descriptor);
        s.add(HOGP_UUID_EXTERNAL_REFERENCE, {0x19, 0x2A});
        input     = s.characteristic(HOGP_UUID_REPORT, GATT_PROP_READ | GATT_PROP_NOTIFY, bytes(8, 0));
        input_ccc = s.add(GATT_UUID_CCC, {0, 0});
        s.add(HOGP_UUID_REPORT_REFERENCE, {0x01, HOGP_REPORT_INPUT});
        output =
            s.characteristic(HOGP_UUID_REPORT, GATT_PROP_READ | GATT_PROP_WRITE | GATT_PROP_WRITE_NO_RESPONSE, {0});
        s.add(HOGP_UUID_REPORT_REFERENCE, {0x01, HOGP_REPORT_OUTPUT});
        protocol_mode = s.characteristic(HOGP_UUID_PROTOCOL_MODE, GATT_PROP_READ | GATT_PROP_WRITE_NO_RESPONSE,
                                         {HOGP_PROTOCOL_BOOT});
        s.characteristic(HOGP_UUID_HID_CONTROL_POINT, GATT_PROP_WRITE_NO_RESPONSE, {0});
        boot_input = s.characteristic(HOGP_UUID_BOOT_KEYBOARD_INPUT, GATT_PROP_READ | GATT_PROP_NOTIFY, bytes(8, 0));
        s.add(GATT_UUID_CCC, {0, 0});
        s.characteristic(HOGP_UUID_BOOT_KEYBOARD_OUTPUT, GATT_PROP_READ | GATT_PROP_WRITE | GATT_PROP_WRITE_NO_RESPONSE,
                         {0});
    }
};

/// Drives the setup to its end: the PDUs sent.
int drive(hogp *h, GattServer &s, uint8_t *out)
{
    size_t n     = hogp_start(h, out);
    int    count = 0;

    while(n && count++ < 1000)
    {
        bytes rsp = s.receive(out, n);

        if(rsp.empty())
        {
            n = hogp_poll(h, out);
            continue;
        }

        n = hogp_receive(h, rsp.data(), rsp.size(), out);
    }

    return count;
}

size_t reads_of(const GattServer &s, uint16_t handle)
{
    size_t n = 0;

    for(const bytes &pdu : s.log)
        if((pdu[0] == ATT_READ_REQ || pdu[0] == ATT_READ_BLOB_REQ) && (pdu[1] | pdu[2] << 8) == handle) n++;

    return n;
}
}  // namespace

TEST(BluetoothHogp, Keyboard)
{
    Keyboard k;
    hogp     h;
    Reports  reports;
    uint8_t  map[512];
    uint8_t  out[ATT_MTU_MAX];

    hogp_init(&h, map, sizeof(map), 23, Reports::callback, &reports);
    drive(&h, k.s, out);

    ASSERT_TRUE(hogp_ready(&h)) << (int)hogp_error(&h);
    EXPECT_EQ(h.hid_start, 9);
    EXPECT_EQ(h.hid_end, 0xFFFF);
    EXPECT_EQ(h.battery_start, 5);
    EXPECT_EQ(h.battery_end, 8);

    // The Report Map, 65 bytes, in three reads at the default MTU.
    ASSERT_EQ(h.map_length, test::keyboard_descriptor.size());
    EXPECT_EQ(bytes(map, map + h.map_length), test::keyboard_descriptor);
    EXPECT_EQ(reads_of(k.s, k.report_map), 3u);
    EXPECT_TRUE(h.external_reference);

    ASSERT_EQ(h.report_count, 2);
    EXPECT_EQ(h.reports[0].handle, k.input);
    EXPECT_EQ(h.reports[0].ccc, k.input_ccc);
    EXPECT_EQ(h.reports[0].id, 1);
    EXPECT_EQ(h.reports[0].type, HOGP_REPORT_INPUT);
    EXPECT_EQ(h.reports[1].handle, k.output);
    EXPECT_EQ(h.reports[1].ccc, 0);
    EXPECT_EQ(h.reports[1].type, HOGP_REPORT_OUTPUT);

    EXPECT_EQ(h.bcd_hid, 0x0111);
    EXPECT_EQ(h.hid_flags, 2);
    EXPECT_EQ(h.boot_keyboard_input, k.boot_input);
    EXPECT_NE(h.boot_keyboard_input_ccc, 0);
    EXPECT_NE(h.boot_keyboard_output, 0);
    EXPECT_NE(h.control_point, 0);
    EXPECT_TRUE(h.has_battery);
    EXPECT_EQ(h.battery_level, 87);

    // The level read is reported as the notified ones are.
    ASSERT_EQ(reports.got.size(), 1u);
    EXPECT_EQ(std::get<0>(reports.got[0]), HOGP_BATTERY);
    EXPECT_EQ(std::get<2>(reports.got[0]), bytes{87});
    reports.got.clear();

    // Found in the boot protocol, it was put in the report protocol with a Write Command; notifications are on for
    // the input report and the battery, and not for the boot report.
    EXPECT_TRUE(h.has_protocol_mode);
    EXPECT_EQ(k.s.find(k.protocol_mode)->value, bytes{HOGP_PROTOCOL_REPORT});
    EXPECT_EQ(k.s.find(k.input_ccc)->value, (bytes{0x01, 0x00}));
    EXPECT_EQ(k.s.find(k.battery_ccc)->value, (bytes{0x01, 0x00}));
    EXPECT_EQ(k.s.find(h.boot_keyboard_input_ccc)->value, (bytes{0x00, 0x00}));

    // A key: A pressed, as a notification of the input report.
    bytes pressed = k.s.notify(ATT_HANDLE_VALUE_NTF, k.input, {0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00});
    EXPECT_EQ(hogp_receive(&h, pressed.data(), pressed.size(), out), 0u);
    ASSERT_EQ(reports.got.size(), 1u);
    EXPECT_EQ(std::get<0>(reports.got[0]), HOGP_INPUT);
    EXPECT_EQ(std::get<1>(reports.got[0]), 1);

    // USB's HID code takes it with its ID first, as the map has IDs.
    const bytes &data = std::get<2>(reports.got[0]);
    uint8_t      usb[16];
    size_t       n = hogp_usb_report(1, data.data(), data.size(), usb, sizeof(usb));
    ASSERT_EQ(n, 9u);
    EXPECT_EQ(usb[0], 1);
    EXPECT_TRUE(usb_hid_has_application(map, h.map_length, USB_HID_USAGE_KEYBOARD));

    struct Walk
    { std::vector<usb_hid_input> inputs; } walk;

    bool ids = false;
    usb_hid_walk_inputs(
        map, h.map_length, [](const usb_hid_input *input, void *context)
        { static_cast<Walk *>(context)->inputs.push_back(*input); }, &walk, &ids);
    EXPECT_TRUE(ids);
    // The keys' array starts after the modifiers' byte and the reserved byte.
    bool found = false;
    for(const usb_hid_input &input : walk.inputs)
        if(input.usage == USB_HID_USAGE(0x07, 0x00) && !(input.flags & 2))
        {
            EXPECT_EQ(input.field.report_id, 1);
            EXPECT_EQ(input.field.offset, 16);
            EXPECT_EQ(usb_hid_field_value(&input.field, usb + 1, n - 1), 0x04);
            found = true;
            break;
        }
    EXPECT_TRUE(found);

    uint8_t              before[8] = {};
    std::vector<uint8_t> keys;
    usb_hid_keyboard_changes(
        before, data.data(),
        [](uint8_t key, bool, void *context) { static_cast<std::vector<uint8_t> *>(context)->push_back(key); }, &keys);
    EXPECT_EQ(keys, std::vector<uint8_t>{0x1E});

    // The battery's level, notified.
    bytes level = k.s.notify(ATT_HANDLE_VALUE_NTF, k.battery_level, {50});
    hogp_receive(&h, level.data(), level.size(), out);
    ASSERT_EQ(reports.got.size(), 2u);
    EXPECT_EQ(std::get<0>(reports.got[1]), HOGP_BATTERY);
    EXPECT_EQ(h.battery_level, 50);

    // A notification of a handle it does not know is passed over.
    bytes other = k.s.notify(ATT_HANDLE_VALUE_NTF, k.output, {1});
    hogp_receive(&h, other.data(), other.size(), out);
    EXPECT_EQ(reports.got.size(), 2u);
}

TEST(BluetoothHogp, LargerMtu)
{
    Keyboard k;
    hogp     h;
    uint8_t  map[512];
    uint8_t  out[ATT_MTU_MAX];

    k.s.server_mtu = 247;
    hogp_init(&h, map, sizeof(map), 185, nullptr, nullptr);
    drive(&h, k.s, out);
    ASSERT_TRUE(hogp_ready(&h));
    EXPECT_EQ(h.gatt.mtu, 185);
    EXPECT_EQ(reads_of(k.s, k.report_map), 1u);
    EXPECT_EQ(h.map_length, test::keyboard_descriptor.size());
}

TEST(BluetoothHogp, NeedsPairingFirst)
{
    Keyboard k;
    hogp     h;
    uint8_t  map[512];
    uint8_t  out[ATT_MTU_MAX];

    // The Report Map is read only on an encrypted, authenticated link.
    k.s.find(k.report_map)->authenticated = true;
    hogp_init(&h, map, sizeof(map), 23, nullptr, nullptr);
    drive(&h, k.s, out);
    EXPECT_TRUE(hogp_failed(&h));
    EXPECT_EQ(hogp_error(&h), ATT_ERROR_INSUFFICIENT_AUTHENTICATION);

    // Once paired, it is set up from the start.
    k.s.encrypted = true;
    hogp_init(&h, map, sizeof(map), 23, nullptr, nullptr);
    drive(&h, k.s, out);
    EXPECT_TRUE(hogp_ready(&h));
}

TEST(BluetoothHogp, OptionalPartsMissing)
{
    // A mouse with only its HID service: no battery, no Protocol Mode, a Report Map that needs no blob.
    GattServer s;
    hogp       h;
    uint8_t    map[512];
    uint8_t    out[ATT_MTU_MAX];

    s.service(HOGP_UUID_HID_SERVICE);
    s.characteristic(HOGP_UUID_REPORT_MAP, GATT_PROP_READ, test::mouse_descriptor);
    uint16_t input = s.characteristic(HOGP_UUID_REPORT, GATT_PROP_READ | GATT_PROP_NOTIFY, bytes(3, 0));
    uint16_t ccc   = s.add(GATT_UUID_CCC, {0, 0});
    s.add(HOGP_UUID_REPORT_REFERENCE, {0x02, HOGP_REPORT_INPUT});

    hogp_init(&h, map, sizeof(map), 23, nullptr, nullptr);
    drive(&h, s, out);
    ASSERT_TRUE(hogp_ready(&h));
    EXPECT_FALSE(h.has_battery);
    EXPECT_FALSE(h.has_protocol_mode);
    EXPECT_EQ(h.reports[0].handle, input);
    EXPECT_EQ(h.reports[0].id, 2);
    EXPECT_EQ(s.find(ccc)->value, (bytes{0x01, 0x00}));

    usb_hid_pointer pointer;
    EXPECT_TRUE(usb_hid_parse_pointer(map, h.map_length, &pointer));
}

TEST(BluetoothHogp, Failures)
{
    hogp    h;
    uint8_t map[512];
    uint8_t out[ATT_MTU_MAX];

    // No HID service.
    GattServer none;
    none.service(0x1800);
    none.characteristic(0x2A00, GATT_PROP_READ, {'X'});
    hogp_init(&h, map, sizeof(map), 23, nullptr, nullptr);
    drive(&h, none, out);
    EXPECT_TRUE(hogp_failed(&h));
    EXPECT_EQ(hogp_error(&h), HOGP_ERROR_NO_HID);

    // A HID service without a Report Map.
    GattServer no_map;
    no_map.service(HOGP_UUID_HID_SERVICE);
    no_map.characteristic(HOGP_UUID_HID_INFORMATION, GATT_PROP_READ, {0x11, 0x01, 0x00, 0x00});
    hogp_init(&h, map, sizeof(map), 23, nullptr, nullptr);
    drive(&h, no_map, out);
    EXPECT_TRUE(hogp_failed(&h));
    EXPECT_EQ(hogp_error(&h), HOGP_ERROR_NO_MAP);

    // A Report Map longer than the buffer.
    Keyboard k;
    hogp_init(&h, map, 40, 23, nullptr, nullptr);
    drive(&h, k.s, out);
    EXPECT_TRUE(hogp_failed(&h));
    EXPECT_EQ(hogp_error(&h), GATT_ERROR_TOO_LONG);

    // A device that stops answering.
    Keyboard quiet;
    hogp_init(&h, map, sizeof(map), 23, nullptr, nullptr);
    ASSERT_GT(hogp_start(&h, out), 0u);
    hogp_abort(&h);
    EXPECT_TRUE(hogp_failed(&h));
    EXPECT_EQ(hogp_error(&h), GATT_ERROR_TIMEOUT);
    EXPECT_EQ(hogp_start(&h, out), 0u);
}

TEST(BluetoothHogp, BatteryWithoutHid)
{
    // Headphones: no HID service, a Battery Service whose level is read and notified.
    GattServer s;
    hogp       h;
    Reports    reports;
    uint8_t    map[512];
    uint8_t    out[ATT_MTU_MAX];

    s.service(0x1800);
    s.characteristic(0x2A00, GATT_PROP_READ, {'H'});
    s.service(HOGP_UUID_BATTERY_SERVICE);
    uint16_t level = s.characteristic(HOGP_UUID_BATTERY_LEVEL, GATT_PROP_READ | GATT_PROP_NOTIFY, {64});
    uint16_t ccc   = s.add(GATT_UUID_CCC, {0, 0});

    hogp_init(&h, map, sizeof(map), 23, Reports::callback, &reports);
    drive(&h, s, out);
    EXPECT_TRUE(hogp_failed(&h));
    EXPECT_EQ(hogp_error(&h), HOGP_ERROR_NO_HID);
    EXPECT_TRUE(h.battery_only);
    EXPECT_EQ(reads_of(s, level), 1u);
    EXPECT_EQ(s.find(ccc)->value, (bytes{0x01, 0x00}));
    ASSERT_EQ(reports.got.size(), 1u);
    EXPECT_EQ(std::get<0>(reports.got[0]), HOGP_BATTERY);
    EXPECT_EQ(std::get<2>(reports.got[0]), bytes{64});

    // Later levels come as notifications, the set-up having ended.
    bytes notified = s.notify(ATT_HANDLE_VALUE_NTF, level, {63});
    hogp_receive(&h, notified.data(), notified.size(), out);
    ASSERT_EQ(reports.got.size(), 2u);
    EXPECT_EQ(std::get<2>(reports.got[1]), bytes{63});
    EXPECT_EQ(h.battery_level, 63);
}

TEST(BluetoothHogp, BatteryWithoutNotifications)
{
    // A level that can only be read: no notifications to enable.
    GattServer s;
    hogp       h;
    Reports    reports;
    uint8_t    map[512];
    uint8_t    out[ATT_MTU_MAX];

    s.service(HOGP_UUID_BATTERY_SERVICE);
    s.characteristic(HOGP_UUID_BATTERY_LEVEL, GATT_PROP_READ, {12});

    hogp_init(&h, map, sizeof(map), 23, Reports::callback, &reports);
    drive(&h, s, out);
    EXPECT_TRUE(hogp_failed(&h));
    EXPECT_EQ(hogp_error(&h), HOGP_ERROR_NO_HID);
    EXPECT_EQ(h.battery_ccc, 0);
    ASSERT_EQ(reports.got.size(), 1u);
    EXPECT_EQ(std::get<2>(reports.got[0]), bytes{12});
}