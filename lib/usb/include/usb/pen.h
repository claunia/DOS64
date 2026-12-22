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
 * @file pen.h
 * @brief Graphics tablets' pens: HID digitizers' report descriptors and reports, and Wacom's PenPartner packets.
 *
 * A HID digitizer describes its pen in an application collection of the Digitizers page (0Dh), Pen (02h), or a
 * Digitizer (01h) holding a Stylus (20h): its position, X and Y of the Generic Desktop page, and the Digitizers page's
 * In Range, Tip Switch, Tip Pressure, Barrel Switch, Secondary Barrel Switch, Eraser, Invert, Tilt X and Tilt Y. Touch
 * screens' and touch pads' fingers are not pens. Wacom's tablets from before HID's digitizers speak Wacom's own
 * protocol once told to: the PenPartner's is decoded here.
 */

#ifndef DOS64_USB_PEN_H
#define DOS64_USB_PEN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <usb/hid.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define USB_HID_PEN_REPORTS 4  ///< Reports with a pen, by their IDs, that a descriptor may have.

    /** The fields of one report with a pen. */
    typedef struct
    {
        uint8_t       report_id;  ///< 0 when the device has no report IDs.
        usb_hid_field x, y, pressure, tilt_x, tilt_y;
        usb_hid_field in_range, tip, barrel, barrel2, eraser, invert;
        int32_t       tilt_physical_minimum, tilt_physical_maximum;  ///< Equal when the tilt has no physical range.
        int8_t        tilt_exponent;                                 ///< Of ten, for the physical range.
        bool          tilt_degrees;  ///< The physical range is in degrees (HID's unit 14h).
    } usb_hid_pen_layout;

    /** What a descriptor says of its pens. */
    typedef struct
    {
        bool               report_ids;  ///< Every report starts with its ID.
        uint8_t            count;
        usb_hid_pen_layout reports[USB_HID_PEN_REPORTS];
    } usb_hid_pen;

    /** Parses a report descriptor for its pens. False when it has none with an X and a Y. */
    bool usb_hid_parse_pen(const uint8_t *descriptor, size_t length, usb_hid_pen *out);

    /** A pen's report, decoded. */
    typedef struct
    {
        uint32_t x, y;              ///< From 0 to the ranges, left to right and top to bottom.
        uint32_t x_range, y_range;  ///< The largest x and y.
        uint32_t pressure;          ///< From 0 to pressure_range; 0 without pressure.
        uint32_t pressure_range;    ///< 0 when the pen tells no pressure.
        int32_t  tilt_x, tilt_y;    ///< Degrees, -90 to 90: to the right, and towards the user.
        bool     has_tilt;          ///< The pen tells its tilt.
        bool     in_range;          ///< The pen is near enough to the tablet to be followed.
        bool     tip;               ///< The tip, or the eraser, touches the tablet.
        bool     barrel, barrel2;   ///< The barrel's buttons.
        bool     eraser;            ///< The pen is the other way up: its eraser is towards the tablet.
    } usb_pen_sample;

    /**
     * Decodes a report of @p length bytes (with its ID first when the device has IDs). False when it is not a pen's,
     * as a tablet's other reports (its mouse's, its buttons') are not.
     */
    bool usb_hid_decode_pen(const usb_hid_pen *pen, const uint8_t *report, size_t length, usb_pen_sample *out);

    /// The PenPartner's packet: report ID 2, X and Y, its flags and its pressure.
#define USB_WACOM_PENPARTNER_ID    2
#define USB_WACOM_PENPARTNER_SIZE  7
#define USB_WACOM_PENPARTNER_X_MAX 5040
#define USB_WACOM_PENPARTNER_Y_MAX 3780
#define USB_WACOM_PENPARTNER_P_MAX 254
#define USB_WACOM_MODE_REPORT      2  ///< The feature report that chooses the mode...
#define USB_WACOM_MODE_WACOM       2  ///< ...and Wacom's own, in place of the boot mouse's.

    /**
     * Decodes a PenPartner's packet. @p proximity_seen is the tablet's own: a packet with the proximity bit sets it,
     * and until one has, every packet is in range, as QEMU's usb-wacom-tablet never sets the bit. False when it is not
     * a pen's packet.
     */
    bool usb_wacom_decode_penpartner(const uint8_t *packet, size_t length, bool *proximity_seen, usb_pen_sample *out);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_USB_PEN_H