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
 * @file pic.c
 * @brief Legacy 8259 programmable interrupt controllers.
 */

#include "arch/pic.h"
#include "arch/cpu.h"

#define PIC1_COMMAND 0x20
#define PIC1_DATA    0x21
#define PIC2_COMMAND 0xA0
#define PIC2_DATA    0xA1
#define PIC_EOI      0x20

void pic_init(uint8_t base)
{
    outb(PIC1_COMMAND, 0x11);  // Initialise, expect ICW4
    io_wait();
    outb(PIC2_COMMAND, 0x11);
    io_wait();
    outb(PIC1_DATA, base);  // Vector bases
    io_wait();
    outb(PIC2_DATA, base + 8);
    io_wait();
    outb(PIC1_DATA, 0x04);  // Slave on IRQ 2
    io_wait();
    outb(PIC2_DATA, 0x02);  // Slave identity
    io_wait();
    outb(PIC1_DATA, 0x01);  // 8086 mode
    io_wait();
    outb(PIC2_DATA, 0x01);
    io_wait();
    outb(PIC1_DATA, 0xFB);  // Everything masked except the cascade
    outb(PIC2_DATA, 0xFF);
}

void pic_set_masked(uint8_t irq, int masked)
{
    uint16_t port  = irq < 8 ? PIC1_DATA : PIC2_DATA;
    uint8_t  bit   = 1 << (irq & 7);
    uint8_t  value = inb(port);

    outb(port, masked ? value | bit : value & ~bit);
}

void pic_end_of_interrupt(uint8_t irq)
{
    if(irq >= 8) outb(PIC2_COMMAND, PIC_EOI);

    outb(PIC1_COMMAND, PIC_EOI);
}