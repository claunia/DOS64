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
 * @file program.h
 * @brief A program as QBasic keeps it: the main module's lines and each SUB's and FUNCTION's (D320).
 *
 * A program is a list of procedures, the first the main module, each a list of parsed lines (front.h). Loading a
 * file splits it as QBasic does: a SUB or FUNCTION takes its lines to its END SUB or END FUNCTION, with the comments,
 * blank lines and DEFtype statements just before it; what follows an END SUB goes back to the main module. Saving
 * writes it as QBasic does: the DECLAREs QBasic adds first, the main module, then each procedure in the order of
 * their names, each after a blank line, and a blank line last, lines ending in CR LF.
 */

#ifndef RBASIC_FRONT_PROGRAM_H
#define RBASIC_FRONT_PROGRAM_H

#include "front/front.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** A procedure, or the main module: its lines. */
    typedef struct
    {
        uint32_t    name;         ///< The procedure's name, RBF_NO_NAME for the main module
        rbf_keyword kind;         ///< RBF_KW_SUB, RBF_KW_FUNCTION, or RBF_KW_NONE for the main module
        uint32_t    order;        ///< When it was made: the order of the DECLAREs QBasic adds
        uint8_t     deftype[26];  ///< The DEFtype of each letter where its first line is, as an rb_type
        rbf_line  **lines;
        uint32_t    nlines;
        uint32_t    cap;
    } rbf_proc;

    /** A program: its names and its procedures, procs[0] being the main module. */
    typedef struct
    {
        rbf_names *names;
        rbf_proc **procs;
        uint32_t   nprocs;
        uint32_t   cap;
        uint32_t   made;  ///< Procedures made so far, for their order
    } rbf_program;

    /** An empty program: a main module without lines. NULL if out of memory. */
    rbf_program *rbf_program_new(void);
    void         rbf_program_free(rbf_program *prog);

    /**
     * Loads a file's text into an empty program, line by line, parsing each line as QBasic does when it loads a file:
     * a line with an error is kept as typed. False if out of memory.
     */
    bool rbf_program_load(rbf_program *prog, const char *text, size_t len);

    /**
     * Adds the DECLAREs QBasic adds when it saves: one for each FUNCTION and each SUB called that the main module does
     * not declare, first in the main module, in the order the procedures were made. False if out of memory.
     */
    bool rbf_program_add_declares(rbf_program *prog);

    /**
     * The program's text as QBasic saves it, from malloc(), with its length in @p len; adds the DECLAREs first. NULL
     * if out of memory.
     */
    char *rbf_program_save(rbf_program *prog, size_t *len);

    /** The procedure named @p name, or NULL. */
    rbf_proc *rbf_program_find(const rbf_program *prog, uint32_t name);

    /** Makes an empty procedure, with the main module's DEFtypes as QBasic gives a new one. NULL if out of memory. */
    rbf_proc *rbf_program_add_proc(rbf_program *prog, rbf_keyword kind, uint32_t name);

    /** Removes a procedure and its lines. */
    void rbf_program_remove_proc(rbf_program *prog, rbf_proc *proc);

    /**
     * Parses @p text and puts it in @p proc at @p index, before the line there (at the end if @p index is the number
     * of lines). The line, with its error if it has one, or NULL if out of memory.
     */
    rbf_line *rbf_program_insert_line(rbf_program *prog, rbf_proc *proc, uint32_t index, const char *text, size_t len);

    /** Parses @p text and puts it in place of line @p index of @p proc, as when the cursor leaves an edited line. */
    rbf_line *rbf_program_replace_line(rbf_program *prog, rbf_proc *proc, uint32_t index, const char *text, size_t len);

    /** Removes line @p index of @p proc. */
    void rbf_program_delete_line(rbf_proc *proc, uint32_t index);

#ifdef __cplusplus
}
#endif

#endif