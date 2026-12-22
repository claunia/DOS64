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
 * @file number.c
 * @brief RBASIC's numbers as QBasic computes them: conversions, operators, math functions, RND (D321).
 *
 * SINGLE values are DOUBLE values until they are stored, as QBasic keeps them in the x87's registers: SINGLE and
 * DOUBLE share their operators and functions.
 */

#include "runtime/number.h"

#include "common/errors.h"

#include <math.h>
#include <string.h>

/** A zero result is never negative in QBasic: -0 becomes 0, anything else is kept. */
static double positive_zero(double v) { return v == 0 ? 0.0 : v; }

rb_double rbrt_value(rbrt_num n)
{
    switch(n.type)
    {
        case RB_INTEGER:
            return n.i;
        case RB_LONG:
            return n.l;
        default:
            return n.d;
    }
}

int rbrt_to_integer(rb_double v, rb_integer *out)
{
    if(isnan(v)) return RB_ERR_OVERFLOW;
    double r = nearbyint(v);
    if(r < -32768.0 || r > 32767.0) return RB_ERR_OVERFLOW;
    *out = (rb_integer)r;
    return RB_OK;
}

int rbrt_to_long(rb_double v, rb_long *out)
{
    if(isnan(v)) return RB_ERR_OVERFLOW;
    double r = nearbyint(v);
    if(r < -2147483648.0 || r > 2147483647.0) return RB_ERR_OVERFLOW;
    *out = (rb_long)r;
    return RB_OK;
}

int rbrt_to_single(rb_double v, rb_single *out)
{
    float f = (float)v;
    if(isinf(f) && !isinf(v)) return RB_ERR_OVERFLOW;
    *out = (float)positive_zero(f);
    return RB_OK;
}

int rbrt_convert(rbrt_num n, rb_type to, rbrt_num *out)
{
    if(n.type == to)
    {
        *out = n;
        return RB_OK;
    }
    double v  = rbrt_value(n);
    out->type = to;
    switch(to)
    {
        case RB_INTEGER:
            return rbrt_to_integer(v, &out->i);
        case RB_LONG:
            return rbrt_to_long(v, &out->l);
        case RB_SINGLE:
            if(n.type == RB_DOUBLE && isinf((float)v) && !isinf(v)) return RB_ERR_OVERFLOW;
            out->d = positive_zero(v);
            return RB_OK;
        case RB_DOUBLE:
            out->d = positive_zero(v);
            return RB_OK;
        default:
            return RB_ERR_TYPE_MISMATCH;
    }
}

/* Types */

/** The wider of two types for + - * and comparisons: LONG with SINGLE is DOUBLE, as only DOUBLE holds both. */
static rb_type wider(rb_type a, rb_type b)
{
    if(a == RB_DOUBLE || b == RB_DOUBLE) return RB_DOUBLE;
    if((a == RB_SINGLE && b == RB_LONG) || (a == RB_LONG && b == RB_SINGLE)) return RB_DOUBLE;
    if(a == RB_SINGLE || b == RB_SINGLE) return RB_SINGLE;
    if(a == RB_LONG || b == RB_LONG) return RB_LONG;
    return RB_INTEGER;
}

rb_type rbrt_operand_type(rbrt_op op, rb_type a, rb_type b)
{
    switch(op)
    {
        case RBRT_ADD:
        case RBRT_SUB:
        case RBRT_MUL:
        case RBRT_EQ:
        case RBRT_NE:
        case RBRT_LT:
        case RBRT_LE:
        case RBRT_GT:
        case RBRT_GE:
            return wider(a, b);
        case RBRT_DIV:
        case RBRT_POW:
            if(a == RB_DOUBLE || b == RB_DOUBLE || a == RB_LONG || b == RB_LONG) return RB_DOUBLE;
            return RB_SINGLE;
        default:
            return a == RB_INTEGER && b == RB_INTEGER ? RB_INTEGER : RB_LONG;
    }
}

rb_type rbrt_result_type(rbrt_op op, rb_type a, rb_type b)
{
    if(op >= RBRT_EQ) return RB_INTEGER;
    return rbrt_operand_type(op, a, b);
}

/* Operators by type */

static int integer_result(long v, rb_integer *out)
{
    if(v < -32768 || v > 32767) return RB_ERR_OVERFLOW;
    *out = (rb_integer)v;
    return RB_OK;
}

