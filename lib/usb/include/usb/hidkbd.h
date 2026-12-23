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
 * @file hidkbd.h
 * @brief HID keyboards in the report protocol: their keys and LEDs read from the report descriptor, each report turned
 * into the boot protocol's eight bytes, and the LEDs' output report built.
 *
 * USB's keyboards are put in the boot protocol, whose report is fixed; Bluetooth's are not always: HID over GATT
 * keeps a keyboard in the report protocol, and a BR/EDR keyboard starts in it. Their reports are what the descriptor
 * says: the modifiers as eight bits, the keys pressed as an array of usages, or as a bitmap of one bit a key, in a
 * report that may have an ID. Each is turned into a boot report, so that usb_hid_keyboard_changes() finds the keys
 * pressed and released as it does for USB's.
 */

#ifndef DOS64_USB_HIDKBD_H
#define DOS64_USB_HIDKBD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <usb/hid.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define USB_HID_KEYBOARD_RANGES 4  ///< Runs of a bitmap's keys kept.

/// The LEDs, as usb_hid_keyboard_leds() takes them: HID's order, Num Lock first.
#define USB_HID_LED_NUM    0x01
#define USB_HID_LED_CAPS   0x02
#define USB_HID_LED_SCROLL 0x04

    /** A run of a bitmap's keys: one bit a usage, from @p usage up. */
    typedef struct
    {
        uint16_t offset;  ///< Its first bit, after the ID.
        uint8_t  usage;   ///< The first key's usage.
        uint8_t  count;
    } usb_hid_key_range;

    /** Where a keyboard's keys and LEDs are, from its report descriptor. */
    typedef struct
    {
        bool              report_ids;  ///< The descriptor has IDs, which reports carry first.
        uint8_t           report_id;   ///< The report of the keys.
        uint8_t           modifiers;   ///< Which of the modifier bits (usages E0h to E7h) it has.
        uint16_t          modifier_offset[8];
        bool              array;  ///< Keys as an array of usages.
        uint16_t          array_offset;
        uint8_t           array_size, array_count;
        int32_t           array_minimum;  ///< The logical value of the array's first usage.
        uint16_t          array_usage;    ///< That usage, of the Keyboard page.
        usb_hid_key_range ranges[USB_HID_KEYBOARD_RANGES];
        uint8_t           range_count;

        bool     leds;  ///< It has LEDs among its Output items.
        uint8_t  led_report_id;
        uint8_t  led_bits;  ///< Which of USB_HID_LED_* it has.
        uint16_t led_offset[3];
        uint16_t led_report_length;  ///< Bytes of the LEDs' report, without its ID.
    } usb_hid_keyboard;

    /**
     * Reads a keyboard from a report descriptor: the Keyboard page's input fields of its Keyboard or Keypad
     * application collection, in the first report that has any, and the LED page's Num Lock, Caps Lock and Scroll Lock
     * outputs. False when it has no keys.
     */
    bool usb_hid_parse_keyboard(const uint8_t *descriptor, size_t length, usb_hid_keyboard *out);

    /**
     * Turns a report of @p length bytes (its ID first when the descriptor has IDs) into the boot protocol's eight
     * bytes: the modifiers, a reserved byte, and up to six keys, the first six of a bitmap. False when it is another
     * report.
     */
    bool usb_hid_keyboard_boot(const usb_hid_keyboard *keyboard, const uint8_t *report, size_t length, uint8_t out[8]);

    /**
     * Builds the LEDs' output report, with its ID first when the descriptor has IDs, from USB_HID_LED_*: its length,
     * 0 when the keyboard has no LEDs or the report does not fit @p room.
     */
    size_t usb_hid_keyboard_leds(const usb_hid_keyboard *keyboard, uint8_t leds, uint8_t *out, size_t room);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_USB_HIDKBD_H