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
 * @file runtime_number.cpp
 * @brief Tests of RBASIC's numbers against what QBasic 1.1 computed: conversions, operators, functions and RND.
 */

#include <gtest/gtest.h>

#include <vector>

#include "runtime_helpers.h"

namespace
{
std::string conv(rbrt_num n, rb_type t)
{
    rbrt_num o;
    int      err = rbrt_convert(n, t, &o);
    return str(err, o);
}

std::string op(rbrt_op o, rbrt_num a, rbrt_num b)
{
    rbrt_num r;
    int      err = rbrt_binary(o, a, b, &r);
    return str(err, r);
}

rbrt_num value(rbrt_op o, rbrt_num a, rbrt_num b)
{
    rbrt_num r;
    EXPECT_EQ(rbrt_binary(o, a, b, &r), RB_OK);
    return r;
}

rbrt_num neg(rbrt_num a)
{
    rbrt_num r;
    EXPECT_EQ(rbrt_negate(a, &r), RB_OK);
    return r;
}

std::string fn(rbrt_fn f, rbrt_num a)
{
    rbrt_num r;
    int      err = rbrt_math(f, a, &r);
    return str(err, r);
}

rbrt_num fnv(rbrt_fn f, rbrt_num a)
{
    rbrt_num r;
    EXPECT_EQ(rbrt_math(f, a, &r), RB_OK);
    return r;
}
}  // namespace

TEST(RbasicNumber, CintRoundsHalfToEven)
{
    EXPECT_EQ(conv(S(2.5f), RB_INTEGER), " 2");
    EXPECT_EQ(conv(S(3.5f), RB_INTEGER), " 4");
    EXPECT_EQ(conv(S(-2.5f), RB_INTEGER), "-2");
    EXPECT_EQ(conv(S(-3.5f), RB_INTEGER), "-4");
    EXPECT_EQ(conv(S(.5f), RB_INTEGER), " 0");
    EXPECT_EQ(conv(S(1.5f), RB_INTEGER), " 2");
    EXPECT_EQ(conv(S(-.5f), RB_INTEGER), " 0");
    EXPECT_EQ(conv(S(2.51f), RB_INTEGER), " 3");
    EXPECT_EQ(conv(S(2.4999f), RB_INTEGER), " 2");
    EXPECT_EQ(conv(S(32767.4f), RB_INTEGER), " 32767");
    EXPECT_EQ(conv(S(32767.5f), RB_INTEGER), "E6");
    EXPECT_EQ(conv(S(-32768.5f), RB_INTEGER), "-32768");
    EXPECT_EQ(conv(S(-32768.4f), RB_INTEGER), "-32768");
    EXPECT_EQ(conv(S(-32768.6f), RB_INTEGER), "E6");
    EXPECT_EQ(conv(L(40000), RB_INTEGER), "E6");
    EXPECT_EQ(conv(D(2.5), RB_INTEGER), " 2");
    EXPECT_EQ(conv(D(0.5), RB_INTEGER), " 0");
    EXPECT_EQ(conv(D(3.5), RB_INTEGER), " 4");
    EXPECT_EQ(conv(D(4.5), RB_INTEGER), " 4");
    EXPECT_EQ(conv(D(-4.5), RB_INTEGER), "-4");
    EXPECT_EQ(conv(S(32766.5f), RB_INTEGER), " 32766");
    EXPECT_EQ(conv(S(-32767.5f), RB_INTEGER), "-32768");
    EXPECT_EQ(conv(D(-32768.5), RB_INTEGER), "-32768");
    EXPECT_EQ(conv(S(1e-30f), RB_INTEGER), " 0");
    EXPECT_EQ(conv(D(1.4999999), RB_INTEGER), " 1");
    EXPECT_EQ(conv(S(1e10f), RB_INTEGER), "E6");
}

TEST(RbasicNumber, ClngRoundsHalfToEven)
{
    EXPECT_EQ(conv(S(2.5f), RB_LONG), " 2");
    EXPECT_EQ(conv(S(3.5f), RB_LONG), " 4");
    EXPECT_EQ(conv(S(-2.5f), RB_LONG), "-2");
    EXPECT_EQ(conv(S(-.5f), RB_LONG), " 0");
    EXPECT_EQ(conv(S(4.5f), RB_LONG), " 4");
    EXPECT_EQ(conv(S(5.5f), RB_LONG), " 6");
    EXPECT_EQ(conv(D(-.5), RB_LONG), " 0");
    EXPECT_EQ(conv(D(2147483647.4), RB_LONG), " 2147483647");
    EXPECT_EQ(conv(D(2147483647.49), RB_LONG), " 2147483647");
    EXPECT_EQ(conv(D(2147483647.5), RB_LONG), "E6");
    EXPECT_EQ(conv(D(2147483646.5), RB_LONG), " 2147483646");
    EXPECT_EQ(conv(D(-2147483648.5), RB_LONG), "-2147483648");
    EXPECT_EQ(conv(D(-2147483648.6), RB_LONG), "E6");
    EXPECT_EQ(conv(S(1e10f), RB_LONG), "E6");
    EXPECT_EQ(conv(S(3e9f), RB_LONG), "E6");
    EXPECT_EQ(conv(L(2147483520), RB_LONG), " 2147483520");
    EXPECT_EQ(conv(S(2147483583.f), RB_LONG), " 2147483520");  // 2147483583! is 2147483520 as a SINGLE
    EXPECT_EQ(conv(S(2147483648.f), RB_LONG), "E6");
    EXPECT_EQ(conv(S(123456789.f), RB_LONG), " 123456792");
}

