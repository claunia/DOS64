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
 * @file stack.h
 * @brief The stopped program's call stack, its frames chosen, and what DEBUG shows of them: .K, .F and .V (D379).
 *
 * The stack is walked from the stopped program's registers with cfi.c's unwinder, through the call frame information
 * of whichever image holds each address: its .eh_frame, read from the program's memory, where the loader relocated
 * it, or else its .debug_frame, read from the file its debugging information came from. So the walk goes through the
 * program, its DLLs and the C library linked into them; where no image has call frame information, through the frame
 * pointers. A call inlined into a function is a frame of its own, above the function's, as it is in the source.
 * Frames are walked once a stop, when first asked for.
 */

#ifndef DOS64_DEBUG_STACK_H
#define DOS64_DEBUG_STACK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "cfi.h"
#include "expr.h"
#include "source.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define STK_MAX_FRAMES 128

    typedef struct
    {
        cfi_frame           frame;     ///< Its registers: a call inlined into a function shares the function's.
        const src_image    *image;     ///< The image holding its address, or NULL.
        const dbg_function *function;  ///< The function or inlined call it stands for; NULL without debugging info.
        uint32_t            physical;  ///< Its frame on the machine's stack: 0 for the stopped function's.
        bool                inner;     ///< The innermost of its physical frame: its line is where it stopped or calls.
        uint64_t            linked;    ///< Its address looked up, as linked in its image.
    } stk_frame;

    /** The CFI of an image, read when first needed. */
    typedef struct
    {
        bool      made;
        bool      has_eh;
        bool      has_debug;
        cfi_table eh;
        cfi_table debug;
        uint8_t  *eh_bytes;  ///< .eh_frame as read from the program.
    } stk_tables;

    typedef struct
    {
        const src_session *session;
        void              *user;
        bool (*read_memory)(void *user, uint64_t address, void *buffer, size_t size);
        bool (*write_memory)(void *user, uint64_t address, const void *buffer, size_t size);
        /** Sets a register of the stopped program, by its DWARF number: frame 0's are its own. */
        bool (*write_register)(void *user, unsigned reg, uint64_t value);

        stk_tables   tables[SRC_MAX_IMAGES];
        cfi_unwinder unwinder;
        cfi_regs     registers;  ///< The stopped program's.
        bool         stopped;    ///< A program is stopped: registers holds its registers.
        bool         walked;
        stk_frame    frames[STK_MAX_FRAMES];
        size_t       count;
        cfi_status   end;  ///< Why the walk ended: CFI_END at the stack's end.
        size_t       chosen;
    } dbg_stack;

    /** Prepares @p stack for the images of @p session, reaching the program through the callbacks. */
    void stk_init(dbg_stack *stack, const src_session *session, void *user,
                  bool (*read_memory)(void *user, uint64_t address, void *buffer, size_t size),
                  bool (*write_memory)(void *user, uint64_t address, const void *buffer, size_t size),
                  bool (*write_register)(void *user, unsigned reg, uint64_t value));

    /** Forgets the images' CFI and the frames: the session's images changed, or before freeing it. */
    void stk_forget(dbg_stack *stack);

    /** The program stopped with @p registers (DWARF numbers, RIP in 16): frame 0 is chosen again. */
    void stk_stopped(dbg_stack *stack, const cfi_regs *registers);

    /** The program ended: no frames. */
    void stk_ended(dbg_stack *stack);

    /** Walks the stack, once a stop; the number of frames. */
    size_t stk_walk(dbg_stack *stack);

    /** Fills @p env for frame @p index; without a program or such a frame, for the globals alone. */
    void stk_env(dbg_stack *stack, size_t index, dbg_expr_env *env);

    /** The env of the frame chosen. */
    void stk_chosen_env(dbg_stack *stack, dbg_expr_env *env);

    /** Writes frame @p index as .K shows it, with its arguments, file and line. */
    void stk_show_frame(dbg_stack *stack, size_t index, FILE *out);

    /** .K: the call stack. */
    void stk_backtrace(dbg_stack *stack, FILE *out);

    /** .F [n]: chooses frame @p n, or shows the chosen one without it. False for a frame there is not. */
    bool stk_choose(dbg_stack *stack, const char *args, FILE *out);

    /**
     * The file and line of frame @p index, of those walked: where it stopped or calls, or for an inlined call's caller,
     * the call. False without debugging information there.
     */
    bool stk_frame_position(const dbg_stack *stack, size_t index, const char **file, uint32_t *line);

    /** .V: the arguments and locals of the frame chosen. */
    void stk_locals(dbg_stack *stack, FILE *out);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DEBUG_STACK_H