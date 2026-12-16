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
 *
 * The controller has one output buffer for both ports: a byte from the keyboard waiting there holds up the mouse's, and
 * the other way round. i8042_dispatch(), which the interrupts of both ports call, reads every byte waiting and hands
 * each to its port's handler.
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

/** What takes the bytes of a port. */
typedef void (*i8042_handler)(uint8_t byte);

/**
 * Finds and resets the controller and enables its keyboard port with scan code translation, with interrupts still
 * off. Returns false when there is no working controller.
 */
bool i8042_init(void);

/** Whether the controller is there and passed its self test. */
bool i8042_ready(void);

/** Enables or disables the keyboard port's interrupt (IRQ 1). */
void i8042_enable_keyboard_interrupt(bool enabled);

/** Sets the handler of the keyboard port, or with @p aux of the mouse port. */
void i8042_set_handler(bool aux, i8042_handler handler);

/** Hands every byte waiting to its port's handler. */
void i8042_dispatch(void);

/** Turns the mouse port on, with its clock, and tests it. False when the controller has no mouse port. */
bool i8042_enable_aux(void);

/** Enables or disables the mouse port's interrupt (IRQ 12). */
void i8042_enable_aux_interrupt(bool enabled);

/** Sends a byte to the device on the mouse port. */
bool i8042_aux_write(uint8_t byte);

/**
 * Waits up to @p milliseconds for a byte from the mouse. Keyboard bytes that come meanwhile go to the keyboard's
 * handler, as they would otherwise hold the mouse's up. Interrupts must be enabled.
 */
bool i8042_aux_read(uint8_t *byte, uint32_t milliseconds);

/** Sends a byte to the device on the keyboard port. Returns false if the controller never takes it. */
bool i8042_write(uint8_t byte);

/** Waits up to @p milliseconds for a byte from the controller or a device. Interrupts must be enabled. */
bool i8042_read(uint8_t *byte, uint32_t milliseconds);

#endif  // DOS64_KERNEL_DEV_I8042_H