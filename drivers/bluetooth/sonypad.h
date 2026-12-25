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
 * @file sonypad.h
 * @brief Sony's DualShock 4 and DualSense over Bluetooth (D376): their input reports decoded into a joystick's axes,
 * hat and buttons, and their output report, which lights the light bar and the player's LEDs.
 *
 * Over Bluetooth both pads start with a short report, ID 01h, that their report descriptor describes: the sticks, the
 * hat and the buttons, a counter, the triggers. Once the host reads a feature report (the calibration: 05h of a
 * DualSense, 02h of a DualShock 4) they send their full report instead, 31h or 11h, which carries what USB's report 1
 * carries (the touch pad, the motion sensors, the DualSense's mute button) after a byte or two of their own, and ends
 * with a CRC-32 of the HIDP header (A1h) and the report. Both forms are decoded into the same six axes (X, Y, Z, Rz, Rx
 * and Ry: the left stick, the right stick, the left and right triggers, as USB's descriptors give them), the hat and
 * the buttons in Sony's order, so that a pad reads alike over USB and Bluetooth, and a calibration of one serves the
 * other. Written from the pads' public protocol notes (the reports' layouts, the CRC); no driver's code was used.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_SONYPAD_H
#define DOS64_DRIVERS_BLUETOOTH_SONYPAD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SONYPAD_VENDOR 0x054C

/// The pads, as sonypad_model() tells them.
#define SONYPAD_NONE       0
#define SONYPAD_DUALSHOCK4 1
#define SONYPAD_DUALSENSE  2

#define SONYPAD_AXES 6

#define SONYPAD_NO_BATTERY 0xFF  ///< In sonypad_state's battery: the report did not tell it.

/// Reports.
#define SONYPAD_SHORT             0x01  ///< Both pads' short input report.
#define SONYPAD_DS4_FULL          0x11  ///< The DualShock 4's full input and output report.
#define SONYPAD_DUALSENSE_FULL    0x31  ///< The DualSense's full input and output report.
#define SONYPAD_FULL_LENGTH       78    ///< Of both full reports, their ID and CRC included.
#define SONYPAD_DS4_FEATURE       0x02  ///< The DualShock 4's calibration, which turns its full report on.
#define SONYPAD_DUALSENSE_FEATURE 0x05  ///< The DualSense's calibration, which turns its full report on.

/// The HIDP headers the CRC starts with: DATA of an input report, and of an output report.
#define SONYPAD_CRC_INPUT  0xA1
#define SONYPAD_CRC_OUTPUT 0xA2

    /** A pad's state, decoded. */
    typedef struct
    {
        int32_t  axes[SONYPAD_AXES];  ///< 0 to 255: the sticks' X, Y, then the right one's, then the triggers.
        uint8_t  hat;                 ///< 0 up to 7 clockwise, 0xFF not pressed.
        uint32_t buttons;             ///< Bit n for button n + 1, in Sony's order.
        uint8_t  battery;             ///< 0 to 100 %, from the full report; SONYPAD_NO_BATTERY when not told.
    } sonypad_state;

    /** The pad a device is, from its vendor and product IDs (SDP's Device ID record). */
    uint8_t sonypad_model(uint16_t vendor, uint16_t product);

    /** The buttons it reports: 15 for a DualSense (its mute button), 14 for a DualShock 4. */
    uint8_t sonypad_buttons(uint8_t model);

    /** The feature report whose reading turns its full report on. */
    uint8_t sonypad_feature(uint8_t model);

    /**
     * Decodes an input report, its ID first: the short report, or the model's full report, whose CRC is checked.
     * False for another report, one too short, or a CRC that does not match. @p full, when not NULL, tells it was the
     * full report. Only the full report tells the battery's level.
     */
    bool sonypad_decode(uint8_t model, const uint8_t *report, size_t length, sonypad_state *out, bool *full);

    /**
     * Builds the output report that lights the light bar in @p red, @p green and @p blue and, on a DualSense, the
     * player's LEDs @p player_leds (five bits, the middle one 04h for player 1), its ID first and its CRC last, to be
     * sent as HIDP DATA on the interrupt channel. @p sequence is the DualSense's, 0 to 15. Its length, 0 when it does
     * not fit @p room or the model has none.
     */
    size_t sonypad_output(uint8_t model, uint8_t sequence, uint8_t player_leds, uint8_t red, uint8_t green,
                          uint8_t blue, uint8_t *out, size_t room);

    /** CRC-32 (IEEE 802.3's, as zlib's) of the byte @p seed followed by @p length bytes of @p data. */
    uint32_t sonypad_crc32(uint8_t seed, const uint8_t *data, size_t length);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_SONYPAD_H