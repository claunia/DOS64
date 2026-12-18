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
 * @file ps2_packet.h
 * @brief Decoding the packets of PS/2 mice: the standard three bytes, and the IntelliMouse wheel and five buttons.
 *
 * A standard mouse (device ID 0) sends three bytes for each report: the buttons, signs and overflow bits, then the
 * movement across and up. An IntelliMouse that took the knock of sample rates 200, 100 and 80 has ID 3 and sends a
 * fourth byte, the wheel; one that took 200, 200 and 80 after that has ID 4, and the fourth byte holds the wheel in its
 * low four bits and buttons 4 and 5 above them.
 *
 * The decoder keeps in step with the mouse: the first byte of a packet always has bit 3 set, so a byte without it
 * cannot start one and is dropped, and a packet left unfinished for longer than MOUSE_PS2_GAP milliseconds is
 * started again from the next byte, as a lost byte would otherwise shift every packet after it.
 */

#ifndef DOS64_MOUSE_PS2_H
#define DOS64_MOUSE_PS2_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define MOUSE_PS2_STANDARD     0  ///< Device ID of a mouse with three buttons and no wheel.
#define MOUSE_PS2_INTELLIMOUSE 3  ///< With a wheel.
#define MOUSE_PS2_EXPLORER     4  ///< With a wheel and buttons 4 and 5.

#define MOUSE_PS2_GAP 50  ///< Milliseconds between two bytes of a packet after which it is started again.

    /** What a packet reports: movement right and down, the wheel turned towards the user, and the buttons down. */
    typedef struct
    {
        int32_t dx, dy, dz;
        uint8_t buttons;  ///< MOUSE_LEFT, MOUSE_RIGHT, MOUSE_MIDDLE, MOUSE_BUTTON4 and MOUSE_BUTTON5 of mouse.h.
    } mouse_packet;

    typedef struct
    {
        uint8_t  id;  ///< The device ID: MOUSE_PS2_*.
        uint8_t  size;
        uint8_t  count;  ///< Bytes of the packet received.
        uint8_t  bytes[4];
        uint64_t last;     ///< When the last byte came, in milliseconds.
        uint32_t dropped;  ///< Bytes thrown away to find the start of a packet again.
    } mouse_ps2;

    /** Starts decoding the packets of a mouse with device ID @p id. */
    void mouse_ps2_init(mouse_ps2 *decoder, uint8_t id);

    /**
     * Takes a byte that came at @p now milliseconds; true when it ends a packet, which is put in @p packet. Movement
     * that overflowed is reported as none, as it is meaningless.
     */
    bool mouse_ps2_byte(mouse_ps2 *decoder, uint8_t byte, uint64_t now, mouse_packet *packet);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_MOUSE_PS2_H