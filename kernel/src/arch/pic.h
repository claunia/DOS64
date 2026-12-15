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
 * @file pic.h
 * @brief Legacy 8259 programmable interrupt controllers.
 */

#ifndef DOS64_KERNEL_ARCH_PIC_H
#define DOS64_KERNEL_ARCH_PIC_H

#include <stdint.h>

/** Moves the PICs' vectors to @p base and @p base + 8, away from the exceptions, and masks every line. */
void pic_init(uint8_t base);

/** Unmasks (enables) or masks an ISA IRQ line. */
void pic_set_masked(uint8_t irq, int masked);

/** Acknowledges an ISA IRQ. */
void pic_end_of_interrupt(uint8_t irq);

#endif  // DOS64_KERNEL_ARCH_PIC_H