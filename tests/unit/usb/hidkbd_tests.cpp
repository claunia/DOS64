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
 * @file hidkbd_tests.cpp
 * @brief Tests of lib/usb's keyboards in the report protocol: keys and LEDs read from report descriptors (the boot
 * keyboard's, one with report IDs and a consumer control report as Bluetooth keyboards have, one of a bitmap), reports
 * turned into boot reports, and the LEDs' output report.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

extern "C"
{
#include <usb/hidjoy.h>
#include <usb/hidkbd.h>
}

namespace
{

// The boot keyboard of the HID specification's appendix B.1: no IDs, eight modifiers, a reserved byte, five LEDs
// and three bits of padding, then six keys as an array of usages 0 to 65h.
const uint8_t boot_keyboard[] = {0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15,
                                 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02, 0x95, 0x01, 0x75, 0x08,
                                 0x81, 0x01, 0x95, 0x05, 0x75, 0x01, 0x05, 0x08, 0x19, 0x01, 0x29, 0x05, 0x91,
                                 0x02, 0x95, 0x01, 0x75, 0x03, 0x91, 0x01, 0x95, 0x06, 0x75, 0x08, 0x15, 0x00,
                                 0x25, 0x65, 0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00, 0xC0};

// A Bluetooth keyboard's: report 1 the keys, as the boot keyboard's, with its LEDs; report 2 a Consumer Control
// collection of 16 bits of media keys, which is no keyboard.
const uint8_t bt_keyboard[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x01, 0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75,
    0x01, 0x95, 0x08, 0x81, 0x02, 0x95, 0x01, 0x75, 0x08, 0x81, 0x03, 0x95, 0x05, 0x75, 0x01, 0x05, 0x08, 0x19, 0x01,
    0x29, 0x05, 0x91, 0x02, 0x95, 0x01, 0x75, 0x03, 0x91, 0x03, 0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x26, 0xFF, 0x00,
    0x05, 0x07, 0x19, 0x00, 0x29, 0xFF, 0x81, 0x00, 0xC0, 0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x02, 0x15, 0x00,
    0x25, 0x01, 0x75, 0x01, 0x95, 0x10, 0x09, 0xE9, 0x09, 0xEA, 0x09, 0xE2, 0x09, 0xCD, 0x81, 0x02, 0xC0};

// A keyboard of every key at once: eight modifiers, then one bit each for usages 04h to 65h (98 bits) and six bits
// of padding, in report 4; the LEDs are in report 5, after a constant byte.
const uint8_t bitmap_keyboard[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x04, 0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75,
    0x01, 0x95, 0x08, 0x81, 0x02, 0x19, 0x04, 0x29, 0x65, 0x95, 0x62, 0x81, 0x02, 0x95, 0x06, 0x81, 0x03, 0x85, 0x05,
    0x95, 0x08, 0x91, 0x03, 0x05, 0x08, 0x19, 0x01, 0x29, 0x03, 0x95, 0x03, 0x91, 0x02, 0x95, 0x05, 0x91, 0x03, 0xC0};

// A mouse: three buttons, X and Y.
const uint8_t mouse[] = {0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09, 0x19,
                         0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02,
                         0x95, 0x01, 0x75, 0x05, 0x81, 0x03, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15,
                         0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06, 0xC0, 0xC0};

}  // namespace

TEST(HidKeyboard, BootKeyboardDescriptor)
{
    usb_hid_keyboard k;

    ASSERT_TRUE(usb_hid_parse_keyboard(boot_keyboard, sizeof(boot_keyboard), &k));
    EXPECT_FALSE(k.report_ids);
    EXPECT_EQ(k.modifiers, 0xFF);
    EXPECT_EQ(k.modifier_offset[0], 0);
    EXPECT_EQ(k.modifier_offset[7], 7);
    EXPECT_TRUE(k.array);
    EXPECT_EQ(k.array_offset, 16);
    EXPECT_EQ(k.array_size, 8);
    EXPECT_EQ(k.array_count, 6);
    EXPECT_EQ(k.array_usage, 0);
    EXPECT_EQ(k.range_count, 0);
    EXPECT_TRUE(k.leds);
    EXPECT_EQ(k.led_bits, USB_HID_LED_NUM | USB_HID_LED_CAPS | USB_HID_LED_SCROLL);
    EXPECT_EQ(k.led_report_length, 1);

    // A boot report is its own boot report.
    const uint8_t report[8] = {0x22, 0x00, 0x04, 0x05, 0x00, 0x00, 0x00, 0x00};
    uint8_t       boot[8];

    ASSERT_TRUE(usb_hid_keyboard_boot(&k, report, sizeof(report), boot));
    EXPECT_EQ(std::memcmp(boot, report, 8), 0);

    uint8_t leds[4];

    ASSERT_EQ(usb_hid_keyboard_leds(&k, USB_HID_LED_CAPS | USB_HID_LED_SCROLL, leds, sizeof(leds)), 1u);
    EXPECT_EQ(leds[0], 0x06);
}

