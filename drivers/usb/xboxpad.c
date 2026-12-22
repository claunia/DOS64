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
 * @file xboxpad.c
 * @brief Xbox controllers' own protocols, which are not HID's: the Xbox 360 controller's reports, and the Xbox One and
 * Xbox Series controllers' Game Input Protocol (GIP); what touches no device (D349).
 *
 * Written from the protocols' public descriptions (the Free60 project's of the Xbox 360 controller's reports) and
 * from captures of the controllers; no driver's code is used. Values are little endian. Both protocols give the
 * sticks' Y up positive; DOS64 gives it down positive, as HID joysticks do, so it is turned over here.
 */

#include "xboxpad.h"

static int32_t s16(const uint8_t *p) { return (int16_t)(p[0] | p[1] << 8); }

/** A stick's Y, up positive, turned over: -32768 becomes 32767. */
static int32_t down(int32_t y) { return -y - 1; }

uint8_t xbox_hat(bool up, bool down_, bool left, bool right)
{
    if(up && down_) up = down_ = false;
    if(left && right) left = right = false;

    if(up) return right ? 1 : left ? 7 : 0;
    if(down_) return right ? 3 : left ? 5 : 4;
    if(right) return 2;
    if(left) return 6;

    return XBOX_HAT_CENTERED;
}

// ----- Xbox 360

bool xbox360_decode(const uint8_t *p, size_t length, xbox_pad *pad)
{
    // Message type 0, of 20 bytes: the input report. Others tell of the LEDs and the rumble motors.
    if(length < 14 || p[0] != 0x00 || p[1] < 14) return false;

    uint8_t b0 = p[2], b1 = p[3];

    pad->hat     = xbox_hat(b0 & 0x01, b0 & 0x02, b0 & 0x04, b0 & 0x08);
    pad->buttons = (b1 & 0x10 ? XBOX_A : 0) | (b1 & 0x20 ? XBOX_B : 0) | (b1 & 0x40 ? XBOX_X : 0) |
                   (b1 & 0x80 ? XBOX_Y : 0) | (b1 & 0x01 ? XBOX_LB : 0) | (b1 & 0x02 ? XBOX_RB : 0) |
                   (b0 & 0x20 ? XBOX_VIEW : 0) | (b0 & 0x10 ? XBOX_MENU : 0) | (b0 & 0x40 ? XBOX_LS : 0) |
                   (b0 & 0x80 ? XBOX_RS : 0) | (b1 & 0x04 ? XBOX_GUIDE : 0);
    pad->axes[0] = s16(p + 6);
    pad->axes[1] = down(s16(p + 8));
    pad->axes[2] = s16(p + 10);
    pad->axes[3] = down(s16(p + 12));
    pad->axes[4] = p[4];
    pad->axes[5] = p[5];
    return true;
}

size_t xbox360_led(unsigned player, uint8_t out[3])
{
    // Patterns 6 to 9 light quadrant 1 to 4, after flashing it.
    out[0] = 0x01;
    out[1] = 0x03;
    out[2] = (uint8_t)(player >= 1 && player <= 4 ? 5 + player : 0);
    return 3;
}

// ----- GIP

size_t gip_power_on(uint8_t sequence, uint8_t out[5])
{
    out[0] = GIP_POWER;
    out[1] = GIP_INTERNAL;
    out[2] = sequence;
    out[3] = 1;
    out[4] = 0x00;  // On.
    return 5;
}

/** The acknowledgement of a message that asked for one. */
static size_t ack(const uint8_t *p, size_t length, uint8_t out[GIP_REPLY_MAX])
{
    out[0]  = GIP_ACK;
    out[1]  = GIP_INTERNAL;
    out[2]  = p[2];  // The sequence of the message acknowledged.
    out[3]  = 9;
    out[4]  = 0x00;
    out[5]  = p[0];
    out[6]  = p[1] & GIP_INTERNAL;
    out[7]  = (uint8_t)(length - 4);  // Bytes received.
    out[8]  = 0x00;
    out[9]  = 0x00;
    out[10] = 0x00;
    out[11] = 0x00;
    out[12] = 0x00;
    return 13;
}

bool gip_packet(const uint8_t *p, size_t length, xbox_pad *pad, uint8_t *sequence, uint8_t reply[GIP_REPLY_MAX],
                size_t *reply_length)
{
    *reply_length = 0;

    if(length < 4) return false;

    switch(p[0])
    {
        case GIP_ANNOUNCE:
            // A controller announces itself when it is plugged in, then waits to be turned on.
            *reply_length = gip_power_on((*sequence)++, reply);
            return false;
        case GIP_GUIDE:
        {
            if(length < 5) return false;
            if(p[1] & GIP_NEEDS_ACK) *reply_length = ack(p, length, reply);

            uint32_t before = pad->buttons;

            pad->buttons = (pad->buttons & ~(uint32_t)XBOX_GUIDE) | (p[4] & 1 ? XBOX_GUIDE : 0);
            return pad->buttons != before;
        }
        case GIP_INPUT:
        {
            if(length < 18) return false;

            uint8_t b0 = p[4], b1 = p[5];

            pad->hat     = xbox_hat(b1 & 0x01, b1 & 0x02, b1 & 0x04, b1 & 0x08);
            pad->buttons = (pad->buttons & XBOX_GUIDE) | (b0 & 0x10 ? XBOX_A : 0) | (b0 & 0x20 ? XBOX_B : 0) |
                           (b0 & 0x40 ? XBOX_X : 0) | (b0 & 0x80 ? XBOX_Y : 0) | (b1 & 0x10 ? XBOX_LB : 0) |
                           (b1 & 0x20 ? XBOX_RB : 0) | (b0 & 0x08 ? XBOX_VIEW : 0) | (b0 & 0x04 ? XBOX_MENU : 0) |
                           (b1 & 0x40 ? XBOX_LS : 0) | (b1 & 0x80 ? XBOX_RS : 0);
            pad->axes[4] = p[6] | (p[7] & 0x03) << 8;
            pad->axes[5] = p[8] | (p[9] & 0x03) << 8;
            pad->axes[0] = s16(p + 10);
            pad->axes[1] = down(s16(p + 12));
            pad->axes[2] = s16(p + 14);
            pad->axes[3] = down(s16(p + 16));

            if(p[1] & GIP_NEEDS_ACK) *reply_length = ack(p, length, reply);

            return true;
        }
        default:
            if(p[1] & GIP_NEEDS_ACK) *reply_length = ack(p, length, reply);

            return false;
    }
}