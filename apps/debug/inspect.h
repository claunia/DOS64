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
 * @file inspect.h
 * @brief DEBUG's commands for the stopped program's frames and expressions (D379): .K, .F, .V, .P, .W, .WL, .WC.
 *
 * It holds the call stack and the expressions shown at every stop, and reaches the program through callbacks, so
 * that the host's tests run its commands on images the SDK built with memory of their own. DEBUG tells it when the
 * program stops and when it ends.
 */

#ifndef DOS64_DEBUG_INSPECT_H
#define DOS64_DEBUG_INSPECT_H

#include <stdbool.h>
#include <stdio.h>

#include "stack.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define INSP_MAX_WATCHES 16
#define INSP_WATCH_SIZE  256

    typedef struct
    {
        dbg_stack stack;
        char      watches[INSP_MAX_WATCHES][INSP_WATCH_SIZE];  ///< .W's expressions, "" for a free slot.
    } dbg_inspect;

    /** Prepares @p inspect for the images of @p session; the callbacks are dbg_stack's. */
    void insp_init(dbg_inspect *inspect, const src_session *session, void *user,
                   bool (*read_memory)(void *user, uint64_t address, void *buffer, size_t size),
                   bool (*write_memory)(void *user, uint64_t address, const void *buffer, size_t size),
                   bool (*write_register)(void *user, unsigned reg, uint64_t value));

    /** The session's images changed: a program was loaded. */
    void insp_images_changed(dbg_inspect *inspect);

    /** The program stopped with @p registers: frame 0 is chosen, and the .W expressions are shown. */
    void insp_stopped(dbg_inspect *inspect, const cfi_regs *registers, FILE *out);

    /** The program ended. */
    void insp_ended(dbg_inspect *inspect);

    /** Runs @p line when it is one of its commands; false when it is not, or for a syntax error. */
    bool insp_command(dbg_inspect *inspect, const char *line, FILE *out);

    /** A breakpoint's condition, in frame 0 of the stopped program: see dbg_expr_truth(). */
    bool insp_truth(dbg_inspect *inspect, const char *text, bool *truth, char *error, size_t error_size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DEBUG_INSPECT_H