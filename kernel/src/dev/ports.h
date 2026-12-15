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
 * @file ports.h
 * @brief Polled serial (16550) and parallel ports, for the COMn and LPTn devices.
 *
 * COM1 belongs to the kernel log and the debug monitor (see serial.h); these are the other ports, used as DOS
 * programs used them through the BIOS: a byte at a time, waiting a little for the port and giving up when it does not
 * answer.
 */

#ifndef DOS64_KERNEL_DEV_PORTS_H
#define DOS64_KERNEL_DEV_PORTS_H

#include <stdbool.h>
#include <stdint.h>

/** True when a 16550-compatible UART answers at @p base; it is then set to 9600 baud, 8N1. */
bool uart_probe(uint16_t base);

/** Sends a byte; false when the port does not take it in time. */
bool uart_write(uint16_t base, uint8_t byte);

/** A received byte, or -1 when none is waiting. */
int uart_read(uint16_t base);

/** True when a parallel port answers at @p base. */
bool lpt_probe(uint16_t base);

/** Prints a byte; false when the printer stays busy or reports an error. */
bool lpt_write(uint16_t base, uint8_t byte);

#endif  // DOS64_KERNEL_DEV_PORTS_H