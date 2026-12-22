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
 * @file number.h
 * @brief RBASIC's numbers as QBasic computes them: conversions, operators, math functions, RND (D321).
 *
 * The interpreter and compiled programs share these functions (D319). Each that can fail returns a QBasic error
 * number from common/errors.h, RB_OK when it did not, and writes its result through a pointer; none jumps.
 *
 * What QBasic 1.1 was measured to do, and these functions do:
 *
 * - Conversions to INTEGER and LONG round to the nearest, ties to even (CINT(2.5) is 2, CINT(3.5) is 4, and so is
 *   assigning 2.5 to an INTEGER), and give Overflow when the rounded value does not fit (CINT(32767.5) does not,
 *   CINT(-32768.5) is -32768). FIX truncates and INT rounds down, keeping their argument's type.
 * - SINGLE values within an expression keep more precision than SINGLE: QBasic computes them in the x87's 80-bit
 *   registers and rounds them to SINGLE only when it stores them in a SINGLE variable, prints them (STR$, PRINT) or
 *   makes them bytes (MKS$), where a value too large is Overflow (1E+38 * 10 / 100 is 1E+37, but 1E+38 * 10 is
 *   Overflow once printed). RBASIC keeps them as DOUBLE: an rbrt_num of type SINGLE holds a DOUBLE value, which
 *   rbrt_to_single rounds where QBasic rounds. CSNG only checks the range.
 * - The type of + - * is the wider of the operands', but LONG with SINGLE is DOUBLE. / and ^ are SINGLE for INTEGER
 *   and SINGLE operands, DOUBLE when either is LONG or DOUBLE. \, MOD, NOT, AND, OR, XOR, EQV and IMP round floating
 *   operands to LONG, and are INTEGER when both operands are INTEGER, LONG otherwise. Comparisons give -1 or 0.
 * - INTEGER and LONG results out of range are Overflow (32767% + 1%); a finite SINGLE or DOUBLE result that does not
 *   fit is Overflow, x / 0 is Division by zero but 0 / 0 is Overflow, x \ 0 and x MOD 0 are Division by zero, and 0 ^
 *   negative and negative ^ non-integer are Illegal function call. Results that underflow keep their denormal value
 *   or become 0, and a zero result is never negative.
 * - SQR, EXP, LOG, SIN, COS, TAN and ATN are SINGLE for INTEGER and SINGLE arguments, DOUBLE for LONG and DOUBLE
 *   ones (computed in DOUBLE all the same, as above); SQR of a negative and LOG of 0 or less are Illegal function call,
 * and so are SIN, COS and TAN of 2^31 or more, whose argument is reduced by the x87's 64-bit pi as QBasic's is.
 * - RND is QBasic's 24-bit linear congruential generator, and RANDOMIZE and RND of a negative number seed it as
 *   QBasic does, so that a seeded program draws the same numbers.
 */

#ifndef RBASIC_RUNTIME_NUMBER_H
#define RBASIC_RUNTIME_NUMBER_H

