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
 * @file powersave.h
 * @brief Power management, as MS-DOS's POWER gave it (D205): halting programs that poll, and the power sources; and
 * the power timers (D406).
 */

#ifndef DOS64_KERNEL_CORE_POWERSAVE_H
#define DOS64_KERNEL_CORE_POWERSAVE_H

#include <stdbool.h>
#include <stdint.h>

#include "core/powertimer.h"

/** After each system call: a call that only polled, and found nothing, may halt the program until an interrupt. */
void power_after_call(uint64_t number, int64_t result);

/**
 * Registers DOS64_SYS_POWER_SETTING, DOS64_SYS_POWER_STATUS and DOS64_SYS_POWER_TIMERS, and starts the power timers
 * (D406), all never until CONFIG.SYS or a program sets them.
 */
void power_syscalls_init(void);

/**
 * A key or a mouse movement, for the power timers; from interrupts too. True when it showed a blank screen again: a
 * key that wakes the screen is not typed.
 */
bool power_input(void);

/** Sets the power timers, from CONFIG.SYS's POWERSAVE=: false for times this computer cannot keep. */
bool power_timers_configure(const power_timer_settings *settings);

#endif  // DOS64_KERNEL_CORE_POWERSAVE_H