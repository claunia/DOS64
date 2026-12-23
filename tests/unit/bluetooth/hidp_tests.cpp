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
 * @file hidp_tests.cpp
 * @brief Unit tests for HIDP (drivers/bluetooth/hidp.c): its messages' bytes as the HID profile 1.1.1 lays them out,
 * and input reports handed to USB's HID code (lib/usb): a DualShock 4's, from a published capture, and the boot
 * keyboard's and boot mouse's.
 */

#include <gtest/gtest.h>

#include <usb/hid.h>
#include <usb/hidjoy.h>

#include <utility>
#include <vector>

#include "hidp.h"
#include "vectors.h"

namespace
{
using bytes = std::vector<uint8_t>;

bytes message(const uint8_t *out, size_t n) { return bytes(out, out + n); }
}  // namespace

TEST(BluetoothHidp, Messages)
{
    uint8_t out[64];

    EXPECT_EQ(message(out, hidp_handshake(out, HIDP_SUCCESSFUL)), bytes{0x00});
    EXPECT_EQ(message(out, hidp_handshake(out, HIDP_ERR_INVALID_REPORT_ID)), bytes{0x02});
    EXPECT_EQ(message(out, hidp_control(out, HIDP_CONTROL_VIRTUAL_CABLE_UNPLUG)), bytes{0x15});
    EXPECT_EQ(message(out, hidp_get_protocol(out)), bytes{0x60});
    EXPECT_EQ(message(out, hidp_set_protocol(out, HIDP_PROTOCOL_BOOT)), bytes{0x70});
    EXPECT_EQ(message(out, hidp_set_protocol(out, HIDP_PROTOCOL_REPORT)), bytes{0x71});
    EXPECT_EQ(message(out, hidp_get_report(out, HIDP_REPORT_INPUT, 0, 0)), bytes{0x41});
    EXPECT_EQ(message(out, hidp_get_report(out, HIDP_REPORT_FEATURE, 0x05, 0x0040)), (bytes{0x4B, 0x05, 0x40, 0x00}));

    // The keyboard's LEDs: Caps Lock, as SET_REPORT on the control channel and as DATA on the interrupt channel.
    const uint8_t leds[] = {0x01, 0x02};
    EXPECT_EQ(message(out, hidp_report(out, sizeof(out), HIDP_SET_REPORT, HIDP_REPORT_OUTPUT, leds, 2)),
              (bytes{0x52, 0x01, 0x02}));
    EXPECT_EQ(message(out, hidp_report(out, sizeof(out), HIDP_DATA, HIDP_REPORT_OUTPUT, leds, 2)),
              (bytes{0xA2, 0x01, 0x02}));
    EXPECT_EQ(hidp_report(out, 2, HIDP_DATA, HIDP_REPORT_OUTPUT, leds, 2), 0u);
}

TEST(BluetoothHidp, Parsed)
{
    hidp_message m;

    const uint8_t handshake[] = {0x03};
    ASSERT_TRUE(hidp_parse(handshake, 1, false, &m));
    EXPECT_EQ(m.type, HIDP_HANDSHAKE);
    EXPECT_EQ(m.parameter, HIDP_ERR_UNSUPPORTED_REQUEST);

    const uint8_t unplug[] = {0x15};
    ASSERT_TRUE(hidp_parse(unplug, 1, false, &m));
    EXPECT_EQ(m.type, HIDP_HID_CONTROL);
    EXPECT_EQ(m.parameter, HIDP_CONTROL_VIRTUAL_CABLE_UNPLUG);

    // GET_REPORT with and without report IDs and a BufferSize.
    const uint8_t get[] = {0x4B, 0x05, 0x40, 0x00};
    ASSERT_TRUE(hidp_parse(get, sizeof(get), true, &m));
    EXPECT_EQ(m.report_type, HIDP_REPORT_FEATURE);
    EXPECT_EQ(m.report_id, 5);
    EXPECT_EQ(m.buffer_size, 0x40);
    ASSERT_TRUE(hidp_parse(get, 3, false, &m));
    EXPECT_EQ(m.report_id, 0);
    EXPECT_EQ(m.buffer_size, 0x0005 | 0x4000);
    EXPECT_FALSE(hidp_parse(get, 3, true, &m));

    // GET_PROTOCOL's answer is DATA of type Other with the protocol.
    const uint8_t protocol[] = {0xA0, 0x01};
    ASSERT_TRUE(hidp_parse(protocol, sizeof(protocol), false, &m));
    EXPECT_EQ(m.type, HIDP_DATA);
    EXPECT_EQ(m.report_type, HIDP_REPORT_OTHER);
    ASSERT_EQ(m.length, 1u);
    EXPECT_EQ(m.data[0], HIDP_PROTOCOL_REPORT);
    const uint8_t *report;
    size_t         length;
    EXPECT_FALSE(hidp_input_report(&m, &report, &length));

    // Reserved types, and messages too short.
    const uint8_t reserved[] = {0x20, 0x30, 0xC0, 0xD0, 0xE0, 0xF0};
    for(uint8_t r : reserved) EXPECT_FALSE(hidp_parse(&r, 1, false, &m)) << std::hex << (int)r;
    EXPECT_FALSE(hidp_parse(reserved, 0, false, &m));
    const uint8_t idle[] = {0x90};
    EXPECT_FALSE(hidp_parse(idle, 1, false, &m));
}

