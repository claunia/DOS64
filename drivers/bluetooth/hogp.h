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
 * @file hogp.h
 * @brief HID over GATT's report host (D358, D373): a LE keyboard's, mouse's or gamepad's HID service discovered and
 * set up through the GATT client, then its reports taken from their notifications.
 *
 * Written from the HID over GATT Profile 1.0, sections 6 and 7 (the report host's discovery and its procedures), the
 * HID Service 1.0 and the Battery Service 1.0. What it does, a step at a time: the MTU exchanged, the primary services
 * discovered, the HID service's characteristics and their descriptors, each Report's Report Reference read (its ID and
 * type), the Report Map read whole (the report descriptor), HID Information and the Protocol Mode read, the Battery
 * Service's level read, and the notifications of the input reports and the battery level enabled. A device with no
 * HID service but a Battery Service, such as headphones or a phone, has its battery's level read and notified all the
 * same, before the set-up fails with HOGP_ERROR_NO_HID. A device found in
 * the boot protocol is put in the report protocol with a Write Command. Like the GATT client, it has no transport:
 * hogp_start() and hogp_receive() give the PDU to send; when hogp_more() then says so, hogp_poll() gives another,
 * which needs no answer first (a Write Command's).
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_HOGP_H
#define DOS64_DRIVERS_BLUETOOTH_HOGP_H

#include "gatt.h"

#ifdef __cplusplus
extern "C"
{
#endif

/// Services and characteristics (Assigned Numbers).
#define HOGP_UUID_HID_SERVICE          0x1812
#define HOGP_UUID_BATTERY_SERVICE      0x180F
#define HOGP_UUID_BOOT_KEYBOARD_INPUT  0x2A22
#define HOGP_UUID_BOOT_KEYBOARD_OUTPUT 0x2A32
#define HOGP_UUID_BOOT_MOUSE_INPUT     0x2A33
#define HOGP_UUID_HID_INFORMATION      0x2A4A
#define HOGP_UUID_REPORT_MAP           0x2A4B
#define HOGP_UUID_HID_CONTROL_POINT    0x2A4C
#define HOGP_UUID_REPORT               0x2A4D
#define HOGP_UUID_PROTOCOL_MODE        0x2A4E
#define HOGP_UUID_BATTERY_LEVEL        0x2A19
#define HOGP_UUID_EXTERNAL_REFERENCE   0x2907
#define HOGP_UUID_REPORT_REFERENCE     0x2908

/// Report types, in a Report Reference.
#define HOGP_REPORT_INPUT   1
#define HOGP_REPORT_OUTPUT  2
#define HOGP_REPORT_FEATURE 3

/// Protocol modes.
#define HOGP_PROTOCOL_BOOT   0
#define HOGP_PROTOCOL_REPORT 1

/// What the report callback is given.
#define HOGP_INPUT         1  ///< An input report: its ID (0 when the map has none) and its data, without the ID.
#define HOGP_BOOT_KEYBOARD 2  ///< A boot keyboard input report.
#define HOGP_BOOT_MOUSE    3  ///< A boot mouse input report.
#define HOGP_BATTERY       4  ///< The battery's level, in percent, as data[0]: read, then notified.

/// hogp_error()'s errors beside GATT's.
#define HOGP_ERROR_NO_HID   0xE0  ///< The device has no HID service.
#define HOGP_ERROR_NO_MAP   0xE1  ///< Its HID service has no Report Map.
#define HOGP_ERROR_TOO_MANY 0xE2  ///< More characteristics than HOGP_CHARACTERISTICS_MAX.

#define HOGP_REPORTS_MAX         16
#define HOGP_CHARACTERISTICS_MAX 32

    typedef struct
    {
        uint16_t handle;     ///< Its value's.
        uint16_t ccc;        ///< Its Client Characteristic Configuration, 0 without one.
        uint16_t reference;  ///< Its Report Reference descriptor, 0 without one.
        uint8_t  properties;
        uint8_t  id;    ///< From its Report Reference.
        uint8_t  type;  ///< HOGP_REPORT_*, from its Report Reference.
    } hogp_report;

    typedef void (*hogp_report_callback)(void *context, uint8_t kind, uint8_t id, const uint8_t *data, size_t length);

    typedef struct
    {
        gatt_client gatt;
        uint8_t     state;
        uint8_t     error;  ///< When it failed: an ATT error (to pair or encrypt first), GATT_ERROR_* or HOGP_ERROR_*.
        bool        more;   ///< hogp_poll() has a PDU to give.
        uint8_t     index;  ///< The step's characteristic or report.
        bool        waiting;       ///< A GATT procedure of the step runs.
        uint8_t     step_error;    ///< The error the step's procedure ended with.
        size_t      value_length;  ///< The length of the value the step read.

        uint16_t hid_start, hid_end;
        uint16_t battery_start, battery_end;

        struct
        {
            uint16_t declaration, value;
            uint16_t uuid16;  ///< 0 for a 128-bit UUID.
            uint8_t  properties;
            uint16_t ccc;
        } characteristics[HOGP_CHARACTERISTICS_MAX];

        uint8_t characteristic_count;
        uint8_t hid_characteristics;  ///< Those of the HID service, first; the Battery Service's follow.

        hogp_report reports[HOGP_REPORTS_MAX];
        uint8_t     report_count;

        uint16_t report_map, hid_information, protocol_mode_handle, control_point;
        uint16_t boot_keyboard_input, boot_keyboard_input_ccc, boot_keyboard_output;
        uint16_t boot_mouse_input, boot_mouse_input_ccc;
        uint16_t battery_level_handle, battery_ccc;
        uint8_t  battery_properties;

        uint8_t *map;  ///< The Report Map, the report descriptor.
        size_t   map_room, map_length;

        uint16_t bcd_hid;  ///< HID Information's version of the HID specification.
        uint8_t  country_code;
        uint8_t  hid_flags;  ///< 1 remote wake, 2 normally connectable.
        bool     has_protocol_mode;
        uint8_t  protocol_mode;
        bool     has_battery;
        uint8_t  battery_level;
        bool     battery_only;        ///< No HID service: only the Battery Service is set up.
        bool     external_reference;  ///< The map refers to another service's characteristic (not followed).

        uint8_t small[8];  ///< What short values are read into.

        hogp_report_callback report;
        void                *context;
    } hogp;

    /**
     * A report host for a device, its Report Map read into @p map, of @p map_room bytes (512 holds any), @p mtu the
     * ATT_MTU to offer. @p report is called with each report notified.
     */
    void hogp_init(hogp *h, uint8_t *map, size_t map_room, uint16_t mtu, hogp_report_callback report, void *context);

    /** Starts: the first PDU to send. */
    size_t hogp_start(hogp *h, uint8_t *out);

    /** Takes a PDU from the device: the next PDU to send, or 0. Notifications are reported here, during and after. */
    size_t hogp_receive(hogp *h, const uint8_t *pdu, size_t length, uint8_t *out);

    /** Whether another PDU waits for hogp_poll(), sent after the one before with no answer waited for. */
    bool   hogp_more(const hogp *h);
    size_t hogp_poll(hogp *h, uint8_t *out);

    /** Ends the step waiting, as its ATT transaction timed out. */
    void hogp_abort(hogp *h);

    /** Whether it is set up and takes reports; whether it failed, and why. */
    bool    hogp_ready(const hogp *h);
    bool    hogp_failed(const hogp *h);
    uint8_t hogp_error(const hogp *h);

    /**
     * Writes an input report as USB's HID code takes it, with its ID first when it has one (the report descriptor
     * has IDs). Its length, 0 when it does not fit @p room.
     */
    size_t hogp_usb_report(uint8_t id, const uint8_t *data, size_t length, uint8_t *out, size_t room);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_HOGP_H