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
 * @file input.h
 * @brief MAXVIEW's events: keys, and the mouse's moves, presses, releases and double clicks.
 */

#ifndef MAXVIEW_INPUT_H
#define MAXVIEW_INPUT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum
    {
        EVENT_NONE,
        EVENT_KEY,      ///< key: scan code << 8 | character, as BIOS gives it.
        EVENT_PRESS,    ///< The left button went down at x, y.
        EVENT_DOUBLE,   ///< It went down a second time soon after, near the first.
        EVENT_RELEASE,  ///< It went up.
        EVENT_MOVE,     ///< The pointer moved to x, y, with buttons down or not.
    } event_kind;

#define INPUT_SHIFT 0x01
#define INPUT_CTRL  0x02
#define INPUT_ALT   0x04

    typedef struct
    {
        event_kind kind;
        int        x, y;
        unsigned   buttons;  ///< DOS64_MOUSE_* down.
        uint16_t   key;
        unsigned   shift;  ///< INPUT_* held.
    } event;

    /** The next event, waiting up to @p milliseconds for one; EVENT_NONE when none came. */
    void input_next(event *e, unsigned milliseconds);

    /** Sets how soon a second press must come to make a double click. */
    void input_double_click(unsigned milliseconds);

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_INPUT_H