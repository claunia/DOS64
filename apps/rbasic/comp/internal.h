// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file internal.h
 * @brief What the compiler's files share: the runtime's record of a frame, the running program, and the IR's
 *        serialization (D331).
 */

#ifndef RBASIC_COMP_INTERNAL_H
#define RBASIC_COMP_INTERNAL_H

#include "comp/comp.h"
#include "comp/crt.h"
#include "interp/internal.h"

/**
 * The runtime's record of a frame. A procedure's lies in its native frame, after its cells; a handler's that runs
 * from a procedure with the main module's cells is from malloc(). m->frame points at its rbi_frame, so that the
 * interpreter's runtime functions find the running procedure's cells and instructions as they do in the interpreter.
 */
typedef struct
{
    rbi_frame f;           ///< First: the interpreter's frame
    uintptr_t sp, bp;      ///< RSP and RBP at its statements
    void     *dst;         ///< The caller's storage for a function's result, NULL for none
    uint32_t  saved_stmt;  ///< The caller's statement
    uint32_t  index;       ///< Its procedure's index in the IR: 0 for a handler's
    bool      borrowed;    ///< A handler's frame, from malloc()
} rbx_frame;

struct rbx_ctx
{
    rbx_table        table;  ///< First: the code's R15
    const rbx_image *img;
    rbi_machine     *m;
    rbx_host         rt;
    rbi_gosub       *gosub;
    uint32_t         ngosub, cgosub;
    rbx_layout      *layouts;  ///< Each procedure's frame
    rbi_status       status;
    uint32_t         end_stmt;  ///< The statement the program ended at
    int              error;
    bool             system;
    uint64_t         budget;  ///< Statements left with steps given
    uint32_t         turns;   ///< The host's turns, for Ctrl+Break
    uint64_t         calls;   ///< EXEC's calls
};

#endif