TEST(RbasicNumber, AssignmentToSingleAndDouble)
{
    rb_single s;
    EXPECT_EQ(rbrt_to_single(1e39, &s), RB_ERR_OVERFLOW);
    EXPECT_EQ(rbrt_to_single(-1e39, &s), RB_ERR_OVERFLOW);
    EXPECT_EQ(rbrt_to_single(3.4028236e38, &s), RB_ERR_OVERFLOW);
    auto stored = [](double v)
    {
        rb_single f;
        int       err = rbrt_to_single(v, &f);
        return str(err, S(f));
    };
    EXPECT_EQ(stored(1e-50), " 0");
    EXPECT_EQ(stored(16777217.0), " 1.677722E+07");
    EXPECT_EQ(stored(1.23456789), " 1.234568");
    EXPECT_EQ(stored(3.4028235e38), " 3.402823E+38");
    EXPECT_EQ(stored(1.17549435e-38), " 1.175494E-38");
    EXPECT_EQ(stored(1e-40), " 9.999946E-41");
    EXPECT_EQ(stored(2147483647.0), " 2.147484E+09");
    EXPECT_EQ(conv(S(.1f), RB_DOUBLE), " .1000000014901161");
    EXPECT_EQ(conv(S(1.1f), RB_DOUBLE), " 1.100000023841858");
    EXPECT_EQ(conv(L(2147483647), RB_DOUBLE), " 2147483647");
    EXPECT_EQ(conv(I(-32768), RB_DOUBLE), "-32768");
    // A SINGLE stored and read back is rounded; a SINGLE expression is not (QBasic's x87 keeps its precision).
    rbrt_num product = value(RBRT_MUL, S(1.1f), S(1.1f));
    EXPECT_EQ(conv(product, RB_DOUBLE), " 1.210000052452088");
    ASSERT_EQ(rbrt_to_single(rbrt_value(product), &s), RB_OK);
    EXPECT_EQ(conv(S(s), RB_DOUBLE), " 1.210000038146973");
}

TEST(RbasicNumber, CsngAndCdbl)
{
    EXPECT_EQ(conv(value(RBRT_DIV, D(1), I(3)), RB_SINGLE), " .3333333");
    EXPECT_EQ(conv(value(RBRT_DIV, I(1), I(3)), RB_DOUBLE), " .3333333333333333");
    EXPECT_EQ(conv(S(.1f), RB_DOUBLE), " .1000000014901161");
    EXPECT_EQ(conv(D(1e39), RB_SINGLE), "E6");
    EXPECT_EQ(conv(D(1e-50), RB_SINGLE), " 0");
    EXPECT_EQ(conv(S(1e38f), RB_DOUBLE), " 9.999999680285692D+37");
    EXPECT_EQ(conv(D(16777217), RB_SINGLE), " 1.677722E+07");
    EXPECT_EQ(conv(D(2.5e-45), RB_SINGLE), " 2.802597E-45");
    EXPECT_EQ(conv(D(1.401298464324817e-45), RB_SINGLE), " 1.401298E-45");
    EXPECT_EQ(conv(D(7.006492321624085e-46), RB_SINGLE), " 0");
    EXPECT_EQ(conv(D(3.4028235677973366e38), RB_SINGLE), "E6");
    EXPECT_EQ(conv(D(-3.4028236e38), RB_SINGLE), "E6");
}

TEST(RbasicNumber, ResultTypes)
{
    EXPECT_EQ(rbrt_result_type(RBRT_ADD, RB_INTEGER, RB_INTEGER), RB_INTEGER);
    EXPECT_EQ(rbrt_result_type(RBRT_ADD, RB_INTEGER, RB_LONG), RB_LONG);
    EXPECT_EQ(rbrt_result_type(RBRT_ADD, RB_LONG, RB_SINGLE), RB_DOUBLE);
    EXPECT_EQ(rbrt_result_type(RBRT_MUL, RB_INTEGER, RB_SINGLE), RB_SINGLE);
    EXPECT_EQ(rbrt_result_type(RBRT_DIV, RB_INTEGER, RB_INTEGER), RB_SINGLE);
    EXPECT_EQ(rbrt_result_type(RBRT_DIV, RB_LONG, RB_INTEGER), RB_DOUBLE);
    EXPECT_EQ(rbrt_result_type(RBRT_POW, RB_INTEGER, RB_INTEGER), RB_SINGLE);
    EXPECT_EQ(rbrt_result_type(RBRT_POW, RB_LONG, RB_LONG), RB_DOUBLE);
    EXPECT_EQ(rbrt_result_type(RBRT_IDIV, RB_SINGLE, RB_INTEGER), RB_LONG);
    EXPECT_EQ(rbrt_result_type(RBRT_MOD, RB_INTEGER, RB_INTEGER), RB_INTEGER);
    EXPECT_EQ(rbrt_result_type(RBRT_AND, RB_DOUBLE, RB_INTEGER), RB_LONG);
    EXPECT_EQ(rbrt_result_type(RBRT_LT, RB_DOUBLE, RB_DOUBLE), RB_INTEGER);
    // LONG with SINGLE is DOUBLE: 16777216 + 1! is 16777217, L& / 3 has 16 digits.
    EXPECT_EQ(op(RBRT_ADD, L(16777216), S(1)), " 16777217");
    EXPECT_EQ(op(RBRT_DIV, L(16777217), I(3)), " 5592405.666666667");
    EXPECT_EQ(op(RBRT_DIV, I(1), I(3)), " .3333333");
    EXPECT_EQ(op(RBRT_MUL, L(16777217), S(1.5f)), " 25165825.5");
    EXPECT_EQ(op(RBRT_MUL, S(1e30f), L(16777217)), " 1.677721725245461D+37");
    EXPECT_EQ(op(RBRT_POW, L(16777217), I(2)), " 281475010265089");
    EXPECT_EQ(op(RBRT_POW, L(3), L(17)), " 129140163");
    EXPECT_EQ(op(RBRT_POW, I(3), I(17)), " 1.291402E+08");
}

struct BinaryCase
{
    rbrt_op     op;
    rbrt_num    a, b;
    const char *expected;
};

