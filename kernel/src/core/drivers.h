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
 * @file drivers.h
 * @brief Loadable drivers: the functions DOS64.SYS exports to them, and loading them.
 *
 * DEVICE= in CONFIG.SYS and DOS64_SYS_LOAD_DRIVER load drivers; <dos64/driver.h> is their side of it.
 */

#ifndef DOS64_KERNEL_CORE_DRIVERS_H
#define DOS64_KERNEL_CORE_DRIVERS_H

#include <stdint.h>

/**
 * Loads the driver at @p path, with what followed it on its line, and runs its entry point. 0 when it stays loaded,
 * otherwise a negated DOS64_E_* code.
 */
int64_t driver_load(const char *path, const char *arguments);

/** Registers DOS64_SYS_LOAD_DRIVER. */
void drivers_init(void);

#endif  // DOS64_KERNEL_CORE_DRIVERS_H