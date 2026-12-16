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
 * @file ports.c
 * @brief Polled serial (16550) and parallel ports, for the COMn and LPTn devices.
 */

#include "dev/ports.h"
#include "arch/cpu.h"

#define UART_DATA         0
#define UART_INTERRUPTS   1
#define UART_FIFO         2
#define UART_LINE         3
#define UART_MODEM        4
#define UART_LINE_STATUS  5
#define UART_MODEM_STATUS 6
#define UART_SCRATCH      7

#define LPT_DATA    0
#define LPT_STATUS  1
#define LPT_CONTROL 2

#define LPT_STATUS_ERROR 0x08  ///< Active low.
#define LPT_STATUS_BUSY  0x80  ///< Active low: set means ready.

/// Polls before giving up, about a tenth of a second.
#define TIMEOUT 100000

bool uart_probe(uint16_t base)
{
    // The scratch register keeps what is written to it on a 16450 or later.
    outb(base + UART_SCRATCH, 0x5A);

    if(inb(base + UART_SCRATCH) != 0x5A) return false;

    outb(base + UART_SCRATCH, 0xA5);

    if(inb(base + UART_SCRATCH) != 0xA5) return false;

    outb(base + UART_INTERRUPTS, 0x00);
    uart_configure(base, 12, 0x03);  // 9600 baud, 8N1, as MODE sets by default
    outb(base + UART_FIFO, 0xC7);    // FIFOs on and cleared
    outb(base + UART_MODEM, 0x03);   // DTR and RTS

    return true;
}

void uart_configure(uint16_t base, uint16_t divisor, uint8_t line)
{
    // Nothing may write to the port while the divisor latch hides its data register.
    uint64_t flags = cpu_save_flags_and_disable();

    outb(base + UART_LINE, 0x80);  // Divisor latch access
    outb(base + UART_DATA, (uint8_t)divisor);
    outb(base + UART_INTERRUPTS, (uint8_t)(divisor >> 8));
    outb(base + UART_LINE, line & 0x3F);
    cpu_restore_flags(flags);
}

uint8_t uart_line_status(uint16_t base) { return inb(base + UART_LINE_STATUS); }

uint8_t uart_modem_status(uint16_t base) { return inb(base + UART_MODEM_STATUS); }

bool uart_write(uint16_t base, uint8_t byte)
{
    for(int i = 0; i < TIMEOUT; i++)
        if(inb(base + UART_LINE_STATUS) & 0x20)
        {
            outb(base + UART_DATA, byte);
            return true;
        }
        else
            cpu_pause();

    return false;
}

int uart_read(uint16_t base)
{
    uint8_t status = inb(base + UART_LINE_STATUS);

    return status != 0xFF && (status & 0x01) ? inb(base + UART_DATA) : -1;
}

bool lpt_probe(uint16_t base)
{
    outb(base + LPT_DATA, 0xAA);

    if(inb(base + LPT_DATA) != 0xAA) return false;

    outb(base + LPT_DATA, 0x55);

    if(inb(base + LPT_DATA) != 0x55) return false;

    outb(base + LPT_CONTROL, 0x0C);  // Initialised, selected, strobe off

    return true;
}

uint8_t lpt_status(uint16_t base)
{
    // The register's busy, acknowledge and error lines are active low; INT 17h turned them around.
    return (uint8_t)((inb(base + LPT_STATUS) ^ 0x48) & 0xF8);
}

bool lpt_write(uint16_t base, uint8_t byte)
{
    for(int i = 0; i < TIMEOUT; i++)
    {
        uint8_t status = inb(base + LPT_STATUS);

        if(!(status & LPT_STATUS_ERROR)) return false;

        if(status & LPT_STATUS_BUSY)
        {
            outb(base + LPT_DATA, byte);
            outb(base + LPT_CONTROL, 0x0D);  // Strobe
            io_wait();
            outb(base + LPT_CONTROL, 0x0C);
            return true;
        }

        cpu_pause();
    }

    return false;
}