TEST(BluetoothHidp, DualShock4Report)
{
    usb_hid_joystick j;
    hidp_message     m;
    const uint8_t   *report;
    size_t           length;

    ASSERT_TRUE(usb_hid_parse_joystick(test::ds4_descriptor.data(), test::ds4_descriptor.size(), &j));
    EXPECT_EQ(j.application, USB_HID_USAGE_GAMEPAD);
    EXPECT_TRUE(j.report_ids);
    EXPECT_EQ(j.report_id, 1);
    EXPECT_EQ(j.button_count, 14);
    EXPECT_EQ(j.hat_count, 1);
    ASSERT_EQ(j.axis_count, 6);

    auto axis = [&](const usb_hid_joystick_report &r, uint16_t usage)
    {
        for(int i = 0; i < j.axis_count; i++)
            if(j.axis_usages[i] == USB_HID_USAGE(0x01, usage)) return r.axes[i];

        return -1;
    };

    // The first report: the left stick centred, the right one a little left; no hat, no button.
    ASSERT_TRUE(hidp_parse(test::ds4_report1.data(), test::ds4_report1.size(), false, &m));
    EXPECT_EQ(m.type, HIDP_DATA);
    ASSERT_TRUE(hidp_input_report(&m, &report, &length));
    ASSERT_EQ(length, 10u);

    usb_hid_joystick_report r;
    ASSERT_TRUE(usb_hid_decode_joystick(&j, report, length, &r));
    EXPECT_EQ(axis(r, 0x30), 0x80);
    EXPECT_EQ(axis(r, 0x31), 0x80);
    EXPECT_EQ(axis(r, 0x33), 0x7A);
    EXPECT_EQ(axis(r, 0x34), 0x81);
    EXPECT_EQ(r.hats[0], USB_HID_HAT_CENTERED);
    EXPECT_EQ(r.buttons, 0u);

    // The second: the left stick pushed fully left.
    ASSERT_TRUE(hidp_parse(test::ds4_report2.data(), test::ds4_report2.size(), false, &m));
    ASSERT_TRUE(hidp_input_report(&m, &report, &length));
    ASSERT_TRUE(usb_hid_decode_joystick(&j, report, length, &r));
    EXPECT_EQ(axis(r, 0x30), 0x00);
    EXPECT_EQ(axis(r, 0x31), 0x8B);
    EXPECT_EQ(axis(r, 0x33), 0x7B);
}

TEST(BluetoothHidp, BootReports)
{
    hidp_message   m;
    const uint8_t *report;
    size_t         length;

    // The boot keyboard: A pressed, then released.
    const uint8_t                         pressed[]  = {0xA1, 0x01, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00};
    const uint8_t                         released[] = {0xA1, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    uint8_t                               before[8]  = {};
    std::vector<std::pair<uint8_t, bool>> keys;
    auto                                  collect = [](uint8_t key, bool up, void *context)
    { static_cast<std::vector<std::pair<uint8_t, bool>> *>(context)->push_back({key, up}); };

    for(const uint8_t *msg : {pressed, released})
    {
        ASSERT_TRUE(hidp_parse(msg, sizeof(pressed), false, &m));
        ASSERT_EQ(hidp_boot_report(&m, &report, &length), HIDP_BOOT_KEYBOARD_ID);
        ASSERT_EQ(length, 8u);
        usb_hid_keyboard_changes(before, report, collect, &keys);
        std::copy(report, report + 8, before);
    }

    ASSERT_EQ(keys.size(), 2u);
    EXPECT_EQ(keys[0], std::make_pair(usb_hid_key(0x04, 0), false));
    EXPECT_EQ(keys[1], std::make_pair(usb_hid_key(0x04, 0), true));
    EXPECT_EQ(usb_hid_key(0x04, 0), 0x1E);

    // The keyboard's report descriptor, in the report protocol, is a keyboard's to USB's HID code too.
    EXPECT_TRUE(usb_hid_has_application(test::keyboard_descriptor.data(), test::keyboard_descriptor.size(),
                                        USB_HID_USAGE_KEYBOARD));

    // The boot mouse: the left button, 5 right and 5 up, decoded both ways.
    const uint8_t mouse[] = {0xA1, 0x02, 0x01, 0x05, 0xFB};
    ASSERT_TRUE(hidp_parse(mouse, sizeof(mouse), false, &m));
    ASSERT_EQ(hidp_boot_report(&m, &report, &length), HIDP_BOOT_MOUSE_ID);
    ASSERT_EQ(length, 3u);
    EXPECT_EQ(report[0], 0x01);
    EXPECT_EQ((int8_t)report[2], -5);

    usb_hid_pointer        pointer;
    usb_hid_pointer_report p;
    ASSERT_TRUE(usb_hid_parse_pointer(test::mouse_descriptor.data(), test::mouse_descriptor.size(), &pointer));
    ASSERT_TRUE(hidp_input_report(&m, &report, &length));
    ASSERT_TRUE(usb_hid_decode_pointer(&pointer, report, length, &p));
    EXPECT_EQ(p.x, 5);
    EXPECT_EQ(p.y, -5);
    EXPECT_EQ(p.buttons, 1u);

    // A keyboard report cut short is no boot report.
    ASSERT_TRUE(hidp_parse(pressed, 6, false, &m));
    EXPECT_EQ(hidp_boot_report(&m, &report, &length), 0);
}