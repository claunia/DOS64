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
 * @file work.h
 * @brief Deferred work and the idle loop.
 *
 * Interrupt handlers do as little as possible and queue the rest with work_defer(). Queued work runs, with interrupts
 * enabled, from the idle loop and, later, on the way back from system calls.
 */

#ifndef DOS64_KERNEL_CORE_WORK_H
#define DOS64_KERNEL_CORE_WORK_H

#include <stdint.h>

#include <stdbool.h>

typedef void (*work_function)(void *argument);

/** Queues @p function to run later. Safe from interrupt handlers. Returns false when the queue is full. */
bool work_defer(work_function function, void *argument);

/** Runs everything queued, including work queued meanwhile. */
void work_run_pending(void);

/**
 * Queues @p function to run at the next safe point, the start of a system call, when no kernel operation is half done:
 * for changes that an operation in progress must not see, such as a drive going away. Not from interrupt handlers.
 * Returns false when the queue is full.
 */
bool work_defer_safe(work_function function, void *argument);

/** Runs what work_defer_safe() queued, in order; called at the safe points. */
void work_run_safe(void);

/**
 * Runs queued work, then halts the CPU until the next interrupt if nothing more was queued. Code waiting for input or
 * a device calls this in a loop until what it waits for has happened. Since a work function may itself wait, work can
 * run while another piece of work is in progress: work that must not overlap with itself has to guard against that.
 */
void kernel_wait(void);

/** Microseconds the processor spent halted in kernel_wait() since start-up. */
uint64_t work_idle_microseconds(void);

/** Called each time the kernel waits, for the TSR idle and timer hooks; set once at start-up. */
extern void (*work_idle_hook)(void);

/**
 * Marks a wait in the middle of a file system operation, on a disk or a network drive, as DOS's InDOS flag did: the
 * kernel does not call work_idle_hook in the waits until work_busy_leave(), so that no TSR hook runs a file operation
 * on top of a half done one (D156). Calls nest.
 */
void work_busy_enter(void);
void work_busy_leave(void);

/** Whether a file system operation or a command to a drive waits halfway: work that reads a drive waits too. */
bool work_is_busy(void);

/** Runs queued work and halts the CPU until the next interrupt, forever. */
_Noreturn void kernel_idle(void);

#endif  // DOS64_KERNEL_CORE_WORK_H