static int long_result(long long v, rb_long *out)
{
    if(v < -2147483648LL || v > 2147483647LL) return RB_ERR_OVERFLOW;
    *out = (rb_long)v;
    return RB_OK;
}

int rbrt_integer_add(rb_integer a, rb_integer b, rb_integer *out) { return integer_result((long)a + b, out); }

int rbrt_integer_sub(rb_integer a, rb_integer b, rb_integer *out) { return integer_result((long)a - b, out); }

int rbrt_integer_mul(rb_integer a, rb_integer b, rb_integer *out) { return integer_result((long)a * b, out); }

int rbrt_integer_idiv(rb_integer a, rb_integer b, rb_integer *out)
{
    if(b == 0) return RB_ERR_DIVISION_BY_ZERO;
    return integer_result((long)a / b, out);
}

int rbrt_integer_mod(rb_integer a, rb_integer b, rb_integer *out)
{
    if(b == 0) return RB_ERR_DIVISION_BY_ZERO;
    *out = (rb_integer)((long)a % b);
    return RB_OK;
}

int rbrt_long_add(rb_long a, rb_long b, rb_long *out) { return long_result((long long)a + b, out); }

int rbrt_long_sub(rb_long a, rb_long b, rb_long *out) { return long_result((long long)a - b, out); }

int rbrt_long_mul(rb_long a, rb_long b, rb_long *out) { return long_result((long long)a * b, out); }

int rbrt_long_idiv(rb_long a, rb_long b, rb_long *out)
{
    if(b == 0) return RB_ERR_DIVISION_BY_ZERO;
    return long_result((long long)a / b, out);
}

int rbrt_long_mod(rb_long a, rb_long b, rb_long *out)
{
    if(b == 0) return RB_ERR_DIVISION_BY_ZERO;
    *out = (rb_long)((long long)a % b);
    return RB_OK;
}

/** Overflow when finite operands give an infinite result, or numbers give a NaN (0 / 0, infinity times 0). */
static int float_check(double a, double b, double r)
{
    if(isnan(r) && !isnan(a) && !isnan(b)) return RB_ERR_OVERFLOW;
    if(isinf(r) && isfinite(a) && isfinite(b)) return RB_ERR_OVERFLOW;
    return RB_OK;
}

static int double_op(rbrt_op op, double a, double b, double *out)
{
    double r;
    switch(op)
    {
        case RBRT_ADD:
            r = a + b;
            break;
        case RBRT_SUB:
            r = a - b;
            break;
        case RBRT_MUL:
            r = a * b;
            break;
        case RBRT_DIV:
            if(b == 0) return a == 0 || isnan(a) ? RB_ERR_OVERFLOW : RB_ERR_DIVISION_BY_ZERO;
            r = a / b;
            break;
        default:
            if(a == 0 && b < 0) return RB_ERR_ILLEGAL_FUNCTION_CALL;
            if(a < 0 && b != floor(b)) return RB_ERR_ILLEGAL_FUNCTION_CALL;
            r = pow(a, b);
            break;
    }
    int err = float_check(a, b, r);
    if(err) return err;
    *out = positive_zero(r);
    return RB_OK;
}

int rbrt_double_add(rb_double a, rb_double b, rb_double *out) { return double_op(RBRT_ADD, a, b, out); }

int rbrt_double_sub(rb_double a, rb_double b, rb_double *out) { return double_op(RBRT_SUB, a, b, out); }

int rbrt_double_mul(rb_double a, rb_double b, rb_double *out) { return double_op(RBRT_MUL, a, b, out); }

int rbrt_double_div(rb_double a, rb_double b, rb_double *out) { return double_op(RBRT_DIV, a, b, out); }

int rbrt_double_pow(rb_double a, rb_double b, rb_double *out) { return double_op(RBRT_POW, a, b, out); }

static int32_t logical(rbrt_op op, int32_t a, int32_t b)
{
    switch(op)
    {
        case RBRT_AND:
            return a & b;
        case RBRT_OR:
            return a | b;
        case RBRT_XOR:
            return a ^ b;
        case RBRT_EQV:
            return ~(a ^ b);
        default:
            return ~a | b;
    }
}

