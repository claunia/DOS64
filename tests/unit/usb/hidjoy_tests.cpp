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
 * @file hidjoy_tests.cpp
 * @brief Unit tests for lib/usb's joystick and gamepad report descriptors, with real gamepads' descriptors.
 */

#include <vector>

#include <gtest/gtest.h>

#include <usb/hidjoy.h>

#include "gamepads.h"

namespace
{

constexpr uint32_t desktop(uint32_t usage) { return USB_HID_USAGE(0x01, usage); }

// A mouse: no joystick in it.
const uint8_t mouse[] = {0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09, 0x19,
                         0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02,
                         0x95, 0x01, 0x75, 0x05, 0x81, 0x01, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15,
                         0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06, 0xC0, 0xC0};

// A two-axis joystick with signed axes, a throttle, a four-way hat and 4 buttons, without report IDs: X and Y of 8
// bits from -127 to 127, the throttle of 8 bits, the hat of 4 bits from 0 to 3, then the buttons and 4 bits of padding.
const uint8_t stick[] = {0x05, 0x01, 0x09, 0x04, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81,
                         0x25, 0x7F, 0x75, 0x08, 0x95, 0x02, 0x81, 0x02, 0xC0, 0x05, 0x02, 0x09, 0xBB, 0x15, 0x00, 0x26,
                         0xFF, 0x00, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02, 0x05, 0x01, 0x09, 0x39, 0x15, 0x00, 0x25, 0x03,
                         0x75, 0x04, 0x95, 0x01, 0x81, 0x42, 0x05, 0x09, 0x19, 0x01, 0x29, 0x04, 0x15, 0x00, 0x25, 0x01,
                         0x75, 0x01, 0x95, 0x04, 0x81, 0x02, 0x75, 0x04, 0x95, 0x01, 0x81, 0x01, 0xC0};

usb_hid_joystick parse(const uint8_t *descriptor, size_t length)
{
    usb_hid_joystick j;

    EXPECT_TRUE(usb_hid_parse_joystick(descriptor, length, &j));
    return j;
}

}  // namespace

TEST(HidJoystick, MouseIsNoJoystick)
{
    usb_hid_joystick j;

    EXPECT_FALSE(usb_hid_parse_joystick(mouse, sizeof(mouse), &j));
}

TEST(HidJoystick, WalkGivesApplicationAndUsages)
{
    std::vector<usb_hid_input> inputs;

    usb_hid_walk_inputs(
        stick, sizeof(stick), [](const usb_hid_input *in, void *context)
        { static_cast<std::vector<usb_hid_input> *>(context)->push_back(*in); }, &inputs, nullptr);

    ASSERT_EQ(inputs.size(), 9u);  // X, Y, the throttle, the hat, 4 buttons and the padding.
    EXPECT_EQ(inputs[0].usage, desktop(0x30));
    EXPECT_EQ(inputs[0].application, USB_HID_USAGE_JOYSTICK);
    EXPECT_EQ(inputs[2].usage, USB_HID_USAGE_THROTTLE);
    EXPECT_EQ(inputs[3].flags & 0x40, 0x40u);
    EXPECT_EQ(inputs[7].usage, USB_HID_USAGE_BUTTON(4));
    EXPECT_EQ(inputs[8].usage, 0u);
    EXPECT_EQ(inputs[8].field.offset, 32);
}

TEST(HidJoystick, SignedAxesFourWayHat)
{
    usb_hid_joystick j = parse(stick, sizeof(stick));

    EXPECT_EQ(j.application, USB_HID_USAGE_JOYSTICK);
    EXPECT_FALSE(j.report_ids);
    ASSERT_EQ(j.axis_count, 3);
    EXPECT_EQ(j.axis_usages[2], USB_HID_USAGE_THROTTLE);
    EXPECT_EQ(j.hat_count, 1);
    EXPECT_EQ(j.button_count, 4);

    // Left and down, the throttle full, the hat right, buttons 1 and 4.
    const uint8_t           report[] = {0x81, 0x7F, 0xFF, 0x01 | 0x90, 0x00};
    usb_hid_joystick_report r;

    ASSERT_TRUE(usb_hid_decode_joystick(&j, report, sizeof(report), &r));
    EXPECT_EQ(r.axes[0], -127);
    EXPECT_EQ(r.axes[1], 127);
    EXPECT_EQ(r.axes[2], 255);
    EXPECT_EQ(r.hats[0], 2);  // Right, of eight directions.
    EXPECT_EQ(r.buttons, 0x9u);

    // The hat's null state: centred.
    const uint8_t centred[] = {0, 0, 0, 0x0F, 0};

    ASSERT_TRUE(usb_hid_decode_joystick(&j, centred, sizeof(centred), &r));
    EXPECT_EQ(r.hats[0], USB_HID_HAT_CENTERED);
    EXPECT_EQ(r.buttons, 0u);
}

