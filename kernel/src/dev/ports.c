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

#define UART_DATA        0
#define UART_INTERRUPTS  1
#define UART_FIFO        2
#define UART_LINE        3
#define UART_MODEM       4
#define UART_LINE_STATUS 5
#define UART_SCRATCH     7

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
    outb(base + UART_LINE, 0x80);  // Divisor latch access
    outb(base + UART_DATA, 12);    // 9600 baud, as MODE sets by default
    outb(base + UART_INTERRUPTS, 0x00);
    outb(base + UART_LINE, 0x03);   // 8N1
    outb(base + UART_FIFO, 0xC7);   // FIFOs on and cleared
    outb(base + UART_MODEM, 0x03);  // DTR and RTS

    return true;
}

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