TEST(HidKeyboard, ReportIdsAndConsumerControl)
{
    usb_hid_keyboard k;

    ASSERT_TRUE(usb_hid_parse_keyboard(bt_keyboard, sizeof(bt_keyboard), &k));
    EXPECT_TRUE(k.report_ids);
    EXPECT_EQ(k.report_id, 1);
    EXPECT_EQ(k.array_count, 6);
    EXPECT_EQ(k.led_report_id, 1);
    EXPECT_EQ(k.led_report_length, 1);

    // Report 1: left Shift and A, then ErrorRollOver.
    const uint8_t keys[9] = {0x01, 0x02, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00};
    uint8_t       boot[8];

    ASSERT_TRUE(usb_hid_keyboard_boot(&k, keys, sizeof(keys), boot));
    EXPECT_EQ(boot[0], 0x02);
    EXPECT_EQ(boot[2], 0x04);
    EXPECT_EQ(boot[3], 0x00);

    const uint8_t rollover[9] = {0x01, 0x00, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01};

    ASSERT_TRUE(usb_hid_keyboard_boot(&k, rollover, sizeof(rollover), boot));
    EXPECT_EQ(boot[2], 0x01);

    // Report 2 is the media keys': no keyboard report.
    const uint8_t media[3] = {0x02, 0x01, 0x00};

    EXPECT_FALSE(usb_hid_keyboard_boot(&k, media, sizeof(media), boot));

    uint8_t leds[4];

    ASSERT_EQ(usb_hid_keyboard_leds(&k, USB_HID_LED_NUM, leds, sizeof(leds)), 2u);
    EXPECT_EQ(leds[0], 0x01);
    EXPECT_EQ(leds[1], 0x01);
    EXPECT_EQ(usb_hid_keyboard_leds(&k, USB_HID_LED_NUM, leds, 1), 0u);
}

TEST(HidKeyboard, Bitmap)
{
    usb_hid_keyboard k;

    ASSERT_TRUE(usb_hid_parse_keyboard(bitmap_keyboard, sizeof(bitmap_keyboard), &k));
    EXPECT_EQ(k.report_id, 4);
    EXPECT_FALSE(k.array);
    ASSERT_EQ(k.range_count, 1);
    EXPECT_EQ(k.ranges[0].offset, 8);
    EXPECT_EQ(k.ranges[0].usage, 0x04);
    EXPECT_EQ(k.ranges[0].count, 0x62);
    EXPECT_EQ(k.led_report_id, 5);
    EXPECT_EQ(k.led_offset[0], 8);
    EXPECT_EQ(k.led_offset[2], 10);
    EXPECT_EQ(k.led_report_length, 2);

    // Right Ctrl, then A (04h, bit 8), Z (1Dh, bit 33) and six keys more: the first six reach the boot report.
    std::vector<uint8_t> report(1 + 14, 0);

    report[0] = 4;
    report[1] = 0x10;

    const int pressed[] = {0x04, 0x1D, 0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23};

    for(int usage : pressed)
    {
        int bit = 8 + usage - 0x04;

        report[1 + bit / 8] |= (uint8_t)(1 << (bit % 8));
    }

    uint8_t boot[8];

    ASSERT_TRUE(usb_hid_keyboard_boot(&k, report.data(), report.size(), boot));
    EXPECT_EQ(boot[0], 0x10);
    EXPECT_EQ(boot[2], 0x04);
    EXPECT_EQ(boot[3], 0x1D);
    EXPECT_EQ(boot[7], 0x21);

    uint8_t leds[4];

    ASSERT_EQ(usb_hid_keyboard_leds(&k, USB_HID_LED_NUM | USB_HID_LED_SCROLL, leds, sizeof(leds)), 3u);
    EXPECT_EQ(leds[0], 5);
    EXPECT_EQ(leds[1], 0x00);
    EXPECT_EQ(leds[2], 0x05);
}

TEST(HidKeyboard, MouseIsNoKeyboard)
{
    usb_hid_keyboard k;

    EXPECT_FALSE(usb_hid_parse_keyboard(mouse, sizeof(mouse), &k));
}

TEST(HidKeyboard, ShortReportReadsAsKeysUp)
{
    usb_hid_keyboard k;
    uint8_t          boot[8];
    const uint8_t    cut[2] = {0x01, 0x02};

    ASSERT_TRUE(usb_hid_parse_keyboard(bt_keyboard, sizeof(bt_keyboard), &k));
    ASSERT_TRUE(usb_hid_keyboard_boot(&k, cut, sizeof(cut), boot));
    EXPECT_EQ(boot[0], 0x02);

    for(int i = 2; i < 8; i++) EXPECT_EQ(boot[i], 0);
}

TEST(HidWalk, OutputsAreWalkedApart)
{
    int outputs = 0, inputs = 0;

    usb_hid_walk_outputs(
        boot_keyboard, sizeof(boot_keyboard), [](const usb_hid_input *, void *c) { ++*static_cast<int *>(c); },
        &outputs, nullptr);
    usb_hid_walk_inputs(
        boot_keyboard, sizeof(boot_keyboard), [](const usb_hid_input *, void *c) { ++*static_cast<int *>(c); }, &inputs,
        nullptr);
    EXPECT_EQ(outputs, 6);  // Five LEDs and the padding.
    EXPECT_EQ(inputs, 15);  // Eight modifiers, the reserved byte, six keys.
}