TEST(RbasicNumber, ArithmeticAsQBasic)
{
    const std::vector<BinaryCase> cases = {
        {RBRT_IDIV,       S(7.5f),               I(2),                      " 4"},
        {RBRT_IDIV,       S(6.5f),               I(2),                      " 3"},
        {RBRT_IDIV,      S(-7.5f),               I(2),                      "-4"},
        {RBRT_IDIV,          I(7),               I(2),                      " 3"},
        {RBRT_IDIV,         I(-7),               I(2),                      "-3"},
        {RBRT_IDIV,          I(7),              I(-2),                      "-3"},
        {RBRT_IDIV,       S(2.5f),               I(1),                      " 2"},
        {RBRT_IDIV,       S(3.5f),               I(1),                      " 4"},
        {RBRT_IDIV,          I(7),            S(2.5f),                      " 3"},
        {RBRT_IDIV,          I(7),               I(0),                     "E11"},
        {RBRT_IDIV,          I(7),             S(.4f),                     "E11"},
        {RBRT_IDIV,     L(100000),               I(3),                  " 33333"},
        {RBRT_IDIV,       S(3e9f),               I(2),                      "E6"},
        {RBRT_IDIV,      I(32767),              I(-1),                  "-32767"},
        {RBRT_IDIV,     L(-32768),              I(-1),                  " 32768"},
        {RBRT_IDIV,          I(1),               I(0),                     "E11"},
        {RBRT_IDIV,          I(0),               I(0),                     "E11"},
        {RBRT_IDIV,   L(16777217),               I(1),               " 16777217"},
        { RBRT_MOD,       S(7.5f),               I(2),                      " 0"},
        { RBRT_MOD,       S(6.5f),               I(2),                      " 0"},
        { RBRT_MOD,         I(-7),               I(2),                      "-1"},
        { RBRT_MOD,          I(7),              I(-2),                      " 1"},
        { RBRT_MOD,         I(-7),              I(-2),                      "-1"},
        { RBRT_MOD,          I(7),               I(0),                     "E11"},
        { RBRT_MOD,          I(7),            S(2.5f),                      " 1"},
        { RBRT_MOD,     L(100000),               I(7),                      " 5"},
        { RBRT_MOD,       S(3e9f),               I(2),                      "E6"},
        { RBRT_MOD,          I(0),               I(0),                     "E11"},
        { RBRT_DIV,          I(7),               I(2),                    " 3.5"},
        { RBRT_DIV,          I(1),               I(3),               " .3333333"},
        { RBRT_DIV,          I(2),               I(3),               " .6666667"},
        { RBRT_DIV,          D(1),               I(3),      " .3333333333333333"},
        { RBRT_DIV,          I(1),               D(3),      " .3333333333333333"},
        { RBRT_DIV,          I(1),               I(0),                     "E11"},
        { RBRT_DIV,          D(1),               I(0),                     "E11"},
        { RBRT_DIV,          I(0),               I(0),                      "E6"},
        { RBRT_DIV,         I(-1),               I(0),                     "E11"},
        { RBRT_DIV,          I(1),               D(0),                     "E11"},
        { RBRT_DIV,          I(0),               D(0),                      "E6"},
        { RBRT_DIV,          D(0),               I(0),                      "E6"},
        { RBRT_DIV,     I(-32768),              I(-1),                  " 32768"},
        { RBRT_DIV,          I(1),          S(1e-40f),                      "E6"},
        { RBRT_DIV,          I(1),          D(1e-320),                      "E6"},
        { RBRT_DIV,          I(0),          S(1e-40f),                      " 0"},
        { RBRT_DIV,     S(1e-38f),           S(1e10f),                      " 0"},
        { RBRT_DIV,     D(1e-308),            D(1e10), " 9.999987484955998D-319"},
        { RBRT_POW,          I(2),              I(10),                   " 1024"},
        { RBRT_POW,          I(2),             S(.5f),               " 1.414214"},
        { RBRT_POW,          I(3),              I(15),           " 1.434891E+07"},
        { RBRT_POW,          I(3),              I(17),           " 1.291402E+08"},
        { RBRT_POW,          D(3),              I(17),              " 129140163"},
        { RBRT_POW,          I(2),              I(-1),                     " .5"},
        { RBRT_POW,          I(0),               I(0),                      " 1"},
        { RBRT_POW,          I(0),               D(0),                      " 1"},
        { RBRT_POW,          I(0),             S(.5f),                      " 0"},
        { RBRT_POW,          I(0),              I(-1),                      "E5"},
        { RBRT_POW,         I(-8),        S(1.0f / 3),                      "E5"},
        { RBRT_POW,         I(-8),         D(1.0 / 3),                      "E5"},
        { RBRT_POW,         I(-2),             S(.5f),                      "E5"},
        { RBRT_POW,         I(-2),               I(3),                      "-8"},
        { RBRT_POW,         I(-2),               I(2),                      " 4"},
        { RBRT_POW,         I(-2),              I(-2),                    " .25"},
        { RBRT_POW,         I(10),              I(38),                  " 1E+38"},
        { RBRT_POW,         I(10),              I(39),                      "E6"},
        { RBRT_POW,         D(10),             I(308),                 " 1D+308"},
        { RBRT_POW,         D(10),             I(309),                      "E6"},
        { RBRT_POW,          I(2),             I(127),           " 1.701412E+38"},
        { RBRT_POW,          I(2),             I(128),                      "E6"},
        { RBRT_POW,       S(1.5f),               I(2),                   " 2.25"},
        { RBRT_POW,         I(10),             I(-40),           " 9.999946E-41"},
        { RBRT_POW,         I(10),             I(-46),                      " 0"},
        { RBRT_POW,          I(2),             D(1.5),       " 2.82842712474619"},
        { RBRT_POW,          I(2),        L(16777217),                      "E6"},
        { RBRT_POW,          I(1),               I(1),                      " 1"},
        { RBRT_ADD,      I(32767),               I(1),                      "E6"},
        { RBRT_SUB,     L(-32768),               I(1),                  "-32769"},
        { RBRT_MUL,        I(200),             I(200),                      "E6"},
        { RBRT_ADD,      I(32767),               L(1),                  " 32768"},
        { RBRT_ADD,      I(32767),               S(1),                  " 32768"},
        { RBRT_ADD, L(2147483647),               I(1),                      "E6"},
        { RBRT_MUL,      L(65536),           L(65536),                      "E6"},
        { RBRT_MUL,   L(16777217),        L(16777217),                      "E6"},
        { RBRT_MUL,   L(16777217),               I(3),               " 50331651"},
        { RBRT_ADD,   L(16777217),               S(1),               " 16777218"},
        { RBRT_SUB,   L(16777217),               D(0),               " 16777217"},
        { RBRT_MUL,      S(1e38f),              I(10),                      "E6"},
        { RBRT_MUL,      D(1e308),              I(10),                      "E6"},
        { RBRT_MUL,     S(-1e38f),              I(10),                      "E6"},
        { RBRT_MUL,      S(1e20f),           S(1e20f),                      "E6"},
        { RBRT_MUL,     S(1e-20f),          S(1e-20f),           " 9.999946E-41"},
        { RBRT_MUL,      D(1e200),           D(1e200),                      "E6"},
        { RBRT_ADD,      S(1e38f),           S(1e38f),                  " 2E+38"},
        { RBRT_SUB,     S(-1e38f),           S(1e38f),                  "-2E+38"},
        { RBRT_ADD,       S(1.5f),               D(1),                    " 2.5"},
        { RBRT_ADD,        S(.1f),             S(.2f),                     " .3"},
        { RBRT_ADD,         D(.1),              D(.2),                     " .3"},
        { RBRT_ADD,       S(1e7f),               I(1),                  " 1E+07"},
        { RBRT_SUB,          I(1),           S(1e-8f),                      " 1"},
        { RBRT_MUL,          I(1),            S(1.5f),                    " 1.5"},
        {  RBRT_LT,          I(1),               I(2),                      "-1"},
        {  RBRT_EQ,          I(1),               I(2),                      " 0"},
        {  RBRT_NE,          I(1),               I(2),                      "-1"},
        {  RBRT_EQ,       S(1.5f),             D(1.5),                      "-1"},
        {  RBRT_EQ,        S(.1f),              D(.1),                      " 0"},
        { RBRT_AND,          I(5),               I(3),                      " 1"},
        {  RBRT_OR,          I(5),               I(3),                      " 7"},
        { RBRT_XOR,          I(5),               I(3),                      " 6"},
        { RBRT_EQV,          I(5),               I(3),                      "-7"},
        { RBRT_IMP,          I(5),               I(3),                      "-5"},
        { RBRT_AND,         I(-1),            S(2.7f),                      " 3"},
        { RBRT_AND,       S(2.5f),               I(7),                      " 2"},
        { RBRT_AND,      L(40000),           L(65535),                  " 40000"},
        {  RBRT_OR,         I(-1),           L(40000),                      "-1"},
        { RBRT_AND,       S(3e9f),               I(1),                      "E6"},
        { RBRT_AND, L(2147483647),              I(-1),             " 2147483647"},
        {  RBRT_OR,      I(32767),           L(32768),                  " 65535"},
        { RBRT_AND,          I(5),       S(-32768.5f),                      " 0"},
        { RBRT_AND,     I(-32768), L(-2147483647 - 1),             "-2147483648"},
    };
    for(const BinaryCase &c : cases)
        EXPECT_EQ(op(c.op, c.a, c.b), c.expected) << c.op << " " << rbrt_value(c.a) << " " << rbrt_value(c.b);
    // (1 < 2) AND (2 < 3), 2 ^ 3 ^ 2 = (2 ^ 3) ^ 2, -2 ^ 2 = -(2 ^ 2), -1D15 - .5
    EXPECT_EQ(op(RBRT_AND, value(RBRT_LT, I(1), I(2)), value(RBRT_LT, I(2), I(3))), "-1");
    EXPECT_EQ(op(RBRT_POW, value(RBRT_POW, I(2), I(3)), I(2)), " 64");
    EXPECT_EQ(str(neg(value(RBRT_POW, I(2), I(2)))), "-4");
}

