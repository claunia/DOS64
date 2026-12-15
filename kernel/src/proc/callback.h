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
 * @file callback.h
 * @brief Calling into programs: Ctrl-C and critical-error handlers, and TSR hooks.
 */

#ifndef DOS64_KERNEL_PROC_CALLBACK_H
#define DOS64_KERNEL_PROC_CALLBACK_H

#include <stdbool.h>
#include <stdint.h>

struct process;

/** Makes the return trampoline and registers DOS64_SYS_CALLBACK_RETURN. */
void callback_init(void);

/**
 * Calls @p function of process @p p as a Microsoft x64 function with four arguments, on the process's hook stack, and
 * waits for it to return. One callback at a time per process.
 * @param returned Set when the function returned; false when it ended its program, faulted, or could not be called.
 * @return What the function returned.
 */
int64_t callback_call(struct process *p, uint64_t function, uint64_t a, uint64_t b, uint64_t c, uint64_t d,
                      bool *returned);

/**
 * Calls @p function like callback_call(), but on the stack ending at @p stack_top rather than the hook stack: for a
 * DLL's entry point and TLS callbacks, which run on the program's stack around its start and end.
 */
int64_t callback_call_on_stack(struct process *p, uint64_t stack_top, uint64_t function, uint64_t a, uint64_t b,
                               uint64_t c, bool *returned);

#endif  // DOS64_KERNEL_PROC_CALLBACK_H