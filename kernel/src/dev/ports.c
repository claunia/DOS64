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
 * @brief Polled parallel ports, for the LPTn devices.
 */

#include "dev/ports.h"
#include "arch/cpu.h"

#define LPT_DATA    0
#define LPT_STATUS  1
#define LPT_CONTROL 2

#define LPT_STATUS_ERROR 0x08  ///< Active low.
#define LPT_STATUS_BUSY  0x80  ///< Active low: set means ready.

/// Polls before giving up, about a tenth of a second.
#define TIMEOUT 100000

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