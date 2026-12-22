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
 * @brief Graphics tablets' pens (D350): each moves the kernel's mouse, and their reports are kept for programs.
 *
 * A tablet's driver registers the tablet with the mouse it registered for it, and hands each of its pen's reports to
 * pen_report(): the pointer goes where the pen is while it is in range, its tip is the left button and its barrel's
 * buttons the right and middle ones, and the report, with its pressure and tilt, is kept as the last and queued for
 * DOS64_SYS_PEN_READ. It may be called from an interrupt.
 */

#ifndef DOS64_KERNEL_DEV_PEN_H
#define DOS64_KERNEL_DEV_PEN_H

#include <stdint.h>

#include <dos64/syscalls.h>

#define PEN_TABLETS 4  ///< Tablets at once.

/** A pen's report, as its tablet tells it. */
typedef struct
{
    uint32_t x, y;                    ///< On the tablet, from its top left corner...
    uint32_t x_max, y_max;            ///< ...to these.
    uint32_t pressure, pressure_max;  ///< pressure_max is 0 when the tablet tells no pressure.
    int32_t  tilt_x, tilt_y;          ///< Degrees, with DOS64_PEN_HAS_TILT.
    uint32_t flags;                   ///< DOS64_PEN_* but DOS64_PEN_HAS_PRESSURE, which pressure_max gives.
} pen_sample;

/** Adds a tablet, which moves kernel mouse @p mouse. Returns its number, or -1 when there are too many. */
int pen_register(int mouse);

/** Takes a tablet away, letting go of its buttons. */
void pen_unregister(int tablet);

/** What tablet @p tablet's pen did. */
void pen_report(int tablet, const pen_sample *sample);

/** The last report, in @p out; returns the tablets there are. */
int pen_state(dos64_pen *out);

/** Takes up to @p count queued reports, oldest first; returns how many. */
unsigned pen_take(dos64_pen *out, unsigned count);

#endif  // DOS64_KERNEL_DEV_PEN_H