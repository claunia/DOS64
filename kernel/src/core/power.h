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
 * @file power.h
 * @brief Restarting and switching off the machine.
 */

#ifndef DOS64_KERNEL_CORE_POWER_H
#define DOS64_KERNEL_CORE_POWER_H

#include <stdbool.h>
#include <stdint.h>

#define POWER_WAKE_NAME 16  ///< A wake time's name, up to 15 characters.

/** The wake time set under @p name, in UTC seconds since 1970: false when it has none. */
bool power_wake_get(const char *name, int64_t *seconds);

/** Sets the wake time of @p name, in UTC seconds since 1970, or cancels it with 0: false when there is no room. */
bool power_wake_set(const char *name, int64_t seconds);

/** Restarts the machine. */
_Noreturn void power_reboot(void);

/** Switches the machine off, or tells the user it is safe to do so when the firmware cannot. */
_Noreturn void power_off(void);

#endif  // DOS64_KERNEL_CORE_POWER_H