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
 * @file serialkeys.h
 * @brief SerialKeys, the access aid that types and moves the mouse from a device on a serial port, as AccessDOS's
 *        commands have it.
 */

#ifndef DOS64_KERNEL_CONSOLE_SERIALKEYS_H
#define DOS64_KERNEL_CONSOLE_SERIALKEYS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SERIALKEYS_SEQUENCE 64   ///< The longest command, from its escape to its period.
#define SERIALKEYS_KEYS     8    ///< Keys held by hold, or locked by lock, at once.
#define SERIALKEYS_BAUD     300  ///< The speed a reset goes back to.

    /** Where SerialKeys's keys, mouse actions and sounds go. */
    typedef struct
    {
        void (*key)(void *context, uint8_t key, bool released);     ///< A key, as kbd/scancode.h has them.
        void (*mouse_move)(void *context, int32_t dx, int32_t dy);  ///< By pixels.
        void (*mouse_goto)(void *context, int32_t x, int32_t y);    ///< To pixels from the top left.
        void (*mouse_buttons)(void *context, uint8_t buttons);      ///< ACCESS_MOUSE_* down now.
        void (*mouse_anchor)(void *context);                        ///< Keeps the place, or goes back to it.
        void (*baud)(void *context, uint32_t baud);                 ///< The port's new speed.
        void (*sound)(void *context, bool reset);                   ///< A short beep, or a long one.
        void *context;
    } serialkeys_outputs;

    typedef struct
    {
        serialkeys_outputs out;
        char               sequence[SERIALKEYS_SEQUENCE];  ///< The command after its escape, until its period.
        unsigned           length;
        bool               escaped;                ///< A command is coming in.
        unsigned           nuls;                   ///< NULs in a row: three reset SerialKeys.
        unsigned           errors;                 ///< Bytes in a row that came with an error: three reset it.
        uint8_t            held[SERIALKEYS_KEYS];  ///< Keys hold pressed, until the next key is typed.
        unsigned           held_count;
        uint8_t            locked[SERIALKEYS_KEYS];  ///< Keys lock pressed, until rel.
        unsigned           locked_count;
        uint8_t            mouse_locked;  ///< The buttons moulock holds down.
    } serialkeys;

    void serialkeys_init(serialkeys *sk, const serialkeys_outputs *out);

    /** A byte from the port; @p error when it came with a parity, framing or overrun error. */
    void serialkeys_byte(serialkeys *sk, uint8_t byte, bool error);

    /** Lets go of every key and button it holds, forgets what was coming in, and goes back to 300 baud. */
    void serialkeys_reset(serialkeys *sk);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_KERNEL_CONSOLE_SERIALKEYS_H