TEST(RbasicNumber, SingleExpressionsKeepTheirPrecision)
{
    // A! = 1.1: B! = 1E-20: X! = 1E+38: O! = 1: T! = 3: S! = 16777216: H! = .5, measured with MKD$ and STR$.
    rbrt_num a = S(1.1f), b = S(1e-20f), x = S(1e38f), o = S(1), t = S(3), s = S(16777216), h = S(.5f);
    EXPECT_EQ(mkd(value(RBRT_MUL, a, a)), "400AD703295CF33F");
    EXPECT_EQ(str(value(RBRT_MUL, a, a)), " 1.21");
    EXPECT_EQ(str(value(RBRT_MUL, b, b)), " 9.999946E-41");
    EXPECT_EQ(mkd(value(RBRT_MUL, b, b)), "0008EA14266CA137");
    EXPECT_EQ(str(value(RBRT_DIV, value(RBRT_MUL, x, I(10)), I(100))), " 1E+37");
    EXPECT_EQ(str(value(RBRT_MUL, x, I(10))), "E6");
    EXPECT_EQ(mkd(value(RBRT_DIV, o, t)), "555555555555D53F");
    EXPECT_EQ(mkd(value(RBRT_ADD, s, I(1))), "0000001000007041");
    EXPECT_EQ(str(value(RBRT_SUB, value(RBRT_ADD, s, I(1)), s)), " 1");
    EXPECT_EQ(str(value(RBRT_SUB, value(RBRT_ADD, o, S(1e-8f)), o)), " 1E-08");
    EXPECT_EQ(str(value(RBRT_SUB, value(RBRT_ADD, x, x), x)), " 1E+38");
    EXPECT_EQ(str(value(RBRT_DIV, value(RBRT_MUL, x, x), x)), " 1E+38");
    EXPECT_EQ(str(value(RBRT_DIV, value(RBRT_MUL, b, b), b)), " 1E-20");
    EXPECT_EQ(mkd(value(RBRT_MUL, a, D(1))), "000000A09999F13F");
    EXPECT_EQ(mkd(value(RBRT_ADD, a, a)), "000000A099990140");
    EXPECT_EQ(mkd(value(RBRT_MUL, h, a)), "000000A09999E13F");
    EXPECT_EQ(mkd(value(RBRT_POW, a, I(2))), "400AD703295CF33F");
    EXPECT_EQ(mkd(fnv(RBRT_SQR, a)), "8E6A77CCEBC7F03F");
    EXPECT_EQ(mkd(fnv(RBRT_SIN, a)), "36BBFB51C584EC3F");
    EXPECT_EQ(str(value(RBRT_EQ, value(RBRT_MUL, a, a), S(1.21f))), " 0");
    EXPECT_EQ(str(value(RBRT_SUB, value(RBRT_MUL, a, a), S(1.21f))), " 1.430512E-08");
    EXPECT_EQ(str(value(RBRT_EQ, value(RBRT_DIV, o, t), S(.3333333f))), " 0");
    rbrt_num third = value(RBRT_DIV, o, t), csng;
    ASSERT_EQ(rbrt_convert(third, RB_SINGLE, &csng), RB_OK);
    EXPECT_EQ(str(value(RBRT_EQ, third, csng)), "-1");
    EXPECT_EQ(str(fnv(RBRT_FIX, value(RBRT_MUL, a, I(10)))), " 11");
    EXPECT_EQ(conv(value(RBRT_MUL, value(RBRT_MUL, b, b), D(1e40)), RB_INTEGER), " 1");
}

