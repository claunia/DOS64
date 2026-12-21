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
 * @file hooks.h
 * @brief TSR hooks and multiplex services: what hooking interrupt vectors and INT 2Fh were for DOS programs.
 */

#ifndef DOS64_KERNEL_PROC_HOOKS_H
#define DOS64_KERNEL_PROC_HOOKS_H

#include <stdbool.h>
#include <stdint.h>

/** Registers the hook and service syscalls and the safe points where hooks run. */
void hooks_init(void);

/** Runs the Ctrl-C hooks; true when one of them swallows the break. */
bool hooks_ctrl_c(void);

/**
 * A single floppy drive is to be letter @p letter, 0 for A:, from @p current: calls the DOS64_HOOK_FLOPPY hooks, true
 * when one asked for the diskette itself, so that the kernel does not.
 */
bool hooks_floppy(int letter, int current);

/** Removes the hooks and services of a process that ends without staying resident. */
void hooks_process_ended(uint64_t process_id);

#endif  // DOS64_KERNEL_PROC_HOOKS_H