#include "common/rbasic.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** A number of one of QBasic's four numeric types: a SINGLE's value is a DOUBLE, rounded when it is stored. */
    typedef struct
    {
        rb_type type;  ///< RB_INTEGER, RB_LONG, RB_SINGLE or RB_DOUBLE.

        union
        {
            rb_integer i;  ///< An INTEGER's value.
            rb_long    l;  ///< A LONG's value.
            rb_double  d;  ///< A SINGLE's or a DOUBLE's value.
        };
    } rbrt_num;

    static inline rbrt_num rbrt_integer(rb_integer v)
    {
        rbrt_num n = {.type = RB_INTEGER};
        n.i        = v;
        return n;
    }

    static inline rbrt_num rbrt_long(rb_long v)
    {
        rbrt_num n = {.type = RB_LONG};
        n.l        = v;
        return n;
    }

    /** A SINGLE: a variable's or a constant's value, or an expression's, which may have more precision. */
    static inline rbrt_num rbrt_single(rb_double v)
    {
        rbrt_num n = {.type = RB_SINGLE};
        n.d        = v;
        return n;
    }

    static inline rbrt_num rbrt_double(rb_double v)
    {
        rbrt_num n = {.type = RB_DOUBLE};
        n.d        = v;
        return n;
    }

    /** A number's value as a DOUBLE, which holds every value of the four types exactly. */
    rb_double rbrt_value(rbrt_num n);

    /* Conversions, with QBasic's rounding (to nearest, ties to even) and Overflow. */
    int rbrt_to_integer(rb_double v, rb_integer *out);
    int rbrt_to_long(rb_double v, rb_long *out);
    /** Rounds a value to SINGLE where QBasic does: Overflow when it does not fit. */
    int rbrt_to_single(rb_double v, rb_single *out);
    /**
     * Converts a number to another numeric type: CINT, CLNG, CSNG, CDBL, and assignment, but a value converted to
     * SINGLE keeps its precision (Overflow when it could not be a SINGLE): rbrt_to_single rounds it when it is stored.
     */
    int rbrt_convert(rbrt_num n, rb_type to, rbrt_num *out);

    /** The operators of expressions. */
    typedef enum
    {
        RBRT_ADD,   ///< +
        RBRT_SUB,   ///< -
        RBRT_MUL,   ///< *
        RBRT_DIV,   ///< /
        RBRT_IDIV,  ///< \ (integer division)
        RBRT_MOD,   ///< MOD
        RBRT_POW,   ///< ^
        RBRT_AND,   ///< AND
        RBRT_OR,    ///< OR
        RBRT_XOR,   ///< XOR
        RBRT_EQV,   ///< EQV
        RBRT_IMP,   ///< IMP
        RBRT_EQ,    ///< =
        RBRT_NE,    ///< <>
        RBRT_LT,    ///< <
        RBRT_LE,    ///< <=
        RBRT_GT,    ///< >
        RBRT_GE,    ///< >=
    } rbrt_op;

    /** The type of a binary operator's result for its operands' types, which the checker gives expressions. */
    rb_type rbrt_result_type(rbrt_op op, rb_type a, rb_type b);
    /** The type both operands are converted to before the operator works on them. */
    rb_type rbrt_operand_type(rbrt_op op, rb_type a, rb_type b);
    /** Applies a binary operator to two numbers, converting them as QBasic does. */
    int     rbrt_binary(rbrt_op op, rbrt_num a, rbrt_num b, rbrt_num *out);
    /** Unary minus: Overflow for the most negative INTEGER and LONG. */
    int     rbrt_negate(rbrt_num a, rbrt_num *out);
    /** NOT: INTEGER for an INTEGER, LONG for the rest (a floating number is rounded to a LONG first). */
    int     rbrt_not(rbrt_num a, rbrt_num *out);

    /* The operators by type, for the compiler; SINGLE and DOUBLE share theirs, as their values are DOUBLE. */
    int rbrt_integer_add(rb_integer a, rb_integer b, rb_integer *out);
    int rbrt_integer_sub(rb_integer a, rb_integer b, rb_integer *out);
    int rbrt_integer_mul(rb_integer a, rb_integer b, rb_integer *out);
    int rbrt_integer_idiv(rb_integer a, rb_integer b, rb_integer *out);
    int rbrt_integer_mod(rb_integer a, rb_integer b, rb_integer *out);
    int rbrt_long_add(rb_long a, rb_long b, rb_long *out);
    int rbrt_long_sub(rb_long a, rb_long b, rb_long *out);
    int rbrt_long_mul(rb_long a, rb_long b, rb_long *out);
    int rbrt_long_idiv(rb_long a, rb_long b, rb_long *out);
    int rbrt_long_mod(rb_long a, rb_long b, rb_long *out);
    int rbrt_double_add(rb_double a, rb_double b, rb_double *out);
    int rbrt_double_sub(rb_double a, rb_double b, rb_double *out);
    int rbrt_double_mul(rb_double a, rb_double b, rb_double *out);
    int rbrt_double_div(rb_double a, rb_double b, rb_double *out);
    int rbrt_double_pow(rb_double a, rb_double b, rb_double *out);

    /** The math functions that take a number. */
    typedef enum
    {
        RBRT_ABS,  ///< ABS: same type, Overflow for the most negative INTEGER and LONG.
        RBRT_SGN,  ///< SGN: INTEGER -1, 0 or 1.
        RBRT_INT,  ///< INT: rounds down, same type.
        RBRT_FIX,  ///< FIX: truncates, same type.
        RBRT_SQR,  ///< SQR
        RBRT_EXP,  ///< EXP
        RBRT_LOG,  ///< LOG
        RBRT_SIN,  ///< SIN
        RBRT_COS,  ///< COS
        RBRT_TAN,  ///< TAN
        RBRT_ATN,  ///< ATN
    } rbrt_fn;

    /** The type of a math function's result for its argument's type. */
    rb_type rbrt_fn_type(rbrt_fn fn, rb_type arg);
    /** Applies a math function. */
    int     rbrt_math(rbrt_fn fn, rbrt_num a, rbrt_num *out);
    /** The functions of a SINGLE or DOUBLE value, for the compiler (ABS, SGN, INT and FIX of integers are trivial). */
    int     rbrt_double_fn(rbrt_fn fn, rb_double x, rb_double *out);

    /** RND's state: QBasic's 24-bit seed. */
    typedef struct
    {
        uint32_t seed;
    } rbrt_rnd_state;

    /** The state a program starts with, which gives QBasic's first numbers when nothing seeds it. */
    void      rbrt_rnd_init(rbrt_rnd_state *r);
    /** RND without an argument: the next number. */
    rb_single rbrt_rnd(rbrt_rnd_state *r);
    /** RND(n): the next number for n > 0, the last one again for 0, and for n < 0 the first of a sequence n seeds. */
    rb_single rbrt_rnd_arg(rbrt_rnd_state *r, rb_single n);
    /** RANDOMIZE n, also RANDOMIZE TIMER with TIMER's value: reseeds from n's DOUBLE value, as QBasic does. */
    void      rbrt_randomize(rbrt_rnd_state *r, rb_double n);

#ifdef __cplusplus
}
#endif

#endif