TEST(RbasicNumber, NegationAndNot)
{
    rbrt_num r;
    EXPECT_EQ(rbrt_negate(I(-32768), &r), RB_ERR_OVERFLOW);
    EXPECT_EQ(rbrt_negate(L(-2147483647 - 1), &r), RB_ERR_OVERFLOW);
    EXPECT_EQ(str(neg(L(-32768))), " 32768");
    EXPECT_EQ(str(neg(D(-2147483648.0))), " 2147483648");
    EXPECT_EQ(mkd(neg(D(0))), "0000000000000000");  // QBasic's zero results are never negative
    EXPECT_EQ(mks(neg(S(0))), "00000000");
    EXPECT_EQ(mks(value(RBRT_MUL, S(-1e-30f), S(1e-30f))), "00000000");
    auto notted = [](rbrt_num a)
    {
        rbrt_num o;
        int      err = rbrt_not(a, &o);
        return str(err, o);
    };
    EXPECT_EQ(notted(I(0)), "-1");
    EXPECT_EQ(notted(I(5)), "-6");
    EXPECT_EQ(notted(I(-1)), " 0");
    EXPECT_EQ(notted(S(2.5f)), "-3");
    EXPECT_EQ(notted(S(3.5f)), "-5");
    EXPECT_EQ(notted(L(40000)), "-40001");
    EXPECT_EQ(notted(L(-40000)), " 39999");
    EXPECT_EQ(notted(S(3e9f)), "E6");
    EXPECT_EQ(notted(S(32767.5f)), "-32769");
    EXPECT_EQ(notted(I(-32768)), " 32767");
    EXPECT_EQ(notted(L(-2147483647 - 1)), " 2147483647");
}

TEST(RbasicNumber, IntegerFunctions)
{
    EXPECT_EQ(fn(RBRT_FIX, S(2.7f)), " 2");
    EXPECT_EQ(fn(RBRT_FIX, S(-2.7f)), "-2");
    EXPECT_EQ(fn(RBRT_FIX, S(-.5f)), " 0");
    EXPECT_EQ(fn(RBRT_INT, S(2.7f)), " 2");
    EXPECT_EQ(fn(RBRT_INT, S(-2.7f)), "-3");
    EXPECT_EQ(fn(RBRT_INT, S(-2.5f)), "-3");
    EXPECT_EQ(fn(RBRT_INT, S(-.5f)), "-1");
    EXPECT_EQ(fn(RBRT_INT, D(2.7)), " 2");
    EXPECT_EQ(fn(RBRT_INT, S(-32768.5f)), "-32769");
    EXPECT_EQ(fn(RBRT_INT, S(1e10f)), " 1E+10");
    EXPECT_EQ(fn(RBRT_FIX, S(1e10f)), " 1E+10");
    EXPECT_EQ(fn(RBRT_INT, value(RBRT_SUB, D(-1e15), S(.5f))), "-1000000000000001");
    EXPECT_EQ(fn(RBRT_FIX, value(RBRT_SUB, D(-1e15), S(.5f))), "-1000000000000000");
    EXPECT_EQ(fn(RBRT_INT, S(-1e-30f)), "-1");
    EXPECT_EQ(fn(RBRT_FIX, S(-1e-30f)), " 0");
    EXPECT_EQ(fn(RBRT_INT, D(1e300)), " 1D+300");
    EXPECT_EQ(fn(RBRT_INT, D(1.9999999)), " 1");
    EXPECT_EQ(fn(RBRT_INT, D(-1.5)), "-2");
    EXPECT_EQ(fn(RBRT_FIX, D(1.5)), " 1");
    EXPECT_EQ(fn(RBRT_INT, I(-32768)), "-32768");
    EXPECT_EQ(fn(RBRT_FIX, L(-2147483647 - 1)), "-2147483648");
    EXPECT_EQ(fn(RBRT_SGN, I(-2)), "-1");
    EXPECT_EQ(fn(RBRT_SGN, I(0)), " 0");
    EXPECT_EQ(fn(RBRT_SGN, S(3.5f)), " 1");
    EXPECT_EQ(fn(RBRT_SGN, S(-0.f)), " 0");
    EXPECT_EQ(fn(RBRT_SGN, S(-1e-30f)), "-1");
    EXPECT_EQ(fn(RBRT_SGN, D(-1.5)), "-1");
    EXPECT_EQ(fn(RBRT_SGN, L(-2147483647 - 1)), "-1");
    EXPECT_EQ(fn(RBRT_ABS, S(-2.5f)), " 2.5");
    EXPECT_EQ(fn(RBRT_ABS, L(-3)), " 3");
    EXPECT_EQ(fn(RBRT_ABS, L(-32768)), " 32768");
    EXPECT_EQ(fn(RBRT_ABS, I(-32768)), "E6");
    EXPECT_EQ(fn(RBRT_ABS, L(-2147483647 - 1)), "E6");
    EXPECT_EQ(fn(RBRT_ABS, D(-1.5)), " 1.5");
}

