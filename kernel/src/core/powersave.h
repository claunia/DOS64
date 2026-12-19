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
 * @brief Power management, as MS-DOS's POWER gave it (D205): halting programs that poll, and the power sources.
 */

#ifndef DOS64_KERNEL_CORE_POWERSAVE_H
#define DOS64_KERNEL_CORE_POWERSAVE_H

#include <stdint.h>

/** After each system call: a call that only polled, and found nothing, may halt the program until an interrupt. */
void power_after_call(uint64_t number, int64_t result);

/** Registers DOS64_SYS_POWER_SETTING and DOS64_SYS_POWER_STATUS. */
void power_syscalls_init(void);

#endif  // DOS64_KERNEL_CORE_POWERSAVE_H