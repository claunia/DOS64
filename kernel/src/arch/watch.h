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
 * @brief The debug registers' values for a debugged program's watchpoints: DR0 to DR3 and DR7, and what DR6 says.
 *
 * Pure arithmetic, unit tested on the host; user.c loads the values into the processor.
 */

#ifndef DOS64_KERNEL_ARCH_WATCH_H
#define DOS64_KERNEL_ARCH_WATCH_H

#include <stdbool.h>
#include <stdint.h>

#include <dos64/syscalls.h>

#define WATCH_COUNT    4
#define WATCH_DR6_HITS 0xFULL                    ///< B0 to B3: the breakpoint conditions met.
#define WATCH_DR6_STEP 0x4000ULL                 ///< BS: a single step (TF).
#define WATCH_DR6_IDLE 0xFFFF0FF0ULL             ///< What DR6 is cleared to: no condition met, the reserved bits set.
#define WATCH_SYSTEM   DOS64_DEBUG_WATCH_SYSTEM  ///< Set off by the kernel, working for the program.

/** The four watchpoints of a program, as the debug registers hold them. */
typedef struct
{
    uint64_t address[WATCH_COUNT];  ///< DR0 to DR3.
    uint64_t dr7;                   ///< 0 when none is set.
} watch_set;

/**
 * Sets watchpoint @p index of @p set to @p kind (DOS64_WATCH_*, DOS64_WATCH_OFF clearing it) on @p bytes (1, 2, 4 or
 * 8; 1 for DOS64_WATCH_EXECUTE) at @p address, a user address aligned to them. Returns false, changing nothing, for
 * anything else.
 */
bool watch_set_one(watch_set *set, unsigned index, uint64_t address, uint64_t bytes, unsigned kind);

/** The watchpoints of @p dr7 that fired by @p dr6: bit n for watchpoint n, only those enabled. */
unsigned watch_hits(uint64_t dr6, uint64_t dr7);

/** True when watchpoint @p index of @p dr7 is enabled on execution. */
bool watch_is_execute(uint64_t dr7, unsigned index);

#endif  // DOS64_KERNEL_ARCH_WATCH_H