TEST(RbasicNumber, MathFunctions)
{
    EXPECT_EQ(fn(RBRT_SQR, I(2)), " 1.414214");
    EXPECT_EQ(fn(RBRT_SQR, D(2)), " 1.414213562373095");
    EXPECT_EQ(fn(RBRT_SQR, I(-1)), "E5");
    EXPECT_EQ(fn(RBRT_SQR, I(0)), " 0");
    EXPECT_EQ(fn(RBRT_SQR, S(-0.f)), " 0");
    EXPECT_EQ(fn(RBRT_SQR, S(1e38f)), " 1E+19");
    EXPECT_EQ(fn(RBRT_SQR, I(4)), " 2");
    EXPECT_EQ(fn(RBRT_EXP, I(1)), " 2.718282");
    EXPECT_EQ(fn(RBRT_EXP, D(1)), " 2.718281828459045");
    EXPECT_EQ(fn(RBRT_EXP, I(88)), " 1.651636E+38");
    EXPECT_EQ(fn(RBRT_EXP, S(88.8f)), "E6");
    EXPECT_EQ(fn(RBRT_EXP, I(89)), "E6");
    EXPECT_EQ(fn(RBRT_EXP, D(709)), " 8.218407461554972D+307");
    EXPECT_EQ(fn(RBRT_EXP, D(710)), "E6");
    EXPECT_EQ(fn(RBRT_EXP, I(-100)), " 3.783506E-44");
    EXPECT_EQ(fn(RBRT_EXP, I(-104)), " 0");
    EXPECT_EQ(fn(RBRT_EXP, I(-1000)), " 0");
    EXPECT_EQ(fn(RBRT_EXP, I(0)), " 1");
    EXPECT_EQ(fn(RBRT_LOG, I(10)), " 2.302585");
    EXPECT_EQ(fn(RBRT_LOG, D(10)), " 2.302585092994046");
    EXPECT_EQ(fn(RBRT_LOG, I(0)), "E5");
    EXPECT_EQ(fn(RBRT_LOG, I(-1)), "E5");
    EXPECT_EQ(fn(RBRT_LOG, S(1e-37f)), "-85.19565");
    EXPECT_EQ(fn(RBRT_LOG, I(1)), " 0");
    EXPECT_EQ(fn(RBRT_SIN, I(1)), " .841471");
    EXPECT_EQ(fn(RBRT_SIN, D(1)), " .8414709848078965");
    EXPECT_EQ(fn(RBRT_SIN, L(1)), " .8414709848078965");
    EXPECT_EQ(fn(RBRT_COS, I(1)), " .5403023");
    EXPECT_EQ(fn(RBRT_COS, D(1)), " .5403023058681398");
    EXPECT_EQ(fn(RBRT_TAN, I(1)), " 1.557408");
    EXPECT_EQ(fn(RBRT_TAN, D(1)), " 1.557407724654902");
    EXPECT_EQ(fn(RBRT_TAN, D(1.5707963)), " 37320539.63431988");
    EXPECT_EQ(fn(RBRT_ATN, I(1)), " .7853982");
    EXPECT_EQ(fn(RBRT_ATN, D(1)), " .7853981633974483");
    EXPECT_EQ(op(RBRT_MUL, fnv(RBRT_ATN, I(1)), I(4)), " 3.141593");
    EXPECT_EQ(op(RBRT_MUL, fnv(RBRT_ATN, D(1)), I(4)), " 3.141592653589793");
    EXPECT_EQ(fn(RBRT_ATN, S(1e30f)), " 1.570796");
    EXPECT_EQ(fn(RBRT_ATN, D(1e300)), " 1.570796326794897");
    EXPECT_EQ(fn(RBRT_SIN, S(3.141593f)), "-3.258414E-07");
}

TEST(RbasicNumber, TrigonometryOfLargeArguments)
{
    EXPECT_EQ(fn(RBRT_SIN, S(1e5f)), " .0357488");
    EXPECT_EQ(fn(RBRT_SIN, S(1e6f)), "-.3499935");
    EXPECT_EQ(fn(RBRT_SIN, S(1e7f)), " .4205478");
    EXPECT_EQ(fn(RBRT_SIN, S(1e8f)), " .931639");
    EXPECT_EQ(fn(RBRT_SIN, S(1e9f)), " .5458434");
    EXPECT_EQ(fn(RBRT_SIN, S(5e8f)), "-.2847041");
    EXPECT_EQ(fn(RBRT_SIN, S(2e8f)), "-.6770875");
    EXPECT_EQ(fn(RBRT_SIN, S(-1e9f)), "-.5458434");
    EXPECT_EQ(fn(RBRT_COS, S(1e9f)), " .8378872");
    EXPECT_EQ(fn(RBRT_TAN, S(1e9f)), " .6514522");
    // QBasic reduces by the x87's pi, whose error shows from the eleventh digit at 1E9.
    EXPECT_EQ(fn(RBRT_SIN, D(1e9)), " .54584344943532");
    EXPECT_EQ(fn(RBRT_SIN, D(1.0737418e9)), " .4505680418195809");
    EXPECT_EQ(fn(RBRT_SIN, D(1.0737424e9)), "-.4106845213136922");
    EXPECT_EQ(fn(RBRT_SIN, D(5.36e8)), " 1.724083474159242D-02");
    EXPECT_EQ(fn(RBRT_SIN, D(5.37e8)), " .3660918697786651");
    EXPECT_EQ(fn(RBRT_SIN, S(1e10f)), "E5");
    EXPECT_EQ(fn(RBRT_SIN, D(2.2e9)), "E5");
    EXPECT_EQ(fn(RBRT_SIN, D(1e19)), "E5");
    EXPECT_EQ(fn(RBRT_COS, D(1e19)), "E5");
    EXPECT_EQ(fn(RBRT_TAN, D(1e20)), "E5");
}