TEST(HidJoystick, DualShock4)
{
    usb_hid_joystick j = parse(gamepads::dualshock4, sizeof(gamepads::dualshock4));

    EXPECT_EQ(j.application, USB_HID_USAGE_GAMEPAD);
    EXPECT_TRUE(j.report_ids);
    EXPECT_EQ(j.report_id, 1);
    ASSERT_EQ(j.axis_count, 6);

    const uint32_t usages[]  = {desktop(0x30), desktop(0x31), desktop(0x32),
                                desktop(0x35), desktop(0x33), desktop(0x34)};
    const uint16_t offsets[] = {0, 8, 16, 24, 56, 64};

    for(int i = 0; i < 6; i++)
    {
        EXPECT_EQ(j.axis_usages[i], usages[i]) << i;
        EXPECT_EQ(j.axes[i].offset, offsets[i]) << i;
        EXPECT_EQ(j.axes[i].maximum, 255) << i;
    }

    EXPECT_EQ(j.hat_count, 1);
    EXPECT_EQ(j.hats[0].offset, 32);
    EXPECT_EQ(j.button_count, 14);
    EXPECT_EQ(j.buttons[0].offset, 36);

    // The left stick up, the hat right with Cross (button 2), L1 (button 5), L2 pressed fully.
    const uint8_t           report[] = {0x01, 0x80, 0x00, 0x80, 0x80, 0x02 | 0x20, 0x01, 0x00, 0xFF, 0x00};
    usb_hid_joystick_report r;

    ASSERT_TRUE(usb_hid_decode_joystick(&j, report, sizeof(report), &r));
    EXPECT_EQ(r.axes[0], 128);
    EXPECT_EQ(r.axes[1], 0);
    EXPECT_EQ(r.axes[4], 255);
    EXPECT_EQ(r.axes[5], 0);
    EXPECT_EQ(r.hats[0], 2);
    EXPECT_EQ(r.buttons, 0x12u);

    // The hat's 8 is centred; another report is not this one.
    const uint8_t centred[] = {0x01, 0x80, 0x80, 0x80, 0x80, 0x08, 0x00, 0x00, 0x00, 0x00};

    ASSERT_TRUE(usb_hid_decode_joystick(&j, centred, sizeof(centred), &r));
    EXPECT_EQ(r.hats[0], USB_HID_HAT_CENTERED);

    const uint8_t other[] = {0x05, 0x80};

    EXPECT_FALSE(usb_hid_decode_joystick(&j, other, sizeof(other), &r));
}

TEST(HidJoystick, DualSense)
{
    usb_hid_joystick j = parse(gamepads::dualsense, sizeof(gamepads::dualsense));

    EXPECT_EQ(j.application, USB_HID_USAGE_GAMEPAD);
    EXPECT_EQ(j.report_id, 1);
    ASSERT_EQ(j.axis_count, 6);
    EXPECT_EQ(j.axes[4].offset, 32);  // Rx, the left trigger, right after the sticks.
    EXPECT_EQ(j.hat_count, 1);
    EXPECT_EQ(j.hats[0].offset, 56);
    EXPECT_EQ(j.button_count, 15);
    EXPECT_EQ(j.buttons[0].offset, 60);
}

