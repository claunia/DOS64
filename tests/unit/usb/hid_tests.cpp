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
 * @file hid_tests.cpp
 * @brief Unit tests for lib/usb's HID keyboard and pointer code.
 */

#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <kbd/scancode.h>
#include <usb/hid.h>

namespace
{

std::vector<std::pair<uint8_t, bool>> changes(const uint8_t before[8], const uint8_t now[8])
{
    std::vector<std::pair<uint8_t, bool>> out;

    usb_hid_keyboard_changes(
        before, now, [](uint8_t key, bool released, void *context)
        { static_cast<std::vector<std::pair<uint8_t, bool>> *>(context)->push_back({key, released}); }, &out);
    return out;
}

// A mouse as the HID specification's example describes it, with a report ID, a wheel and AC Pan: 5 buttons, 3 bits
// of padding, X and Y of 12 bits, the wheel of 8, the pan in the consumer page of 8.
const uint8_t mouse[] = {0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x02, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09, 0x19,
                         0x01, 0x29, 0x05, 0x15, 0x00, 0x25, 0x01, 0x95, 0x05, 0x75, 0x01, 0x81, 0x02, 0x95, 0x01,
                         0x75, 0x03, 0x81, 0x03, 0x05, 0x01, 0x16, 0x01, 0xF8, 0x26, 0xFF, 0x07, 0x75, 0x0C, 0x95,
                         0x02, 0x09, 0x30, 0x09, 0x31, 0x81, 0x06, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x01,
                         0x09, 0x38, 0x81, 0x06, 0x05, 0x0C, 0x0A, 0x38, 0x02, 0x95, 0x01, 0x81, 0x06, 0xC0, 0xC0};

// A tablet: 3 buttons, 5 bits of padding, absolute X and Y from 0 to 32767.
const uint8_t tablet[] = {0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09, 0x19, 0x01,
                          0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02, 0x95, 0x01,
                          0x75, 0x05, 0x81, 0x01, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x00, 0x26, 0xFF,
                          0x7F, 0x35, 0x00, 0x46, 0xFF, 0x7F, 0x75, 0x10, 0x95, 0x02, 0x81, 0x02, 0xC0, 0xC0};

}  // namespace

TEST(UsbHid, KeyUsages)
{
    EXPECT_EQ(usb_hid_key(0x04, 0), 0x1E);  // A
    EXPECT_EQ(usb_hid_key(0x27, 0), 0x0B);  // 0
    EXPECT_EQ(usb_hid_key(0x28, 0), KEY_ENTER);
    EXPECT_EQ(usb_hid_key(0x45, 0), KEY_F12);
    EXPECT_EQ(usb_hid_key(0x52, 0), KEY_UP);
    EXPECT_EQ(usb_hid_key(0x58, 0), KEY_KEYPAD_ENTER);
    EXPECT_EQ(usb_hid_key(0x64, 0), KEY_102ND);
    EXPECT_EQ(usb_hid_key(0x87, 0), KEY_RO);
    EXPECT_EQ(usb_hid_key(0x48, 0), KEY_PAUSE);
    EXPECT_EQ(usb_hid_key(0x48, 0x01), KEY_BREAK);
    EXPECT_EQ(usb_hid_key(0x46, 0x40), KEY_SYSRQ);
    EXPECT_EQ(usb_hid_key(0x03, 0), 0);
}

TEST(UsbHid, KeyboardChanges)
{
    const uint8_t none[8] = {0}, a[8] = {0, 0, 0x04}, shift_ab[8] = {0x02, 0, 0x04, 0x05}, b[8] = {0, 0, 0x05},
                  rollover[8] = {0, 0, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01};

    EXPECT_EQ(changes(none, a), (std::vector<std::pair<uint8_t, bool>>{
                                    {0x1E, false}
    }));
    EXPECT_EQ(changes(a, shift_ab), (std::vector<std::pair<uint8_t, bool>>{
                                        {KEY_LEFT_SHIFT, false},
                                        {          0x30, false}
    }));
    EXPECT_EQ(changes(shift_ab, b), (std::vector<std::pair<uint8_t, bool>>{
                                        {KEY_LEFT_SHIFT, true},
                                        {          0x1E, true}
    }));
    EXPECT_TRUE(changes(b, rollover).empty());
    EXPECT_EQ(changes(b, none), (std::vector<std::pair<uint8_t, bool>>{
                                    {0x30, true}
    }));
}

TEST(UsbHid, Mouse)
{
    usb_hid_pointer p;

    ASSERT_TRUE(usb_hid_parse_pointer(mouse, sizeof(mouse), &p));
    EXPECT_TRUE(p.report_ids);
    EXPECT_EQ(p.button_count, 5);
    EXPECT_EQ(p.x.offset, 8);
    EXPECT_EQ(p.x.size, 12);
    EXPECT_EQ(p.y.offset, 20);
    EXPECT_EQ(p.wheel.offset, 32);
    EXPECT_EQ(p.pan.offset, 40);
    EXPECT_TRUE(p.x.relative);

    // Buttons 1 and 3, X -3, Y +5, wheel -1, pan +2.
    const uint8_t          report[] = {0x02, 0x05, 0xFD, 0x5F, 0x00, 0xFF, 0x02};
    usb_hid_pointer_report r;

    ASSERT_TRUE(usb_hid_decode_pointer(&p, report, sizeof(report), &r));
    EXPECT_FALSE(r.absolute);
    EXPECT_EQ(r.x, -3);
    EXPECT_EQ(r.y, 5);
    EXPECT_EQ(r.wheel, -1);
    EXPECT_EQ(r.pan, 2);
    EXPECT_EQ(r.buttons, 5u);

    // Another report ID is not the pointer's.
    const uint8_t other[] = {0x03, 0, 0, 0, 0, 0, 0};

    EXPECT_FALSE(usb_hid_decode_pointer(&p, other, sizeof(other), &r));
}

