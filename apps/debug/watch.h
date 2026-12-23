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
 * @file watch.h
 * @brief DEBUG's commands for the kernel's watchpoints and the debugged program's modules: .WP, .WPC and .DLL.
 */

#ifndef DOS64_DEBUG_WATCH_H
#define DOS64_DEBUG_WATCH_H

#include <stdbool.h>

#include <dos64.h>

/**
 * .WP [address [W|R|X] [1|2|4|8]]: sets a watchpoint, or lists them. The address may be a register of @p registers,
 * such as RAX. False for a syntax error.
 */
bool watch_command(const char *args, const dos64_debug_registers *registers);

/** .WPC n|*: clears a watchpoint, or all. False for a syntax error. */
bool watch_clear_command(const char *args);

/** .DLL: lists the debugged program's image and its DLLs. False for a syntax error. */
bool modules_command(const char *args);

/** Gives the kernel DEBUG's watchpoints again, for a program just loaded. */
void watch_apply(void);

/** Tells which watchpoint stopped the program, for DOS64_DEBUG_EVENT_WATCHPOINT; false for other events. */
bool watch_report(const dos64_debug_event *event);

#endif  // DOS64_DEBUG_WATCH_H