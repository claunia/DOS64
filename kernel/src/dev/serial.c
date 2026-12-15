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
 * @file serial.c
 * @brief Polled 16550 UART driver for COM1.
 */

#include "dev/serial.h"
#include "arch/cpu.h"

#define COM1 0x3F8

#define REG_DATA        0
#define REG_INTERRUPTS  1
#define REG_FIFO        2
#define REG_LINE        3
#define REG_MODEM       4
#define REG_LINE_STATUS 5

#define LINE_STATUS_DATA_READY 0x01
#define LINE_STATUS_THR_EMPTY  0x20

/// Polls before giving up on a character, so a missing UART cannot hang the kernel.
#define TIMEOUT 100000

void serial_init(void)
{
    outb(COM1 + REG_INTERRUPTS, 0x00);
    outb(COM1 + REG_LINE, 0x80);  // Divisor latch access
    outb(COM1 + REG_DATA, 0x01);  // 115200 baud
    outb(COM1 + REG_INTERRUPTS, 0x00);
    outb(COM1 + REG_LINE, 0x03);   // 8N1
    outb(COM1 + REG_FIFO, 0xC7);   // FIFOs on and cleared
    outb(COM1 + REG_MODEM, 0x03);  // DTR and RTS
}

void serial_putc(char c)
{
    if(c == '\n') serial_putc('\r');

    for(int i = 0; i < TIMEOUT && !(inb(COM1 + REG_LINE_STATUS) & LINE_STATUS_THR_EMPTY); i++) cpu_pause();

    outb(COM1 + REG_DATA, (uint8_t)c);
}

int serial_getc(void)
{
    uint8_t status = inb(COM1 + REG_LINE_STATUS);

    // A missing UART reads as all ones.
    if(status == 0xFF || !(status & LINE_STATUS_DATA_READY)) return -1;

    return inb(COM1 + REG_DATA);
}