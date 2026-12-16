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
 * @file hpet.h
 * @brief High Precision Event Timer, used as a clock to calibrate the other timers.
 */

#ifndef DOS64_KERNEL_DEV_HPET_H
#define DOS64_KERNEL_DEV_HPET_H

#include <stdbool.h>
#include <stdint.h>

/** Maps and starts the HPET described by ACPI. Returns false when there is none. */
bool hpet_init(void);

/** True when hpet_init() succeeded. */
bool hpet_available(void);

/** Busy-waits for @p microseconds. */
void hpet_delay_us(uint64_t microseconds);

/** Microseconds the HPET has counted, from whenever it started; 0 without an HPET. */
uint64_t hpet_microseconds(void);

#endif  // DOS64_KERNEL_DEV_HPET_H