static bool compare(rbrt_op op, double a, double b)
{
    switch(op)
    {
        case RBRT_EQ:
            return a == b;
        case RBRT_NE:
            return a != b;
        case RBRT_LT:
            return a < b;
        case RBRT_LE:
            return a <= b;
        case RBRT_GT:
            return a > b;
        default:
            return a >= b;
    }
}

int rbrt_binary(rbrt_op op, rbrt_num a, rbrt_num b, rbrt_num *out)
{
    rb_type  t = rbrt_operand_type(op, a.type, b.type);
    rbrt_num x, y;
    int      err = rbrt_convert(a, t, &x);
    if(!err) err = rbrt_convert(b, t, &y);
    if(err) return err;

    if(op >= RBRT_EQ)
    {
        *out = rbrt_integer(compare(op, rbrt_value(x), rbrt_value(y)) ? -1 : 0);
        return RB_OK;
    }
    out->type = t;
    if(op >= RBRT_AND)
    {
        if(t == RB_INTEGER)
            out->i = (rb_integer)logical(op, x.i, y.i);
        else
            out->l = logical(op, x.l, y.l);
        return RB_OK;
    }
    switch(t)
    {
        case RB_INTEGER:
            switch(op)
            {
                case RBRT_ADD:
                    return rbrt_integer_add(x.i, y.i, &out->i);
                case RBRT_SUB:
                    return rbrt_integer_sub(x.i, y.i, &out->i);
                case RBRT_MUL:
                    return rbrt_integer_mul(x.i, y.i, &out->i);
                case RBRT_IDIV:
                    return rbrt_integer_idiv(x.i, y.i, &out->i);
                default:
                    return rbrt_integer_mod(x.i, y.i, &out->i);
            }
        case RB_LONG:
            switch(op)
            {
                case RBRT_ADD:
                    return rbrt_long_add(x.l, y.l, &out->l);
                case RBRT_SUB:
                    return rbrt_long_sub(x.l, y.l, &out->l);
                case RBRT_MUL:
                    return rbrt_long_mul(x.l, y.l, &out->l);
                case RBRT_IDIV:
                    return rbrt_long_idiv(x.l, y.l, &out->l);
                default:
                    return rbrt_long_mod(x.l, y.l, &out->l);
            }
        default:
            return double_op(op, x.d, y.d, &out->d);
    }
}

int rbrt_negate(rbrt_num a, rbrt_num *out)
{
    *out = a;
    switch(a.type)
    {
        case RB_INTEGER:
            return integer_result(-(long)a.i, &out->i);
        case RB_LONG:
            return long_result(-(long long)a.l, &out->l);
        default:
            out->d = positive_zero(-a.d);
            return RB_OK;
    }
}

int rbrt_not(rbrt_num a, rbrt_num *out)
{
    if(a.type == RB_INTEGER)
    {
        *out = rbrt_integer((rb_integer)~a.i);
        return RB_OK;
    }
    rbrt_num l;
    int      err = rbrt_convert(a, RB_LONG, &l);
    if(err) return err;
    *out = rbrt_long(~l.l);
    return RB_OK;
}

/* Math functions */

rb_type rbrt_fn_type(rbrt_fn fn, rb_type arg)
{
    if(fn == RBRT_SGN) return RB_INTEGER;
    if(fn <= RBRT_FIX) return arg;
    return arg == RB_LONG || arg == RB_DOUBLE ? RB_DOUBLE : RB_SINGLE;
}

/**
 * Reduces x, |x| < 2^31, by pi / 2 as the x87 does it, with pi rounded to its 64-bit significand: x = k * pi / 2 + r
 * exactly, |r| <= pi / 4, and returns r and k's last two bits. QBasic's SIN, COS and TAN show that pi's error: in their
 * last digits for large arguments, and in TAN near pi / 2.
 */
static double reduce(double x, int *quadrant)
{
    const __int128 half_pi = (__int128)0xC90FDAA22168C235ULL;  // pi / 2 * 2^63
    int            exponent;
    double         mantissa = frexp(fabs(x), &exponent);  // |x| = mantissa * 2^exponent, 0.5 <= mantissa < 1
    __int128       fixed    = (__int128)(long long)ldexp(mantissa, 53) << (exponent - 53 + 63);
    __int128       k        = (fixed + half_pi / 2) / half_pi;
    __int128       r        = fixed - k * half_pi;
    if(x < 0)
    {
        r = -r;
        k = -k;
    }
    *quadrant = (int)(k & 3);
    return ldexp((double)r, -63);
}

