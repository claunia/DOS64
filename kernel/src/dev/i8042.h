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
 * @file i8042.h
 * @brief The i8042 PS/2 keyboard and mouse controller.
 */

#ifndef DOS64_KERNEL_DEV_I8042_H
#define DOS64_KERNEL_DEV_I8042_H

#include <stdbool.h>
#include <stdint.h>

#define I8042_DATA   0x60
#define I8042_STATUS 0x64

#define I8042_STATUS_OUTPUT_FULL 0x01  ///< A byte is waiting at I8042_DATA.
#define I8042_STATUS_INPUT_FULL  0x02  ///< The controller has not taken the last byte written yet.
#define I8042_STATUS_AUX         0x20  ///< The waiting byte comes from the mouse port.

/**
 * Finds and resets the controller and enables its keyboard port with scan code translation, with interrupts still
 * off. Returns false when there is no working controller.
 */
bool i8042_init(void);

/** Enables or disables the keyboard port's interrupt (IRQ 1). */
void i8042_enable_keyboard_interrupt(bool enabled);

/** Sends a byte to the device on the keyboard port. Returns false if the controller never takes it. */
bool i8042_write(uint8_t byte);

/** Waits up to @p milliseconds for a byte from the controller or a device. Interrupts must be enabled. */
bool i8042_read(uint8_t *byte, uint32_t milliseconds);

#endif  // DOS64_KERNEL_DEV_I8042_H