TEST(HidJoystick, SwitchPro)
{
    usb_hid_joystick j = parse(gamepads::switch_pro, sizeof(gamepads::switch_pro));

    // Four-byte usages for the axes, inside a physical collection.
    EXPECT_EQ(j.application, USB_HID_USAGE_JOYSTICK);
    EXPECT_EQ(j.report_id, 0x30);
    ASSERT_EQ(j.axis_count, 4);
    EXPECT_EQ(j.axis_usages[3], desktop(0x35));
    EXPECT_EQ(j.axes[0].offset, 16);
    EXPECT_EQ(j.axes[0].size, 16);
    EXPECT_EQ(j.axes[0].maximum, 65535);
    EXPECT_EQ(j.hats[0].offset, 80);
    ASSERT_EQ(j.button_count, 18);
    EXPECT_EQ(j.buttons[13].offset, 13);
    EXPECT_EQ(j.buttons[14].offset, 84);

    // X at its most, button 15, the hat up.
    uint8_t report[12] = {0x30};

    report[3]  = 0xFF;
    report[4]  = 0xFF;
    report[11] = 0x10;

    usb_hid_joystick_report r;

    ASSERT_TRUE(usb_hid_decode_joystick(&j, report, sizeof(report), &r));
    EXPECT_EQ(r.axes[0], 65535);
    EXPECT_EQ(r.hats[0], 0);
    EXPECT_EQ(r.buttons, 1u << 14);
}

TEST(HidJoystick, XboxOneBluetoothSimulationControls)
{
    usb_hid_joystick j = parse(gamepads::xbox_one_bluetooth, sizeof(gamepads::xbox_one_bluetooth));

    EXPECT_EQ(j.application, USB_HID_USAGE_GAMEPAD);
    ASSERT_EQ(j.axis_count, 6);
    EXPECT_EQ(j.axis_usages[4], USB_HID_USAGE_BRAKE);
    EXPECT_EQ(j.axis_usages[5], USB_HID_USAGE_ACCELERATOR);
    EXPECT_EQ(j.axes[4].size, 10);
    EXPECT_EQ(j.axes[4].maximum, 1023);
    EXPECT_EQ(j.hats[0].minimum, 1);
    EXPECT_EQ(j.button_count, 15);

    // The brake at its most, the hat's 1 (up) and 3 (right), A (button 1).
    uint8_t report[17] = {0x01};

    report[9]  = 0xFF;
    report[10] = 0x03;
    report[13] = 0x03;
    report[14] = 0x01;

    usb_hid_joystick_report r;

    ASSERT_TRUE(usb_hid_decode_joystick(&j, report, sizeof(report), &r));
    EXPECT_EQ(r.axes[4], 1023);
    EXPECT_EQ(r.hats[0], 2);
    EXPECT_EQ(r.buttons, 1u);

    report[13] = 0x00;  // Its null state.
    ASSERT_TRUE(usb_hid_decode_joystick(&j, report, sizeof(report), &r));
    EXPECT_EQ(r.hats[0], USB_HID_HAT_CENTERED);
}

// The firmware interface of VIA's hub 2109:8888, as a monitor's USB hub sent it: the boot keyboard's class, but only
// vendor reports in an application collection of Generic Desktop's usage 9.
static const uint8_t via_firmware[] = {0x05, 0x01, 0x09, 0x09, 0xA1, 0x01, 0x85, 0x01, 0x05, 0x29, 0x19, 0x00,
                                       0x29, 0xFF, 0x15, 0x00, 0x25, 0xFF, 0x95, 0x09, 0x75, 0x08, 0x91, 0x02,
                                       0x05, 0x29, 0x19, 0x00, 0x29, 0xFF, 0x15, 0x00, 0x25, 0xFF, 0x95, 0x3F,
                                       0x75, 0x08, 0x81, 0x32, 0x85, 0x02, 0x05, 0x30, 0x19, 0x00, 0x29, 0xFF,
                                       0x15, 0x00, 0x25, 0xFF, 0x95, 0x3F, 0x75, 0x08, 0x91, 0x02, 0xC0};

