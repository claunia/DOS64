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
 * @file ps2mouse.h
 * @brief The PS/2 mouse, on the i8042's auxiliary port and IRQ 12.
 */

#ifndef DOS64_KERNEL_DEV_PS2MOUSE_H
#define DOS64_KERNEL_DEV_PS2MOUSE_H

#include <stdbool.h>

/** Looks for a mouse on the auxiliary port, and gives what it reports to the kernel's mouse. */
bool ps2mouse_init(void);

/** Sets how many reports a second the PS/2 mouse sends, one of 10 to 200; 0 stops them. False without a mouse. */
bool ps2mouse_set_rate(uint8_t rate);

#endif  // DOS64_KERNEL_DEV_PS2MOUSE_H