static int trig(rbrt_fn fn, double x, double *out)
{
    if(fabs(x) >= 2147483648.0) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    int    quadrant = 0;
    double r        = x;
    if(fabs(x) > 0.78539816339744828) r = reduce(x, &quadrant);
    double s = sin(r), c = cos(r);
    switch(fn)
    {
        case RBRT_SIN:
            *out = quadrant == 0 ? s : quadrant == 1 ? c : quadrant == 2 ? -s : -c;
            break;
        case RBRT_COS:
            *out = quadrant == 0 ? c : quadrant == 1 ? -s : quadrant == 2 ? -c : s;
            break;
        default:
            *out = quadrant & 1 ? -1 / tan(r) : tan(r);
            break;
    }
    *out = positive_zero(*out);
    return RB_OK;
}

int rbrt_double_fn(rbrt_fn fn, rb_double x, rb_double *out)
{
    double r;
    switch(fn)
    {
        case RBRT_ABS:
            r = fabs(x);
            break;
        case RBRT_SGN:
            r = x > 0 ? 1 : x < 0 ? -1 : 0;
            break;
        case RBRT_INT:
            r = floor(x);
            break;
        case RBRT_FIX:
            r = trunc(x);
            break;
        case RBRT_SQR:
            if(x < 0) return RB_ERR_ILLEGAL_FUNCTION_CALL;
            r = sqrt(x);
            break;
        case RBRT_EXP:
            r = exp(x);
            if(isinf(r) && !isinf(x)) return RB_ERR_OVERFLOW;
            break;
        case RBRT_LOG:
            if(x <= 0) return RB_ERR_ILLEGAL_FUNCTION_CALL;
            r = log(x);
            break;
        case RBRT_ATN:
            r = atan(x);
            break;
        default:
            return trig(fn, x, out);
    }
    *out = positive_zero(r);
    return RB_OK;
}

int rbrt_math(rbrt_fn fn, rbrt_num a, rbrt_num *out)
{
    rb_type t = rbrt_fn_type(fn, a.type);
    if(fn == RBRT_SGN)
    {
        double v = rbrt_value(a);
        *out     = rbrt_integer(v > 0 ? 1 : v < 0 ? -1 : 0);
        return RB_OK;
    }
    if(a.type == RB_INTEGER || a.type == RB_LONG)
    {
        if(fn == RBRT_INT || fn == RBRT_FIX)
        {
            *out = a;
            return RB_OK;
        }
        if(fn == RBRT_ABS)
        {
            out->type = a.type;
            if(a.type == RB_INTEGER) return integer_result(a.i < 0 ? -(long)a.i : a.i, &out->i);
            return long_result(a.l < 0 ? -(long long)a.l : a.l, &out->l);
        }
    }
    out->type = t;
    return rbrt_double_fn(fn, rbrt_value(a), &out->d);
}

/* RND */

#define RND_MULTIPLIER 0xFD43FDu
#define RND_INCREMENT  0xC39EC3u
#define RND_MASK       0xFFFFFFu

void rbrt_rnd_init(rbrt_rnd_state *r) { r->seed = 0x50000u; }

static rb_single rnd_last(const rbrt_rnd_state *r) { return (float)r->seed / 16777216.0f; }

rb_single rbrt_rnd(rbrt_rnd_state *r)
{
    r->seed = (r->seed * RND_MULTIPLIER + RND_INCREMENT) & RND_MASK;
    return rnd_last(r);
}

rb_single rbrt_rnd_arg(rbrt_rnd_state *r, rb_single n)
{
    if(n == 0) return rnd_last(r);
    if(n < 0)
    {
        uint32_t bits;
        memcpy(&bits, &n, sizeof(bits));
        r->seed = (bits + (bits >> 24)) & RND_MASK;
    }
    return rbrt_rnd(r);
}

void rbrt_randomize(rbrt_rnd_state *r, rb_double n)
{
    uint64_t bits;
    memcpy(&bits, &n, sizeof(bits));
    uint32_t high = (uint32_t)(bits >> 32);
    uint32_t mix  = (high ^ (high >> 16)) & 0xFFFFu;
    r->seed       = (r->seed & 0xFFu) | (mix << 8);
}