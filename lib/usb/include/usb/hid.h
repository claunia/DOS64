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
 * @file hid.h
 * @brief USB HID: keyboard usages and boot reports, and pointer report descriptors.
 */

#ifndef DOS64_USB_HID_H
#define DOS64_USB_HID_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// HID class requests.
#define USB_HID_SET_IDLE     0x0A
#define USB_HID_SET_PROTOCOL 0x0B
#define USB_HID_SET_REPORT   0x09

    /**
     * The key code (lib/kbd's, PC scan code set 1 with KEY_EXTENDED) of a keyboard usage, 0 when there is none. Ctrl
     * turns Pause into Break and Alt Print Screen into SysRq, as the PS/2 keyboard does.
     */
    uint8_t usb_hid_key(uint8_t usage, uint8_t modifiers);

    /** Called for each key a boot keyboard report presses or releases. */
    typedef void (*usb_hid_key_callback)(uint8_t key, bool released, void *context);

    /**
     * The keys that change between two boot keyboard reports (a modifier byte, a reserved byte, six usages): releases
     * first, then presses. A report of ErrorRollOver changes nothing.
     */
    void usb_hid_keyboard_changes(const uint8_t before[8], const uint8_t now[8], usb_hid_key_callback callback,
                                  void *context);

    /** A field of a report: where its bits are, and how to read them. */
    typedef struct
    {
        bool     present;
        uint8_t  report_id;  ///< 0 when the device has no report IDs.
        uint16_t offset;     ///< Bits from the start of the report, after the ID.
        uint8_t  size;       ///< Bits.
        bool     relative;
        int32_t  minimum, maximum;  ///< Logical range; signed when the minimum is negative.
    } usb_hid_field;

    /** What a mouse or a tablet reports, from its report descriptor. */
    typedef struct
    {
        usb_hid_field x, y, wheel, pan;
        usb_hid_field buttons;  ///< The first button; the others follow it, one bit each.
        uint8_t       button_count;
        bool          report_ids;
    } usb_hid_pointer;

    /** Parses a report descriptor for a pointer's X, Y, wheel and buttons. False when it has no X and Y. */
    bool usb_hid_parse_pointer(const uint8_t *descriptor, size_t length, usb_hid_pointer *out);

    /** A pointer report, decoded. */
    typedef struct
    {
        bool     absolute;  ///< A tablet: x and y are positions in the logical range, from 0.
        int32_t  x, y;      ///< Movement, or positions.
        int32_t  wheel, pan;
        uint32_t buttons;  ///< Bit 0 the first (left), 1 the second (right), 2 the third (middle).
    } usb_hid_pointer_report;

    /** Decodes a report of @p length bytes (with its ID first when the device has IDs). False when it is another. */
    bool usb_hid_decode_pointer(const usb_hid_pointer *pointer, const uint8_t *report, size_t length,
                                usb_hid_pointer_report *out);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_USB_HID_H