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
 * @file interp_fast_tests.cpp
 * @brief The interpreter's fast forms give what the general path gives: overflow, division by zero, subscripts out of
 *        range, rounding to SINGLE and no negative zero.
 */

#include "interp_helpers.h"

#include <gtest/gtest.h>

/** Each error of the fast forms, taken by ON ERROR at the statement that raised it: RESUME NEXT goes on after it. */
TEST(MachineFast, ErrorsOfTheFastForms)
{
    EXPECT_EQ(run_program("ON ERROR GOTO e\n"
                          "a% = 32767: a% = a% + 1: PRINT \"no\"\n"
                          "a% = -32768: a% = a% - 1: PRINT \"no\"\n"
                          "a% = 200: a% = a% * a%: PRINT \"no\"\n"
                          "l& = 2147483647: l& = l& + 1: PRINT \"no\"\n"
                          "l& = 70000: l& = l& * l&: PRINT \"no\"\n"
                          "l& = 40000: a% = l&: PRINT \"no\"\n"
                          "d# = 1: z# = 0: d# = d# / z#: PRINT \"no\"\n"
                          "d# = z# / z#: PRINT \"no\"\n"
                          "d# = 1D+300: d# = d# * d#: PRINT \"no\"\n"
                          "d# = 1D+300: s! = d#: PRINT \"no\"\n"
                          "DIM v%(5): i% = 6: v%(i%) = 1: PRINT \"no\"\n"
                          "i% = -1: PRINT v%(i%): PRINT \"no\"\n"
                          "END\n"
                          "e: PRINT ERR; : RESUME NEXT\n"),
              " 6 no\n 6 no\n 6 no\n 6 no\n 6 no\n 6 no\n 11 no\n 6 no\n 6 no\n 6 no\n 9 no\n 9 no\n");
}

/** Results the fast forms compute: comparisons, logic, SINGLE rounding, conversions and no negative zero. */
TEST(MachineFast, ValuesOfTheFastForms)
{
    EXPECT_EQ(run_program("a% = 7: b% = 9: PRINT a% < b%; a% = b%; a% >= b%; a% AND b%; a% OR b%; a% XOR b%\n"
                          "l& = 100000: m& = -5: PRINT l& > m&; l& <> m&; l& + m&; l& AND 65535; l& XOR m&\n"
                          "x# = 1 / 3: s! = x#: PRINT s!; x#; s! = x#\n"
                          "d# = -1: d# = d# * 0: PRINT d#; STR$(d#)\n"
                          "a% = -3: l& = a%: s! = a%: d# = l&: PRINT l&; s!; d#\n"
                          "s! = 2.5: d# = s!: t! = s!: PRINT d#; t!; s! * 2\n"
                          "PRINT LEN(\"\"); LEN(\"abc\")\n"),
              "-1  0  0  1  15  14\n"
              "-1 -1  99995  34464 -100005\n"
              " .3333333  .3333333333333333  0\n"
              " 0  0\n"
              "-3 -3 -3\n"
              " 2.5  2.5  5\n"
              " 0  3\n");
}