// The boot keyboard's report descriptor of the HID specification's appendix B.1.
static const uint8_t boot_keyboard[] = {0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15,
                                        0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02, 0x95, 0x01, 0x75, 0x08,
                                        0x81, 0x01, 0x95, 0x05, 0x75, 0x01, 0x05, 0x08, 0x19, 0x01, 0x29, 0x05, 0x91,
                                        0x02, 0x95, 0x01, 0x75, 0x03, 0x91, 0x01, 0x95, 0x06, 0x75, 0x08, 0x15, 0x00,
                                        0x25, 0x65, 0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00, 0xC0};

TEST(HidApplication, BootKeyboardHasKeys)
{
    EXPECT_TRUE(usb_hid_has_application(boot_keyboard, sizeof(boot_keyboard), USB_HID_USAGE_KEYBOARD));
    EXPECT_FALSE(usb_hid_has_application(boot_keyboard, sizeof(boot_keyboard), USB_HID_USAGE_KEYPAD));
}

TEST(HidApplication, ViaHubFirmwareHasNoKeys)
{
    EXPECT_FALSE(usb_hid_has_application(via_firmware, sizeof(via_firmware), USB_HID_USAGE_KEYBOARD));
    EXPECT_FALSE(usb_hid_has_application(via_firmware, sizeof(via_firmware), USB_HID_USAGE_KEYPAD));
    EXPECT_TRUE(usb_hid_has_application(via_firmware, sizeof(via_firmware), USB_HID_USAGE(0x01, 0x09)));
}

TEST(HidBattery, MouseHasNone)
{
    usb_hid_battery b;

    EXPECT_FALSE(usb_hid_parse_battery(mouse, sizeof(mouse), &b));
    EXPECT_EQ(usb_hid_decode_battery(&b, mouse, sizeof(mouse)), -1);
}

TEST(HidBattery, XboxOneBluetooth)
{
    usb_hid_battery b;

    // Report 4: Battery Strength of 8 bits, from 0 to 255.
    ASSERT_TRUE(usb_hid_parse_battery(gamepads::xbox_one_bluetooth, sizeof(gamepads::xbox_one_bluetooth), &b));
    EXPECT_TRUE(b.report_ids);
    EXPECT_EQ(b.field.report_id, 4);
    EXPECT_EQ(b.field.offset, 0);
    EXPECT_EQ(b.field.size, 8);
    EXPECT_EQ(b.field.maximum, 255);

    const uint8_t full[] = {0x04, 0xFF}, half[] = {0x04, 0x80}, empty[] = {0x04, 0x00};

    EXPECT_EQ(usb_hid_decode_battery(&b, full, sizeof(full)), 100);
    EXPECT_EQ(usb_hid_decode_battery(&b, half, sizeof(half)), 50);
    EXPECT_EQ(usb_hid_decode_battery(&b, empty, sizeof(empty)), 0);

    // Report 1, the pad's sticks and buttons, holds no battery; nor does report 4 cut short.
    uint8_t report[17] = {0x01, 0xFF};

    EXPECT_EQ(usb_hid_decode_battery(&b, report, sizeof(report)), -1);
    EXPECT_EQ(usb_hid_decode_battery(&b, full, 1), -1);
}

TEST(HidBattery, PercentWithNullState)
{
    // No report IDs: 8 bits of padding, then Battery Strength from 0 to 100, with a null state, in a keyboard's
    // application collection.
    const uint8_t   descriptor[] = {0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x75, 0x08, 0x95, 0x01, 0x81, 0x01, 0x05, 0x06,
                                    0x09, 0x20, 0x15, 0x00, 0x25, 0x64, 0x75, 0x08, 0x95, 0x01, 0x81, 0x42, 0xC0};
    usb_hid_battery b;

    ASSERT_TRUE(usb_hid_parse_battery(descriptor, sizeof(descriptor), &b));
    EXPECT_FALSE(b.report_ids);
    EXPECT_EQ(b.field.offset, 8);

    const uint8_t level[] = {0x00, 37}, unknown[] = {0x00, 0xFF};

    EXPECT_EQ(usb_hid_decode_battery(&b, level, sizeof(level)), 37);
    EXPECT_EQ(usb_hid_decode_battery(&b, unknown, sizeof(unknown)), -1);
}