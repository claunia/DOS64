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
 * @file cont.h
 * @brief Edit and continue: how a stopped program goes on after an edit, or why it must start again (D340).
 *
 * QBasic 1.1 lets a stopped program go on after most edits, with its variables, and asks "You will have to restart
 * your program after this edit. Proceed anyway?" before the others, as the line is left (measured). The IDE takes a
 * snapshot of the program's lines when it makes a machine (rbe_snapshot_take()); after an edit it checks the program
 * again and rbe_cont_plan() compares the two: the lines kept, changed, put in and taken away, each procedure's, by
 * their text; the statements of the lines kept, the IR's procedures by their names, and the variables by their names
 * and types, the FOR loops' and SELECT CASE's hidden slots by the statement that sets them. The plan is what
 * interp/interp.h's rbi_remap_program() follows to move the machine; it refuses when a place the machine must come back
 * to is on a line changed.
 *
 * An edit asks for a restart, as QBasic 1.1 asked, when a line changed, put in or taken away declares something: CONST,
 * DEF FN, DEFtype, COMMON, DATA, DECLARE, OPTION BASE, a SUB or FUNCTION line (its parameters, or a new procedure), and
 * DIM, except a DIM put in without AS; when a procedure is made or goes; when a variable kept changes its type or its
 * $STATIC bounds; and when the program the machine is in must come back to a line that changed (the line of a CALL or
 * a GOSUB being run). The place the program stopped at moves with its statement; to the start of its line when the
 * line changed, and to the next statement when its own was taken away, as QBasic goes on.
 */

#ifndef RBASIC_EDIT_CONT_H
#define RBASIC_EDIT_CONT_H

#include "front/program.h"
#include "interp/interp.h"
#include "ir/ir.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** A procedure's lines as they were listed when the machine was made. */
    typedef struct
    {
        uint32_t    name;
        rbf_keyword kind;
        char      **lines;
        uint32_t    nlines;
    } rbe_snap_proc;

    /** The program's lines as the stopped machine's IR was checked from. */
    typedef struct
    {
        rbe_snap_proc *procs;
        uint32_t       nprocs;
    } rbe_snapshot;

    /** Takes the snapshot of @p prog, freeing the one @p s had. False if out of memory (then @p s is empty). */
    bool rbe_snapshot_take(rbe_snapshot *s, const rbf_program *prog);
    void rbe_snapshot_free(rbe_snapshot *s);

    /** Whether a stopped program can go on after an edit. */
    typedef enum
    {
        RBE_CONT_OK,       ///< The plan is made: rbi_remap_program() with its remap.
        RBE_CONT_RESTART,  ///< The program must start again: QBasic's question.
        RBE_CONT_NO_MEMORY,
    } rbe_cont_status;

    /** How the old program's IR maps to the new one's. */
    typedef struct
    {
        const rbir_program *old, *ir;
        uint32_t           *procs;     ///< The new IR procedure of each old one
        uint32_t           *globals;   ///< The old global of each new one
        uint32_t          **slots;     ///< For each new IR procedure, the old slot of each of its slots
        uint32_t           *stmts;     ///< The new statement of each old one on a line kept
        uint32_t           *first;     ///< For an old statement on a line changed: the new line's first statement
        uint32_t           *pair;      ///< For an old statement on a line changed: the new one in its place
        uint8_t            *state;     ///< Each old statement's line: kept, changed or gone
        uint32_t          **by_insn;   ///< Each old IR procedure's statements in the order of their code
        uint32_t           *nby_insn;  ///< Their numbers
        rbi_remap           remap;     ///< For rbi_remap_program()
    } rbe_plan;

    /**
     * The plan for the program @p prog, checked as @p ir after an edit, of the stopped machine's program @p old,
     * checked from @p snap. RBE_CONT_OK with @p plan to free with rbe_plan_free(); otherwise nothing to free.
     */
    rbe_cont_status rbe_cont_plan(rbe_plan *plan, const rbe_snapshot *snap, const rbir_program *old,
                                  const rbf_program *prog, const rbir_program *ir);
    void            rbe_plan_free(rbe_plan *plan);

    /** QBasic 1.1's question before an edit that the stopped program cannot go on after. */
#define RBE_CONT_QUESTION "You will have to restart your program after this edit. Proceed anyway?"

#ifdef __cplusplus
}
#endif

#endif