TEST(RbasicNumber, FunctionBitsAsQBasic)
{
    // MKS$ and MKD$ of each, as QBasic wrote them.
    EXPECT_EQ(mks(fnv(RBRT_SQR, I(2))), "F304B53F");
    EXPECT_EQ(mks(fnv(RBRT_SIN, I(1))), "A46A573F");
    EXPECT_EQ(mks(fnv(RBRT_COS, I(1))), "40510A3F");
    EXPECT_EQ(mks(fnv(RBRT_TAN, I(1))), "2359C73F");
    EXPECT_EQ(mks(fnv(RBRT_ATN, I(1))), "DB0F493F");
    EXPECT_EQ(mks(fnv(RBRT_EXP, I(1))), "54F82D40");
    EXPECT_EQ(mks(fnv(RBRT_LOG, I(10))), "8E5D1340");
    EXPECT_EQ(mks(fnv(RBRT_SIN, I(3))), "C381103E");
    EXPECT_EQ(mks(fnv(RBRT_EXP, I(10))), "EE14AC46");
    EXPECT_EQ(mks(fnv(RBRT_LOG, I(3))), "549F8C3F");
    EXPECT_EQ(mks(fnv(RBRT_SIN, I(100))), "2EA101BF");
    EXPECT_EQ(mks(fnv(RBRT_COS, S(.5f))), "40A9603F");
    EXPECT_EQ(mks(fnv(RBRT_ATN, I(5))), "99CBAF3F");
    EXPECT_EQ(mks(fnv(RBRT_TAN, S(1.5f))), "6B9F6141");
    EXPECT_EQ(mks(fnv(RBRT_SQR, I(3))), "D7B3DD3F");
    EXPECT_EQ(mks(fnv(RBRT_EXP, I(-1))), "B25ABC3E");
    EXPECT_EQ(mks(fnv(RBRT_SQR, S(.5f))), "F304353F");
    EXPECT_EQ(mks(fnv(RBRT_LOG, S(.5f))), "187231BF");
    EXPECT_EQ(mks(fnv(RBRT_EXP, S(.5f))), "4C09D33F");
    EXPECT_EQ(mks(fnv(RBRT_ATN, I(-2))), "0DB78DBF");
    EXPECT_EQ(mks(fnv(RBRT_TAN, I(-2))), "B1D70B40");
    EXPECT_EQ(mkd(fnv(RBRT_SQR, D(2))), "CD3B7F669EA0F63F");
    EXPECT_EQ(mkd(fnv(RBRT_SIN, D(1))), "EE0C098F54EDEA3F");
    EXPECT_EQ(mkd(fnv(RBRT_SIN, L(1))), "EE0C098F54EDEA3F");
    EXPECT_EQ(mkd(fnv(RBRT_COS, D(1))), "8C06B50F284AE13F");
    EXPECT_EQ(mkd(fnv(RBRT_ATN, D(1))), "182D4454FB21E93F");
    EXPECT_EQ(mkd(fnv(RBRT_EXP, D(1))), "6957148B0ABF0540");
    EXPECT_EQ(mkd(fnv(RBRT_LOG, D(10))), "1655B5BBB16B0240");
    EXPECT_EQ(mkd(fnv(RBRT_LOG, D(2))), "EF39FAFE422EE63F");
    EXPECT_EQ(mkd(fnv(RBRT_EXP, D(-1))), "38EF2C36568BD73F");
    EXPECT_EQ(mkd(fnv(RBRT_SIN, D(100))), "B84D8CB72534E0BF");
    EXPECT_EQ(mkd(fnv(RBRT_SIN, D(1e8))), "75B623A6FCCFED3F");
    EXPECT_EQ(mkd(fnv(RBRT_ATN, D(10))), "5400162CBD89F73F");
    EXPECT_EQ(mkd(fnv(RBRT_SQR, D(3))), "AA4C58E87AB6FB3F");
}

TEST(RbasicNumber, OperatorBitsAsQBasic)
{
    EXPECT_EQ(mks(value(RBRT_POW, I(2), S(.5f))), "F304B53F");
    EXPECT_EQ(mks(value(RBRT_DIV, I(1), I(3))), "ABAAAA3E");
    EXPECT_EQ(mks(value(RBRT_ADD, S(.1f), S(.2f))), "9A99993E");
    EXPECT_EQ(mks(value(RBRT_POW, I(3), I(17))), "B850F64C");
    EXPECT_EQ(mks(value(RBRT_MUL, S(1.1f), S(1.1f))), "48E19A3F");
    EXPECT_EQ(mks(value(RBRT_POW, I(10), S(.3f))), "C264FF3F");
    EXPECT_EQ(mks(value(RBRT_DIV, I(1), I(7))), "2549123E");
    EXPECT_EQ(mks(value(RBRT_MUL, value(RBRT_DIV, I(2), I(3)), I(3))), "00000040");
    EXPECT_EQ(mks(value(RBRT_POW, I(10), I(2))), "0000C842");
    EXPECT_EQ(mks(value(RBRT_POW, I(10), I(-2))), "0AD7233C");
    EXPECT_EQ(mks(value(RBRT_POW, I(2), I(100))), "00008071");
    EXPECT_EQ(mks(value(RBRT_POW, S(1.1f), I(10))), "E3FF2540");
    EXPECT_EQ(mks(value(RBRT_POW, I(3), S(2.5f))), "526A7941");
    EXPECT_EQ(mks(value(RBRT_DIV, S(1e10f), I(3))), "A1AE464F");
    EXPECT_EQ(mks(value(RBRT_ADD, value(RBRT_DIV, I(1), I(3)), value(RBRT_DIV, I(1), I(3)))), "ABAA2A3F");
    EXPECT_EQ(mks(value(RBRT_MUL, S(.1f), I(3))), "9A99993E");
    EXPECT_EQ(mks(value(RBRT_MUL, S(1.5f), L(16777217))), "0100C04B");
    EXPECT_EQ(mks(value(RBRT_ADD, L(16777217), S(.5f))), "0100804B");
    EXPECT_EQ(mkd(value(RBRT_ADD, L(16777217), S(.5f))), "0000001800007041");
    EXPECT_EQ(mkd(value(RBRT_DIV, I(1), D(3))), "555555555555D53F");
    EXPECT_EQ(mkd(value(RBRT_DIV, I(1), I(3))), "555555555555D53F");
    EXPECT_EQ(mkd(value(RBRT_ADD, D(.1), D(.2))), "343333333333D33F");
    EXPECT_EQ(mkd(value(RBRT_POW, D(3), I(17))), "0000000C17CA9E41");
    EXPECT_EQ(mkd(value(RBRT_MUL, S(1.1f), S(1.1f))), "400AD703295CF33F");
    EXPECT_EQ(mkd(value(RBRT_POW, D(2), S(.5f))), "CD3B7F669EA0F63F");
    EXPECT_EQ(mkd(value(RBRT_POW, D(10), I(22))), "92D54D06CFF08044");
    EXPECT_EQ(mkd(value(RBRT_POW, D(10), I(-5))), "F168E388B5F8E43E");
    EXPECT_EQ(mkd(value(RBRT_POW, D(2), I(-1074))), "0100000000000000");
    EXPECT_EQ(mkd(value(RBRT_POW, D(7), I(15))), "00DC90DE82459142");
    EXPECT_EQ(mkd(value(RBRT_POW, D(3), S(2.5f))), "405663454A2D2F40");
}

