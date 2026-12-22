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
 * @file mouse.h
 * @brief The kernel's mouse: one pointer that every mouse driver moves, with INT 33h's semantics (D066).
 *
 * Mouse drivers know only their hardware. Each registers its mouse once with mouse_register() and then hands every
 * report to mouse_report(): the movement in the mouse's own counts (mickeys), right and down, the wheel's steps
 * towards the user, and every button down after it. The PS/2 driver (ps2mouse.c) calls it from IRQ 12, and the USB
 * HID driver calls it for each report of a boot or report protocol mouse; it may be called with interrupts enabled or
 * not, from an interrupt or from polling. The buttons of all the mice are put together, so a button held on one is down
 * until that mouse lets go of it, and their movements add up.
 *
 * The kernel keeps the state INT 33h programs see (mouse_state.c), draws the cursor through the console (screen.c and
 * graphics.c) and queues the conditions that programs' event handlers wait for. The syscalls of group 0x0C (D066),
 * in proc/mouse.c, reach the state through mouse_begin() and mouse_end().
 */

#ifndef DOS64_KERNEL_DEV_MOUSE_H
#define DOS64_KERNEL_DEV_MOUSE_H

#include <stdbool.h>
#include <stdint.h>

#include <dos64/syscalls.h>
#include "dev/mouse_state.h"

#define MOUSE_DEVICES 4  ///< Mice at once.

/**
 * Adds a mouse: a DOS64_MOUSE_* kind, its IRQ or 0, its buttons, and whether it has a wheel. Returns the number to
 * give mouse_report(), or -1 when there are too many.
 */
int mouse_register(const char *name, uint8_t kind, uint8_t irq, uint8_t buttons, bool wheel);

/** Takes a mouse away, letting go of its buttons: a USB mouse unplugged. */
void mouse_unregister(int device);

/**
 * What mouse @p device did: @p dx mickeys right, @p dy down, @p dz wheel steps towards the user, and @p buttons
 * (MOUSE_LEFT, MOUSE_RIGHT, MOUSE_MIDDLE, MOUSE_BUTTON4, MOUSE_BUTTON5) down after it.
 */
void mouse_report(int device, int32_t dx, int32_t dy, int32_t dz, uint32_t buttons);

/**
 * Hands over a report of a pointer that knows where it is, such as a tablet: the pointer goes to @p x of @p x_range
 * across the screen and @p y of @p y_range down it, within the range programs set. The mickeys count what a mouse would
 * have counted for the move, so that programs following them, as the VDM does, follow the pointer. The rest is as
 * mouse_report().
 */
void mouse_report_absolute(int device, uint32_t x, uint32_t x_range, uint32_t y, uint32_t y_range, int32_t dz,
                           uint32_t buttons);

/**
 * Hands over a movement in pixels, @p dx right and @p dy down, which the program's mickey ratio, sensitivity and double
 * speed threshold leave as it is: the access aids' MouseKeys moves the pointer at the speed its settings give. The
 * rest is as mouse_report().
 */
void mouse_report_pixels(int device, int32_t dx, int32_t dy, uint32_t buttons);

/** Where the pointer is, in virtual screen coordinates; from any context. */
void mouse_position(int32_t *x, int32_t *y);

/** Sets the mouse up for the screen, and looks for a PS/2 mouse. False when none was found yet. */
bool mouse_init(void);

/** The state, with interrupts disabled until mouse_end(), which draws the cursor again. */
mouse_state *mouse_begin(void);
void         mouse_end(void);

/** INT 33h's reset of the state, for the screen as it is now. */
void mouse_reset_state(void);

/** Stops following the mice, or follows them again; the cursor is hidden while disabled. */
void mouse_enable(bool enabled);

/** Fills @p info. */
void mouse_get_info(dos64_mouse_info *info);

/** The conditions raised since the last call, and in @p steps the wheel's steps, which it clears. */
uint32_t mouse_take_conditions(int32_t *steps);

#endif  // DOS64_KERNEL_DEV_MOUSE_H