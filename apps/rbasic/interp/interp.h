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
 * @file interp.h
 * @brief RBASIC's interpreter: a machine of slots that runs the IR with the runtime (D319, D323).
 *
 * rbi_new() makes a machine for a checked program (check/check.h): its global slots, with the $STATIC arrays
 * allocated, its string space, and the console it prints to and reads from. rbi_run() runs it until it ends, stops
 * (STOP), fails with a run-time error, a number of statements has run, or the hook asks it to break; it can then be run
 * on from where it is, which is how the IDE's debugger steps. The machine never jumps out of a function: a run-time
 * error is returned, with its number and its statement (rbir_program's stmts: its line).
 *
 * The console is a set of callbacks, so that the text screen, a compiled program's runtime and the tests each give
 * their own: PRINT's text, its new lines, the cursor's column for PRINT's commas and TAB, and the lines and keys typed.
 */

#ifndef RBASIC_INTERP_INTERP_H
#define RBASIC_INTERP_INTERP_H

#include "ir/ir.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** Where PRINT writes and INPUT reads. Every callback but write and newline may be NULL. */
    typedef struct
    {
        void *ctx;
        /** Writes text at the cursor, which moves on and wraps to the next line at the screen's width. */
        void (*write)(void *ctx, const uint8_t *text, size_t len);
        /** Moves the cursor to the start of the next line. */
        void (*newline)(void *ctx);
        /** The cursor's column, from 1. NULL: the machine counts what it wrote. */
        int (*column)(void *ctx);
        /** The width of the screen's lines. NULL: 80. */
        int (*width)(void *ctx);
        /**
         * Reads a line typed at the cursor, echoing it; ends with the cursor on the next line, or after the text when
         * @p stay is true (INPUT ;). Returns false when there is no more input.
         */
        bool (*read_line)(void *ctx, uint8_t *buf, size_t cap, size_t *len, bool stay);
        /** INKEY$: the key waiting, 1 or 2 bytes (0 and a scan code for an extended key), 0 when there is none. */
        int (*read_key)(void *ctx, uint8_t key[2]);
        /** TIMER: seconds since midnight. NULL: the C library's clock. */
        double (*timer)(void *ctx);
    } rbi_console;

    /** Why rbi_run() returned. */
    typedef enum
    {
        RBI_END,    ///< The program ended: END, SYSTEM or its last line
        RBI_STOP,   ///< STOP
        RBI_ERROR,  ///< A run-time error: rbi_error() and rbi_stmt()
        RBI_STEPS,  ///< The number of statements given ran; the next is rbi_stmt()
        RBI_BREAK,  ///< The hook asked to break before statement rbi_stmt()
    } rbi_status;

    typedef struct rbi_machine rbi_machine;

    /**
     * A machine for @p prog, which must outlive it, printing to @p con, with a string space of @p string_space bytes
     * (0: QBasic's own, about 60 KB less what the program uses). NULL if out of memory.
     */
    rbi_machine *rbi_new(const rbir_program *prog, const rbi_console *con, size_t string_space);
    void         rbi_free(rbi_machine *m);

    /**
     * Runs the program from where it is: until it ends, stops, fails, or @p steps statements have started (0: no
     * limit). Each statement mark counts one; the hook, if any, is called at each mark first.
     */
    rbi_status rbi_run(rbi_machine *m, uint64_t steps);

    /** The run-time error's number, after RBI_ERROR. */
    int      rbi_error(const rbi_machine *m);
    /** The statement the machine is at: the one that failed or stopped, or the next to run. */
    uint32_t rbi_stmt(const rbi_machine *m);
    /** The depth of procedure calls, 0 in the main module: Procedure Step steps over deeper statements. */
    uint32_t rbi_depth(const rbi_machine *m);

    /**
     * Calls @p hook at every statement mark before the statement runs; when it returns true the machine stops there
     * with RBI_BREAK, and rbi_run() starts again with that statement without calling the hook for it once more.
     */
    void rbi_set_hook(rbi_machine *m, bool (*hook)(void *ctx, uint32_t stmt), void *ctx);

/** The deepest procedure calls go before "Out of stack space". */
#define RBI_MAX_DEPTH 2000

/** The error of calls nested too deeply, which QBasic reports as "Out of stack space" and ERROR 28 does not show. */
#define RBI_ERR_OUT_OF_STACK 28

    /** The message QBasic shows for a run-time error the machine stopped with. */
    const char *rbi_error_text(int err);

#ifdef __cplusplus
}
#endif

#endif