TEST(RbasicNumber, WithinALastBitOfQBasics)
{
    // The x87 computes these to 64 bits before rounding them to DOUBLE; RBASIC computes in DOUBLE, and may differ in
    // the last bit.
    auto ulps = [](rbrt_num n, uint64_t expected)
    {
        double   d = rbrt_value(n);
        uint64_t bits;
        memcpy(&bits, &d, sizeof(bits));
        return bits > expected ? bits - expected : expected - bits;
    };
    EXPECT_LE(ulps(value(RBRT_POW, D(1.1), I(10)), 0x4004BFFC0C03023EULL), 1u);
    EXPECT_LE(ulps(value(RBRT_POW, D(10), I(23)), 0x44B52D02C7E14AF6ULL), 1u);
    EXPECT_LE(ulps(value(RBRT_POW, D(1.0001), I(10000)), 0x4005BEC34AABBFD3ULL), 1u);
    EXPECT_LE(ulps(value(RBRT_POW, D(10), S(.3f)), 0x3FFFEC983C0F571EULL), 1u);
    EXPECT_LE(ulps(fnv(RBRT_TAN, D(1)), 0x3FF8EB245CBEE3A6ULL), 1u);
    EXPECT_LE(ulps(fnv(RBRT_COS, D(100)), 0x3FEB981DBF665FDFULL), 1u);
    EXPECT_LE(ulps(fnv(RBRT_TAN, D(100)), 0xBFE2CA74D62B5D38ULL), 1u);
}

TEST(RbasicNumber, RndIsQBasicsSequence)
{
    // QBasic's first numbers when nothing seeds it, as RND * 16777216.
    rbrt_rnd_state r;
    rbrt_rnd_init(&r);
    const double start[] = {11837123, 8949370, 9722709, 4858052, 5065847, 12997982, 235177, 12762824};
    for(double v : start) EXPECT_EQ(rbrt_rnd(&r) * 16777216.0, v);
    EXPECT_EQ(rbrt_rnd_arg(&r, 0) * 16777216.0, 12762824);  // RND(0) repeats the last
    EXPECT_EQ(rbrt_rnd_arg(&r, 0) * 16777216.0, 12762824);
    EXPECT_EQ(rbrt_rnd_arg(&r, 5) * 16777216.0, 13664875);
}

TEST(RbasicNumber, RndOfANegativeNumberSeeds)
{
    struct Seeded
    {
        float  n;
        double first, then[3];
    };

    const Seeded cases[] = {
        {       -1,  3758214,    {601393, 1448752, 2755891}},
        {       -2, 11967619, {11113786, 12338965, 3235204}},
        {    -1.5f,  7952518,   {4795697, 5643056, 6950195}},
        {     -.5f, 12146822,  {8990001, 9837360, 11144499}},
        {     -100,  5842045, {15885644, 15769311, 8912422}},
        {    -3e9f,  3415868, {12529935, 6358934, 14835713}},
        {  -1e-10f, 11721660, {13958031, 6924310, 15367809}},
        {-123.456f,  6654994,   {9552525, 1362716, 2403695}},
        {   -65536,  2324590,    {814457, 4684376, 6590395}},
        {       -7,  1481859,   {9016634, 1853205, 1138052}},
    };
    rbrt_rnd_state r;
    rbrt_rnd_init(&r);
    for(const Seeded &c : cases)
    {
        EXPECT_EQ(rbrt_rnd_arg(&r, c.n) * 16777216.0, c.first) << c.n;
        EXPECT_EQ(rbrt_rnd_arg(&r, c.n) * 16777216.0, c.first) << c.n;  // the same seed again
        for(double v : c.then) EXPECT_EQ(rbrt_rnd(&r) * 16777216.0, v) << c.n;
    }
}

TEST(RbasicNumber, RandomizeSeedsAsQBasic)
{
    struct Seeded
    {
        double n;
        double then[4];
    };

    // In this order, each after the last, starting from where RND(-7) and three numbers left the seed.
    const Seeded cases[] = {
        {       0,    {5942583, 1127198, 13237609, 8030856}},
        {       1,   {5238059, 5391170, 14966013, 13810636}},
        {       2,  {14011487, 7239078, 12998097, 13181264}},
        {      -1,    {6884819, 12288330, 705253, 12134932}},
        {      42,     {2105223, 3021870, 2851385, 2964504}},
        {     1.5,    {10622587, 6621010, 9457869, 2236508}},
        {     100,    {11207343, 7082678, 5619361, 8529632}},
        {   65536,   {6048803, 8324698, 15233973, 10966948}},
        {   12345,     {939223, 10271806, 3400201, 1531048}},
        {  -32768,     {3513547, 6796386, 5278109, 8959468}},
        {3.14159f,   {10777343, 6619590, 12267889, 6360688}},
        {    1e10,   {10372723, 4609898, 15384709, 9941300}},
        {   .001f,   {13768487, 16692558, 407257, 12033592}},
        {  1e-30f,   {11834907, 3410034, 1035629, 14559868}},
        {    -0.5, {11595087, 13423318, 14417473, 16115712}},
        {    8e15,    {11355075, 7511930, 5908565, 7125444}},
        {     255,   {4611959, 15146078, 8208809, 12697032}},
        {     256,   {10447979, 7390594, 6411837, 13586444}},
        {   32767,    {10580383, 3180006, 1123601, 3519376}},
    };
    rbrt_rnd_state r;
    rbrt_rnd_init(&r);
    rbrt_rnd_arg(&r, -7);
    for(int i = 0; i < 3; i++) rbrt_rnd(&r);
    for(const Seeded &c : cases)
    {
        rbrt_randomize(&r, c.n);
        for(double v : c.then) EXPECT_EQ(rbrt_rnd(&r) * 16777216.0, v) << c.n;
    }
    rbrt_randomize(&r, 7);
    rbrt_randomize(&r, 7);
    EXPECT_EQ(rbrt_rnd(&r) * 16777216.0, 15304979);
    EXPECT_EQ(rbrt_rnd(&r) * 16777216.0, 3608458);
    EXPECT_EQ(rbrt_rnd(&r) * 16777216.0, 10557477);
    rbrt_rnd_arg(&r, -1);
    rbrt_randomize(&r, 5);
    EXPECT_EQ(rbrt_rnd(&r) * 16777216.0, 15006001);
    EXPECT_EQ(rbrt_rnd(&r) * 16777216.0, 11712304);
    EXPECT_EQ(rbrt_rnd(&r) * 16777216.0, 12859699);
    rbrt_randomize(&r, 5);
    rbrt_rnd_arg(&r, -1);
    EXPECT_EQ(rbrt_rnd_arg(&r, 0) * 16777216.0, 3758214);
}