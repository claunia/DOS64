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
 * @brief 16550 UART driver for COM1 to COM4, which also carries the kernel log on COM1.
 *
 * The ports are found at start-up at the standard addresses, 3F8h, 2F8h, 3E8h and 2E8h; then ports ACPI describes
 * elsewhere (PNP0501) and PCI UARTs (class 07h, subclass 00h) take the numbers left, COM1 being 3F8h's alone. Standard
 * ports interrupt on IRQ 4 (COM1 and COM3) and IRQ 3 (COM2 and COM4), or on the IRQ ACPI gives them; PCI ones are
 * polled every millisecond, as their legacy interrupt is not routed.
 * What arrives and what is written go through ring buffers, with the flow control and timeouts MODE COMn sets.
 *
 * The kernel log writes to COM1 directly, waiting for the UART, so it works from the first line, with interrupts off
 * and in a panic; what programs wrote to COM1 before goes out first.
 */

#ifndef DOS64_KERNEL_DEV_SERIAL_H
#define DOS64_KERNEL_DEV_SERIAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <dos64/syscalls.h>

/// COM1 to COM4.
#define SERIAL_PORTS 4

/** Programs COM1 for 115200 8N1 without interrupts, for the kernel log. */
void serial_init(void);

/** Finds the ports and starts their interrupts and buffers. Needs interrupt routing, the timer and PCI. */
void serial_start(void);

/** Sends one character to COM1 for the log, translating \n to \r\n. Gives up after a while if the UART hangs. */
void serial_putc(char c);

/**
 * The next character received on COM1 for the debug monitor, or -1 when none is waiting. A program reading COM1 has it
 * first: while one waits, and for two seconds after it last read, this gives nothing.
 */
int serial_getc(void);

/** Whether COMn (@p index 0 for COM1) is there. */
bool serial_present(unsigned index);

/** Takes a byte received, with whether it came with a parity, framing or overrun error; in interrupt context. */
typedef void (*serial_listener)(void *context, uint8_t byte, bool error);

/**
 * Gives what COMn receives to @p listener, a part of the kernel such as SerialKeys, instead of its ring, so that
 * programs reading the port see none of it; NULL gives it back to them. False when the port is not there.
 */
bool serial_listen(unsigned index, serial_listener listener, void *context);

/** Reads what has arrived, waiting for the first byte; the bytes read or a negated DOS64_E_* code. */
int64_t serial_read(unsigned index, void *buffer, size_t length);

/** Queues bytes to send, waiting for room; the bytes written or a negated DOS64_E_* code. */
int64_t serial_write(unsigned index, const void *buffer, size_t length);

/** Whether a received byte is waiting. */
bool serial_input_ready(unsigned index);

/** The port's settings and status, the serial fields of DOS64_SYS_PORT_GET; 0 or a negated DOS64_E_* code. */
int64_t serial_get(unsigned index, dos64_port_settings *out);

/** Sets the port up as DOS64_SYS_PORT_SET does; 0 or a negated DOS64_E_* code. */
int64_t serial_set(unsigned index, const dos64_port_settings *in);

/** Sends a break of @p milliseconds once the output has gone; 0 or a negated DOS64_E_* code. */
int64_t serial_break(unsigned index, unsigned milliseconds);

#endif  // DOS64_KERNEL_DEV_SERIAL_H