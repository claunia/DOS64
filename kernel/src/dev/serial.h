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
 * @file serial.h
 * @brief Polled 16550 UART driver for COM1, used for the kernel log and the test console.
 */

#ifndef DOS64_KERNEL_DEV_SERIAL_H
#define DOS64_KERNEL_DEV_SERIAL_H

#include <stdbool.h>

/** Programs COM1 for 115200 8N1 without interrupts. */
void serial_init(void);

/** Sends one character, translating \n to \r\n. Gives up after a while if the UART never becomes ready. */
void serial_putc(char c);

/** Returns the next received character, or -1 when none is waiting. */
int serial_getc(void);

/**
 * Takes received characters in the COM1 interrupt (IRQ 4) into a buffer, so none are lost while the kernel is busy.
 * Needs interrupt routing to be set up.
 */
void serial_enable_receive_interrupt(void);

#endif  // DOS64_KERNEL_DEV_SERIAL_H