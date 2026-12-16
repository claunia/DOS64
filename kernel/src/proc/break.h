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
 * @file break.h
 * @brief Ctrl-C and Ctrl-Break, and the BREAK setting.
 */

#ifndef DOS64_KERNEL_PROC_BREAK_H
#define DOS64_KERNEL_PROC_BREAK_H

#include <stdbool.h>

/** Registers DOS64_SYS_BREAK and the check after syscalls. */
void break_init(void);

/** BREAK=ON or OFF: whether every syscall, rather than only the console ones, looks for a break. */
void break_set(bool on);

/** Whether BREAK is ON. */
bool break_is_on(void);

/**
 * Handles a break the running program's syscall has seen: shows ^C unless the console input already did, then asks
 * the program's Ctrl-C handler whether to go on. Without a handler, or when it says no, the program ends here.
 */
void break_take(bool shown);

#endif  // DOS64_KERNEL_PROC_BREAK_H