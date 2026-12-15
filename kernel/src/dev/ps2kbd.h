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
 * @file ps2kbd.h
 * @brief PS/2 keyboard.
 */

#ifndef DOS64_KERNEL_DEV_PS2KBD_H
#define DOS64_KERNEL_DEV_PS2KBD_H

#include <stdbool.h>

#include <kbd/scancode.h>

/** Receives every key press and release, in the keyboard interrupt. */
typedef void (*ps2kbd_handler)(kbd_event event);

/** Resets the keyboard behind the i8042 and starts taking its interrupts. Returns false when there is none. */
bool ps2kbd_init(ps2kbd_handler handler);

#endif  // DOS64_KERNEL_DEV_PS2KBD_H