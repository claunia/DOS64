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
 * @file xboxpad.h
 * @brief Xbox controllers' own protocols, which are not HID's: the Xbox 360 controller's reports, and the Xbox One and
 * Xbox Series controllers' Game Input Protocol (GIP); what touches no device (D349).
 */

#ifndef DOS64_DRIVERS_USB_XBOXPAD_H
#define DOS64_DRIVERS_USB_XBOXPAD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define XBOX_AXES    6   ///< The left stick's X and Y, the right one's, the left and right triggers.
#define XBOX_BUTTONS 11  ///< A, B, X, Y, LB, RB, View (Back), Menu (Start), the sticks pressed, the Xbox button.

/// The buttons' bits.
#define XBOX_A     0x001
#define XBOX_B     0x002
#define XBOX_X     0x004
#define XBOX_Y     0x008
#define XBOX_LB    0x010
#define XBOX_RB    0x020
#define XBOX_VIEW  0x040
#define XBOX_MENU  0x080
#define XBOX_LS    0x100
#define XBOX_RS    0x200
#define XBOX_GUIDE 0x400

#define XBOX_HAT_CENTERED 0xFF

    /** A controller's state: sticks from -32768 to 32767, down and right positive; triggers from 0. */
    typedef struct
    {
        int32_t  axes[XBOX_AXES];
        uint8_t  hat;  ///< The directional pad: 0 up to 7 up and left, clockwise, or XBOX_HAT_CENTERED.
        uint32_t buttons;
    } xbox_pad;

    /** The direction of a directional pad's four buttons; opposite ones held together cancel out. */
    uint8_t xbox_hat(bool up, bool down, bool left, bool right);

    /** Decodes an Xbox 360 controller's input report (type 0, 20 bytes). False for another message. */
    bool xbox360_decode(const uint8_t *packet, size_t length, xbox_pad *pad);

    /** The Xbox 360 controller's message that lights its ring for player @p player, 1 to 4: its length. */
    size_t xbox360_led(unsigned player, uint8_t out[3]);

/// GIP's commands, its header's first byte.
#define GIP_ACK      0x01
#define GIP_ANNOUNCE 0x02
#define GIP_POWER    0x05
#define GIP_GUIDE    0x07
#define GIP_INPUT    0x20

/// GIP's flags, its header's second byte.
#define GIP_NEEDS_ACK 0x10
#define GIP_INTERNAL  0x20

#define GIP_REPLY_MAX 13  ///< The longest message gip_packet asks to send: an acknowledgement.

    /** GIP's message that turns a controller on, which it waits for before it reports: its length. */
    size_t gip_power_on(uint8_t sequence, uint8_t out[5]);

    /**
     * Takes a GIP message from a controller: its input, its Xbox button, its announcement. Returns whether @p pad
     * changed;
     * @p reply_length is set to the length of a message to send back in @p reply (an acknowledgement, or the message
     * that turns it on after it announced itself), 0 for none.
     */
    bool gip_packet(const uint8_t *packet, size_t length, xbox_pad *pad, uint8_t *sequence,
                    uint8_t reply[GIP_REPLY_MAX], size_t *reply_length);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_USB_XBOXPAD_H