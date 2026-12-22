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
 * @file internal.h
 * @brief What the interpreter's files share: the machine, its frames and cells (D323).
 */

#ifndef RBASIC_INTERP_INTERNAL_H
#define RBASIC_INTERP_INTERNAL_H

#include "interp/interp.h"
#include "runtime/format.h"
#include "runtime/number.h"
#include "runtime/string.h"

/** QBasic's string space, about what it leaves a small program. */
#define RBI_STRING_SPACE 60000

/** A slot's cell: a value of its type, a string descriptor, or an address. */
typedef union
{
    int16_t  i;
    int32_t  l;
    float    f;
    double   d;
    rbrt_str s;
    void    *p;
} rbi_cell;

/** A call of a procedure. */
typedef struct rbi_frame rbi_frame;

struct rbi_frame
{
    const rbir_proc *proc;
    rbi_cell        *cells;
    rbi_frame       *caller;
    uint32_t         ret_pc;    ///< Where the caller goes on
    int32_t          dst;       ///< The caller's slot for a function's result
    uint8_t          dst_type;  ///< Its type
    uint32_t         gosub;     ///< The GOSUB stack's depth when the frame was made: its RETURNs go no lower
};

struct rbi_machine
{
    const rbir_program *prog;
    rbi_console         con;
    rbrt_heap           heap;
    void               *heap_mem;
    rbrt_rnd_state      rnd;
    rbi_cell           *globals;
    rbi_frame          *frame;
    uint32_t            depth;
    uint32_t            pc;
    uint32_t            stmt;
    int                 error;
    bool                done;
    rbi_status          done_status;
    bool                resume_mark;  ///< Run the statement at pc without calling the hook for its mark again
    uint32_t           *gosub;
    uint32_t            ngosub;
    uint32_t            cgosub;
    uint32_t            data;    ///< The next DATA item READ reads
    int                 column;  ///< The cursor's column when the console does not say it
    rbrt_using using;
    bool (*hook)(void *ctx, uint32_t stmt);
    void *hook_ctx;
};

void    *rbi_addr(rbi_machine *m, int32_t op);
void    *rbi_obj(rbi_machine *m, int32_t op);
rbrt_num rbi_num(rbi_machine *m, int32_t op, rbir_type t);
int      rbi_set_num(rbi_machine *m, int32_t op, rbir_type t, rbrt_num n);
/** Runs an RT instruction at @p pc, its ARGs after it. */
int      rbi_runtime(rbi_machine *m, const rbir_insn *in, uint32_t pc);

#endif