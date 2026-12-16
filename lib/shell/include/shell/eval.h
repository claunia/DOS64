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
 * @file eval.h
 * @brief 4DOS arithmetic: the expression evaluator of @EVAL, and the numbers IF compares.
 *
 * Numbers have up to 20 digits before the decimal point and 10 after it, as in 4DOS, and are computed exactly in
 * fixed point. The operators, from the highest precedence: parentheses; unary + and -; **; *, /, \ (integer division)
 * and % (modulo); + and -; AND (&), OR (|), XOR (^), << and >>, which act on the integer parts.
 */

#ifndef DOS64_SHELL_EVAL_H
#define DOS64_SHELL_EVAL_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SHELL_EVAL_DECIMALS 10  ///< The most decimals a number has.

    typedef enum
    {
        SHELL_EVAL_OK,
        SHELL_EVAL_SYNTAX,    ///< Not a valid expression.
        SHELL_EVAL_DIVIDE,    ///< Division by zero.
        SHELL_EVAL_OVERFLOW,  ///< More than 20 digits before the decimal point.
        SHELL_EVAL_TOO_LONG,  ///< The result does not fit the buffer.
    } shell_eval_status;

    /**
     * Evaluates @p expression and writes the result in decimal, without leading or trailing zeros, with at least
     * @p min_decimals and at most @p max_decimals decimals (rounded). An =x.y at the end of the expression sets them
     * instead, as in 4DOS: =x alone means =x.x.
     */
    shell_eval_status shell_eval(const char *expression, size_t length, unsigned min_decimals, unsigned max_decimals,
                                 char *out, size_t size);

    /**
     * Whether @p text is a number as IF compares them: an optional sign, digits and at most one decimal point, with
     * at least one digit.
     */
    bool shell_is_number(const char *text, size_t length);

    /** Compares two numbers that shell_is_number accepts: less than, equal to or more than zero. */
    int shell_number_compare(const char *a, size_t a_length, const char *b, size_t b_length);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SHELL_EVAL_H