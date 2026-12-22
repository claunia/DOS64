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
 * @file check.h
 * @brief RBASIC's checker: a whole program checked as QBasic checks it before it runs, and lowered to the IR (D323).
 *
 * rbc_check() puts the lines of a program (front/program.h) together: it resolves every name to a variable, an
 * array's element, a record's element, a constant or a call, gives each expression its type, matches the blocks
 * (IF, SELECT CASE, FOR, DO, WHILE, DEF FN) and the labels, and writes the IR (ir/ir.h) that the interpreter runs
 * and the compiler translates. What it finds wrong is reported as QBasic reports it before running a program: its
 * message, and the line and the token QBasic highlights. A line with a syntax error is reported with its own message,
 * as QBasic does when the program is run.
 */

#ifndef RBASIC_CHECK_CHECK_H
#define RBASIC_CHECK_CHECK_H

#include "front/program.h"
#include "ir/ir.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** The messages QBasic 1.1 gives for a program it will not run, measured on it. */
#define RBC_MESSAGE_LIST(X)                                                             \
    X(NONE, "")                                                                         \
    X(OUT_OF_MEMORY, "Out of memory")                                                   \
    X(DUPLICATE_DEFINITION, "Duplicate definition")                                     \
    X(ARRAY_ALREADY_DIMENSIONED, "Array already dimensioned")                           \
    X(ARRAY_NOT_DEFINED, "Array not defined")                                           \
    X(WRONG_DIMENSIONS, "Wrong number of dimensions")                                   \
    X(TYPE_MISMATCH, "Type mismatch")                                                   \
    X(OVERFLOW, "Overflow")                                                             \
    X(DIVISION_BY_ZERO, "Division by zero")                                             \
    X(ILLEGAL_FUNCTION_CALL, "Illegal function call")                                   \
    X(LABEL_NOT_DEFINED, "Label not defined")                                           \
    X(DUPLICATE_LABEL, "Duplicate label")                                               \
    X(NEXT_WITHOUT_FOR, "NEXT without FOR")                                             \
    X(FOR_WITHOUT_NEXT, "FOR without NEXT")                                             \
    X(BLOCK_IF_WITHOUT_END_IF, "Block IF without END IF")                               \
    X(ELSE_WITHOUT_IF, "ELSE without IF")                                               \
    X(END_IF_WITHOUT_BLOCK_IF, "END IF without block IF")                               \
    X(DO_WITHOUT_LOOP, "DO without LOOP")                                               \
    X(LOOP_WITHOUT_DO, "LOOP without DO")                                               \
    X(WHILE_WITHOUT_WEND, "WHILE without WEND")                                         \
    X(WEND_WITHOUT_WHILE, "WEND without WHILE")                                         \
    X(SELECT_WITHOUT_END_SELECT, "SELECT without END SELECT")                           \
    X(CASE_WITHOUT_SELECT, "CASE without SELECT")                                       \
    X(END_SELECT_WITHOUT_SELECT, "END SELECT without SELECT")                           \
    X(DEF_WITHOUT_END_DEF, "DEF without END DEF")                                       \
    X(END_DEF_WITHOUT_DEF, "END DEF without DEF")                                       \
    X(TYPE_WITHOUT_END_TYPE, "TYPE without END TYPE")                                   \
    X(END_TYPE_WITHOUT_TYPE, "END TYPE without TYPE")                                   \
    X(EXIT_DO_NOT_IN_DO, "EXIT DO not within DO...LOOP")                                \
    X(EXIT_NOT_IN_FOR, "EXIT not within FOR...NEXT")                                    \
    X(ARGUMENT_COUNT, "Argument-count mismatch")                                        \
    X(PARAMETER_TYPE, "Parameter type mismatch")                                        \
    X(SUBPROGRAM_NOT_DEFINED, "Subprogram not defined")                                 \
    X(FUNCTION_NOT_DEFINED, "Function not defined")                                     \
    X(ELEMENT_NOT_DEFINED, "Element not defined")                                       \
    X(TYPE_NOT_DEFINED, "Type not defined")                                             \
    X(VARIABLE_REQUIRED, "Variable required")                                           \
    X(INVALID_CONSTANT, "Invalid constant")                                             \
    X(EXPECTED_STAR, "Expected: *")                                                     \
    X(STATEMENT_ILLEGAL_IN_TYPE, "Statement illegal in TYPE block")                     \
    X(ILLEGAL_IN_PROCEDURE, "Illegal in procedure or DEF FN")                           \
    X(ILLEGAL_OUTSIDE_PROCEDURE, "Illegal outside of SUB, FUNCTION or DEF FN")          \
    X(ILLEGAL_OUTSIDE_SUB, "Illegal outside of SUB/FUNCTION")                           \
    X(ELEMENT_OUTSIDE_TYPE, "Statement illegal outside TYPE block")                     \
    X(STATEMENTS_BEFORE_CASE, "Statements/labels illegal between SELECT CASE and CASE") \
    X(SUBSCRIPT_OUT_OF_RANGE, "Subscript out of range")

#define RBC_MSG_ENUM(id, text) RBC_MSG_##id,

    /** A message of the checker. */
    typedef enum
    {
        RBC_MESSAGE_LIST(RBC_MSG_ENUM) RBC_MSG_COUNT
    } rbc_msg;

#undef RBC_MSG_ENUM

    const char *rbc_msg_text(rbc_msg msg);

    /** What is wrong with a program, and where. */
    typedef struct
    {
        rbc_msg     msg;     ///< The checker's message, RBC_MSG_NONE for a syntax error
        rbf_msg     syntax;  ///< A line's syntax error, when msg is RBC_MSG_NONE
        const char *text;    ///< The message's words
        uint32_t    proc;    ///< The procedure of the program (rbf_program's procs)
        uint32_t    line;    ///< The line in it
        uint32_t    token;   ///< The token QBasic highlights, UINT32_MAX for a syntax error
        uint16_t    col;     ///< Its column: in the listing, or as typed for a syntax error
    } rbc_error;

    /**
     * Checks @p prog and lowers it to the IR. On success returns true and the program in @p out, which the caller
     * frees with rbir_program_free(); otherwise false, with what is wrong in @p err.
     */
    bool rbc_check(const rbf_program *prog, rbir_program **out, rbc_error *err);

#ifdef __cplusplus
}
#endif

#endif