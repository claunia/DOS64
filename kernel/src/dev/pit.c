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
 * @file pit.c
 * @brief 8254 programmable interval timer.
 */

#include "dev/pit.h"
#include "arch/cpu.h"

#define PIT_CHANNEL0 0x40
#define PIT_CHANNEL2 0x42
#define PIT_COMMAND  0x43
#define PORT_B       0x61  ///< Channel 2 gate (bit 0), speaker (bit 1) and output (bit 5)

void pit_wait_10ms(void)
{
    uint16_t count = PIT_FREQUENCY / 100;

    // Gate on, speaker off; channel 2 in mode 0 counts down once and raises its output at zero.
    outb(PORT_B, (inb(PORT_B) & ~0x02) | 0x01);
    outb(PIT_COMMAND, 0xB0);
    outb(PIT_CHANNEL2, count & 0xFF);
    outb(PIT_CHANNEL2, count >> 8);

    while(!(inb(PORT_B) & 0x20)) cpu_pause();

    outb(PORT_B, inb(PORT_B) & ~0x01);
}

void pit_start_periodic(uint32_t hz)
{
    uint32_t divisor = PIT_FREQUENCY / hz;

    outb(PIT_COMMAND, 0x34);  // Channel 0, low then high byte, mode 2 (rate generator)
    outb(PIT_CHANNEL0, divisor & 0xFF);
    outb(PIT_CHANNEL0, (divisor >> 8) & 0xFF);
}

void pit_speaker_on(uint32_t hz)
{
    uint32_t divisor = PIT_FREQUENCY / (hz ? hz : 1);

    if(divisor < 1) divisor = 1;

    if(divisor > 0xFFFF) divisor = 0xFFFF;

    outb(PIT_COMMAND, 0xB6);  // Channel 2, low then high byte, mode 3 (square wave)
    outb(PIT_CHANNEL2, divisor & 0xFF);
    outb(PIT_CHANNEL2, (divisor >> 8) & 0xFF);
    outb(PORT_B, inb(PORT_B) | 0x03);
}

void pit_speaker_off(void) { outb(PORT_B, inb(PORT_B) & ~0x03); }