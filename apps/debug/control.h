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
 * @file control.h
 * @brief What DEBUG's source-level commands ask of the debugger (debug.c): the stopped program's registers and memory,
 * its images, and running it, with the breakpoints; and for the full-screen view, its commands, breakpoints and frames.
 */

#ifndef DOS64_DEBUG_CONTROL_H
#define DOS64_DEBUG_CONTROL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <dos64.h>

#include "bp.h"
#include "inspect.h"
#include "source.h"

/** How a run of the program ended. */
typedef enum
{
    CTL_STOPPED,  ///< One step, or one of the run's own breakpoints: nothing was said.
    CTL_SHOWN,    ///< Something else stopped it (a breakpoint of .BP, a watchpoint, Ctrl+Break), which was said.
    CTL_GONE,     ///< It ended, or could not run: it was said.
} ctl_result;

/** The stopped program's registers, which the commands may change. */
dos64_debug_registers *ctl_registers(void);

/** The program's images and their debugging information. */
const src_session *ctl_session(void);

/** Reads the program's memory: the number of bytes read. */
size_t ctl_read(uint64_t address, void *buffer, size_t bytes);

/** The program stopped after a step: its frames are walked again, and the expressions of .W shown. */
void ctl_stopped(void);

/**
 * Runs the program: one instruction with @p step, or else until one of the @p count addresses of @p breaks, a
 * breakpoint of .BP that stops it, or another event, which is said. Breakpoints of .BP whose condition is false, or
 * whose hits have not reached their count, let it run on.
 */
ctl_result ctl_run(bool step, const uint64_t *breaks, size_t count);

/** Runs a line of DEBUG's commands, as typed at its prompt. */
void ctl_execute(const char *line);

/** The breakpoints of .BP. */
bp_table *ctl_breakpoints(void);

/** The frames and the expressions of .W, given the program's registers as they are now. */
dbg_inspect *ctl_inspect(void);

/** Whether a program, loaded or empty, waits to run. */
bool ctl_loaded(void);

/** Whether Q was given: DEBUG ends. */
bool ctl_quitting(void);

#endif