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
 * @file expr.h
 * @brief C and C++ expressions over the debugged program, in the types of its debugging information (D379).
 *
 * An expression is C's: variables, members (. and ->), indexing, * and &, casts to the program's types and C's own,
 * the arithmetic, bitwise, shift, comparison and logical operators with C's precedence and conversions (&& and ||
 * short-circuit), numbers as C writes them (decimal, 0x hexadecimal, 0 octal, suffixes u, l and ll, floating point,
 * characters in quotes), and registers, $rax or rax as long as no variable has that name. C++ adds a::b for
 * namespaces, classes and enumerations, :: for a global, this, and the members of this by their names alone.
 *
 * Names are looked up as C looks them up: the frame's locals, innermost block first, and arguments; in C++ the members
 * of this, then the function's class and namespaces; then the statics of the function's unit, then the globals of its
 * image, then those of the other images (the program and its DLLs), then any image's statics; then functions,
 * enumerators, exports and registers.
 *
 * The environment (dbg_expr_env) gives the program: its images and their debugging information, its memory, and the
 * frame chosen, whose registers, CFA and function are where locals are found. DEBUG fills it from the stopped program
 * and the frame .F chose; the tests fill it with images the SDK built and memory of their own.
 *
 * Values are shown in their types: integers in decimal, characters with their character, bool as true or false,
 * enumerators by name, pointers in hexadecimal with the string a char pointer points to and the function a code
 * pointer is in, arrays and structures, unions and classes expanded with their members (a class's bases first, as
 * <base> = {...}), char arrays as strings.
 *
 * For breakpoint conditions, dbg_expr_truth() evaluates an expression in a frame and says whether it is true, as
 * C's if would: any condition of .BP calls it with the stopped program's frame 0, and needs nothing else of this
 * file. For watchpoints on variables, dbg_expr_lvalue() gives an expression's address and size in memory.
 */

#ifndef DOS64_DEBUG_EXPR_H
#define DOS64_DEBUG_EXPR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "cfi.h"
#include "source.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** What an expression is evaluated in: the program and the frame chosen. */
    typedef struct dbg_expr_env
    {
        const src_session *session;  ///< The images, with their debugging information and where they were loaded.
        void              *user;     ///< Given to every callback.
        bool (*read_memory)(void *user, uint64_t address, void *buffer, size_t size);
        bool (*write_memory)(void *user, uint64_t address, const void *buffer, size_t size);
        /**
         * Sets a register of the frame by its DWARF number (dwexpr.h): the stopped program's own, in frame 0. NULL
         * where registers cannot be set, as in the frames of callers. The frame's copy in frame is updated with it.
         */
        bool (*write_register)(void *user, unsigned reg, uint64_t value);
        cfi_frame          *frame;     ///< The frame chosen, or NULL without a program: globals only.
        const cfi_unwinder *unwinder;  ///< For the frame's CFA (DW_OP_call_frame_cfa), or NULL.
        /**
         * The function or inlined call whose locals are seen, and its image: NULL to take the innermost at the
         * frame's address. A call inlined into the frame's function is a frame of its own in .K.
         */
        const src_image    *image;
        const dbg_function *function;
    } dbg_expr_env;

    /**
     * .P: evaluates @p text and writes its value in its type, "(type) value", to @p out; "lvalue = expression" sets
     * the lvalue first, converted to its type, and writes its new value. An error is written as a message. False
     * on an error.
     */
    bool dbg_expr_print(const dbg_expr_env *env, const char *text, FILE *out);

    /**
     * Evaluates @p text as a condition: *@p truth is whether it is not zero (a pointer not null, a floating value
     * not 0). False when it cannot be evaluated, with why in @p error, of @p error_size bytes (which may be 0).
     */
    bool dbg_expr_truth(const dbg_expr_env *env, const char *text, bool *truth, char *error, size_t error_size);

    /** Evaluates @p text to a number: an integer, a pointer's address, or a floating value cut to an integer. */
    bool dbg_expr_number(const dbg_expr_env *env, const char *text, uint64_t *value, char *error, size_t error_size);

    /**
     * The address and size of the object @p text names in memory, for a watchpoint on a variable: false, with why,
     * when it is not an object in memory (a value, a register).
     */
    bool dbg_expr_lvalue(const dbg_expr_env *env, const char *text, uint64_t *address, uint64_t *size, char *error,
                         size_t error_size);

    /**
     * Writes variable @p variable of @p image as .V shows it, "type name = value", into @p out of @p size bytes, or
     * with @p brief only "name=value", members and elements left out, as .K shows arguments. The variable's
     * location is taken at the env's frame.
     */
    void dbg_expr_variable_text(const dbg_expr_env *env, const src_image *image, const dbg_variable *variable,
                                bool brief, char *out, size_t size);

    /**
     * Whether variable @p variable of the function is seen at the frame's address @p linked (as linked): an argument
     * always, a local inside the block holding it.
     */
    bool dbg_expr_in_scope(const dbg_info *info, const dbg_variable *variable, uint64_t linked);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DEBUG_EXPR_H