TEST(UsbHid, Tablet)
{
    usb_hid_pointer p;

    ASSERT_TRUE(usb_hid_parse_pointer(tablet, sizeof(tablet), &p));
    EXPECT_FALSE(p.report_ids);
    EXPECT_FALSE(p.x.relative);
    EXPECT_EQ(p.x.maximum, 32767);

    const uint8_t          report[] = {0x02, 0x00, 0x40, 0xFF, 0x7F};
    usb_hid_pointer_report r;

    ASSERT_TRUE(usb_hid_decode_pointer(&p, report, sizeof(report), &r));
    EXPECT_TRUE(r.absolute);
    EXPECT_EQ(r.x, 0x4000);
    EXPECT_EQ(r.y, 0x7FFF);
    EXPECT_EQ(r.buttons, 2u);
}

// A keyboard's second interface (SONiX 0c45:7672), labelled a boot mouse: keyboard, system control, consumer and vendor
// reports, but no pointer.
static const uint8_t keyboard_extras[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x01, 0x05, 0x07, 0x19, 0x04, 0x29, 0x70, 0x15, 0x00, 0x25, 0x01, 0x75,
    0x01, 0x95, 0x78, 0x81, 0x02, 0xC0, 0x05, 0x01, 0x09, 0x80, 0xA1, 0x01, 0x85, 0x02, 0x05, 0x01, 0x19, 0x81, 0x29,
    0x83, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02, 0x95, 0x01, 0x75, 0x05, 0x81, 0x01, 0xC0, 0x05,
    0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x03, 0x15, 0x00, 0x26, 0xFF, 0x1F, 0x19, 0x00, 0x2A, 0xFF, 0x1F, 0x75, 0x10,
    0x95, 0x01, 0x81, 0x00, 0xC0, 0x06, 0x1C, 0xFF, 0x09, 0x92, 0xA1, 0x01, 0x85, 0x04, 0x19, 0x00, 0x2A, 0xFF, 0x00,
    0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x3F, 0x91, 0x00, 0x19, 0x00, 0x29, 0xFF, 0x81, 0x00, 0xC0,
};

TEST(UsbHid, KeyboardExtrasAreNoPointer)
{
    usb_hid_pointer p;

    EXPECT_FALSE(usb_hid_parse_pointer(keyboard_extras, sizeof(keyboard_extras), &p));
}

// A gaming mouse (SINOWEALTH 258a:1007): 5 buttons, 16-bit X and Y, a wheel and AC Pan, no report IDs.
static const uint8_t game_mouse[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09, 0x19, 0x01, 0x29, 0x05, 0x15, 0x00,
    0x25, 0x01, 0x75, 0x01, 0x95, 0x05, 0x81, 0x02, 0x95, 0x03, 0x81, 0x01, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31,
    0x16, 0x00, 0x80, 0x26, 0xFF, 0x7F, 0x75, 0x10, 0x95, 0x02, 0x81, 0x06, 0x09, 0x38, 0x15, 0x80, 0x25, 0x7F,
    0x75, 0x08, 0x95, 0x01, 0x81, 0x06, 0x05, 0x0C, 0x0A, 0x38, 0x02, 0x95, 0x01, 0x81, 0x06, 0xC0, 0xC0,
};

TEST(UsbHid, GameMouse)
{
    usb_hid_pointer p;

    ASSERT_TRUE(usb_hid_parse_pointer(game_mouse, sizeof(game_mouse), &p));
    EXPECT_FALSE(p.report_ids);
    EXPECT_TRUE(p.x.relative);
    EXPECT_EQ(p.button_count, 5u);
    EXPECT_EQ(p.x.offset, 8u);
    EXPECT_EQ(p.x.size, 16u);
    EXPECT_EQ(p.y.offset, 24u);
    EXPECT_TRUE(p.wheel.present);
    EXPECT_EQ(p.wheel.offset, 40u);

    // Left button, X -2, Y +300, wheel -1, pan +1.
    const uint8_t          report[] = {0x01, 0xFE, 0xFF, 0x2C, 0x01, 0xFF, 0x01};
    usb_hid_pointer_report r;

    ASSERT_TRUE(usb_hid_decode_pointer(&p, report, sizeof(report), &r));
    EXPECT_FALSE(r.absolute);
    EXPECT_EQ(r.x, -2);
    EXPECT_EQ(r.y, 300);
    EXPECT_EQ(r.wheel, -1);
    EXPECT_EQ(r.pan, 1);
    EXPECT_EQ(r.buttons, 1u);
}