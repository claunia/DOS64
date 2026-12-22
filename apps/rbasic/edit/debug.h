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
 * @file debug.h
 * @brief The debugger without its screen: breakpoints, where Step and Procedure Step stop, and the Immediate window's
 *        lines in a stopped program (D336).
 *
 * QBasic 1.1's debugger, as it was measured: Step (F8) stops before every statement, into procedures too; Procedure
 * Step (F10) before the next statement of the procedure it is in or of one it returns to; a breakpoint (F9) is a line,
 * drawn in the breakpoint colour, where a running program stops before the line's first statement it comes to. The
 * IDE gives the interpreter's hook (interp/interp.h's rbi_set_hook) the line of each statement and asks
 * rbe_debug_stop() whether to stop there.
 *
 * A line typed in the Immediate window while the program is stopped runs among the stopped program's variables: those
 * of the module, or of the procedure the program stopped in, as QBasic 1.1 does (measured). rbe_debug_immediate() puts
 * the line at the end of that procedure, checks the program again and gives the statements to run, which the
 * interpreter runs with rbi_immediate(); the slots the program had keep their numbers, which it verifies.
 */

#ifndef RBASIC_EDIT_DEBUG_H
#define RBASIC_EDIT_DEBUG_H

#include "check/check.h"
#include "front/program.h"
#include "ir/ir.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** How a program runs on. */
    typedef enum
    {
        RBE_GO,              ///< Until it ends, or comes to a breakpoint (Start, Continue).
        RBE_STEP,            ///< One statement (Step).
        RBE_PROCEDURE_STEP,  ///< One statement of the procedure it is in, its calls run whole (Procedure Step).
    } rbe_run_mode;

    typedef struct
    {
        const rbf_line **lines;  ///< The breakpoints' lines.
        uint32_t         count, cap;
        rbe_run_mode     mode;
        uint32_t         depth;  ///< Procedure Step's depth.
        const rbf_line  *last;   ///< The line of the statement the hook saw last.
        bool             trace;  ///< Trace On.
    } rbe_debug;

    void rbe_debug_init(rbe_debug *d);
    void rbe_debug_free(rbe_debug *d);

    /** F9: sets or clears a breakpoint on a line; whether it is set now. False too when out of memory. */
    bool rbe_debug_toggle(rbe_debug *d, const rbf_line *line);
    /** Whether a line has a breakpoint. */
    bool rbe_debug_has(const rbe_debug *d, const rbf_line *line);
    /** Clear All Breakpoints. */
    void rbe_debug_clear(rbe_debug *d);
    /** Forgets the breakpoints of lines that are no longer in @p prog. */
    void rbe_debug_prune(rbe_debug *d, const rbf_program *prog);

    /** Starts running in @p mode from a statement of line @p at, at procedure depth @p depth. */
    void rbe_debug_go(rbe_debug *d, rbe_run_mode mode, const rbf_line *at, uint32_t depth);
    /** At each statement mark, of line @p line at depth @p depth: whether to stop before it. */
    bool rbe_debug_stop(rbe_debug *d, const rbf_line *line, uint32_t depth);

    /** The line of a statement of a checked program, NULL when out of range. */
    const rbf_line *rbe_debug_line(const rbf_program *prog, const rbir_program *ir, uint32_t stmt);

    /** What rbe_debug_immediate() made. */
    typedef enum
    {
        RBE_IMM_OK,         ///< Run statements first to last of ir.
        RBE_IMM_ERROR,      ///< The line has an error: err.
        RBE_IMM_NEW_SLOTS,  ///< The program's slots would move (a variable new to the module, of a module with
                            ///< procedures): the line cannot run in the stopped program.
        RBE_IMM_EMPTY,      ///< The line has no statement to run.
        RBE_IMM_NO_MEMORY,
    } rbe_imm_status;

    /**
     * The Immediate window's line @p text in the stopped program @p prog, checked as @p old, stopped in the IR
     * procedure @p irproc whose source is procedure @p proc of @p prog: the program checked again with the line at
     * the end of that procedure (before its END SUB or END FUNCTION) and a STOP after it, in @p out, and its
     * statements, @p first to @p last. @p prog is given back as it was.
     */
    rbe_imm_status rbe_debug_immediate(rbf_program *prog, const rbir_program *old, uint32_t proc, uint32_t irproc,
                                       const char *text, size_t len, rbir_program **out, uint32_t *first,
                                       uint32_t *last, rbc_error *err);

#ifdef __cplusplus
}
#endif

#endif