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
 * @file hidjoy.h
 * @brief USB HID: a report descriptor's input fields walked one by one, and joysticks and gamepads read from them.
 *
 * The walk gives each input field of a report descriptor with its usage, the top-level application collection it is
 * in, and where its bits are; any parser of HID devices can be written on it. Joysticks and gamepads are those in an
 * application collection of Generic Desktop's Joystick, Game Pad or Multi-axis Controller (D349): their axes, from
 * Generic Desktop's X to Wheel and the Simulation Controls page's rudder, throttle, accelerator, brake and steering,
 * their hat switches and their buttons, all from the first report that has any. A device's battery is the Generic
 * Device Controls page's Battery Strength in an input report, which wireless keyboards, mice and gamepads send.
 */

#ifndef DOS64_USB_HIDJOY_H
#define DOS64_USB_HIDJOY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <usb/hid.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// Usages, as page << 16 | usage.
#define USB_HID_USAGE(page, usage) ((uint32_t)(page) << 16 | (uint32_t)(usage))
#define USB_HID_USAGE_JOYSTICK     USB_HID_USAGE(0x01, 0x04)
#define USB_HID_USAGE_GAMEPAD      USB_HID_USAGE(0x01, 0x05)
#define USB_HID_USAGE_MULTI_AXIS   USB_HID_USAGE(0x01, 0x08)
#define USB_HID_USAGE_X            USB_HID_USAGE(0x01, 0x30)
#define USB_HID_USAGE_HAT          USB_HID_USAGE(0x01, 0x39)
#define USB_HID_USAGE_RUDDER       USB_HID_USAGE(0x02, 0xBA)
#define USB_HID_USAGE_THROTTLE     USB_HID_USAGE(0x02, 0xBB)
#define USB_HID_USAGE_ACCELERATOR  USB_HID_USAGE(0x02, 0xC4)
#define USB_HID_USAGE_BRAKE        USB_HID_USAGE(0x02, 0xC5)
#define USB_HID_USAGE_STEERING     USB_HID_USAGE(0x02, 0xC8)
#define USB_HID_USAGE_BUTTON(n)    USB_HID_USAGE(0x09, n)

    /** An input field, as usb_hid_walk_inputs gives it. */
    typedef struct
    {
        uint32_t      usage;        ///< page << 16 | usage; 0 for a constant field (padding).
        uint32_t      application;  ///< The usage of the top-level application collection it is in, or 0.
        uint32_t      flags;        ///< The Input item's bits: 1 constant, 2 variable, 4 relative, 0x40 null state.
        usb_hid_field field;        ///< Where its bits are, in its report, after the ID.
    } usb_hid_input;

    /** Called with each input field, one element of a Report Count at a time. */
    typedef void (*usb_hid_input_callback)(const usb_hid_input *input, void *context);

    /**
     * Walks a report descriptor's Input items, calling @p callback for each field, in order. Each report ID's bits are
     * counted apart; @p report_ids, when not NULL, is set when the descriptor has IDs.
     */
    void usb_hid_walk_inputs(const uint8_t *descriptor, size_t length, usb_hid_input_callback callback, void *context,
                             bool *report_ids);

    /** As usb_hid_walk_inputs(), for the Output items: a keyboard's LEDs, a gamepad's rumble. */
    void usb_hid_walk_outputs(const uint8_t *descriptor, size_t length, usb_hid_input_callback callback, void *context,
                              bool *report_ids);

    /**
     * Whether a report descriptor has an input field in a top-level application collection of @p usage. A boot
     * keyboard's interface whose descriptor has none of Generic Desktop's Keyboard or Keypad is not a keyboard, as
     * Linux sees it: some hubs' firmware interfaces carry the boot keyboard's class and only vendor reports.
     */
    bool usb_hid_has_application(const uint8_t *descriptor, size_t length, uint32_t usage);

#define USB_HID_USAGE_KEYBOARD USB_HID_USAGE(0x01, 0x06)
#define USB_HID_USAGE_KEYPAD   USB_HID_USAGE(0x01, 0x07)

    /** A field's value in a report's bits (after the ID), sign-extended when its logical range is signed. */
    int32_t usb_hid_field_value(const usb_hid_field *field, const uint8_t *data, size_t length);

#define USB_HID_JOYSTICK_AXES    8
#define USB_HID_JOYSTICK_HATS    4
#define USB_HID_JOYSTICK_BUTTONS 32

/// A hat switch that is not pressed, in usb_hid_joystick_report's hats.
#define USB_HID_HAT_CENTERED 0xFF

    /** What a joystick or a gamepad reports, from its report descriptor. */
    typedef struct
    {
        uint32_t      application;  ///< USB_HID_USAGE_JOYSTICK, _GAMEPAD or _MULTI_AXIS.
        bool          report_ids;
        uint8_t       report_id;  ///< The report that holds the fields, when report_ids.
        uint8_t       axis_count, hat_count, button_count;
        usb_hid_field axes[USB_HID_JOYSTICK_AXES];
        uint32_t      axis_usages[USB_HID_JOYSTICK_AXES];
        usb_hid_field hats[USB_HID_JOYSTICK_HATS];
        usb_hid_field buttons[USB_HID_JOYSTICK_BUTTONS];  ///< Button n + 1 of the Button page at n.
    } usb_hid_joystick;

    /**
     * Parses a report descriptor for a joystick or a gamepad. False when the descriptor has no joystick, game pad or
     * multi-axis application collection, or when that has neither axes nor buttons.
     */
    bool usb_hid_parse_joystick(const uint8_t *descriptor, size_t length, usb_hid_joystick *out);

    /** A joystick's report, decoded. */
    typedef struct
    {
        int32_t  axes[USB_HID_JOYSTICK_AXES];  ///< In each field's logical range.
        uint8_t  hats[USB_HID_JOYSTICK_HATS];  ///< 0 up, 1 up and right, ... 7 up and left; USB_HID_HAT_CENTERED.
        uint32_t buttons;                      ///< Bit n for button n + 1.
    } usb_hid_joystick_report;

    /** Decodes a report of @p length bytes (with its ID first when the device has IDs). False when it is another. */
    bool usb_hid_decode_joystick(const usb_hid_joystick *joystick, const uint8_t *report, size_t length,
                                 usb_hid_joystick_report *out);

#define USB_HID_USAGE_BATTERY_STRENGTH USB_HID_USAGE(0x06, 0x20)

    /** Where a device reports its battery, from its report descriptor. */
    typedef struct
    {
        bool          report_ids;
        usb_hid_field field;  ///< The first input field of Battery Strength.
    } usb_hid_battery;

    /**
     * Parses a report descriptor for an input field of the Generic Device Controls page's Battery Strength. False when
     * it has none: a battery reported only in a feature report, which must be asked for, is not found.
     */
    bool usb_hid_parse_battery(const uint8_t *descriptor, size_t length, usb_hid_battery *out);

    /**
     * The battery's level in a report of @p length bytes (with its ID first when the device has IDs), 0 to 100 %,
     * scaled from the field's logical range: -1 when the report is another, or when the value is outside the range,
     * as a device that does not know its level yet sends.
     */
    int usb_hid_decode_battery(const usb_hid_battery *battery, const uint8_t *report, size_t length);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_USB_HIDJOY_H