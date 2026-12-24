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
 * @file conditions_tests.cpp
 * @brief Tests of the expressions DEBUG's breakpoints and watchpoints take: conditions, and where a variable is, on
 * the images the SDK built.
 */

#include <cstdint>
#include <string>

#include <gtest/gtest.h>

#include "debugged.h"
#include "expr.h"

namespace
{

bool truth(stopped &scope, const char *text, std::string *error = nullptr)
{
    bool result = false;
    char why[256];

    bool ok = dbg_expr_truth(&scope.env, text, &result, why, sizeof(why));

    if(error) *error = ok ? "" : why;

    EXPECT_TRUE(ok || error) << text << ": " << why;
    return result;
}

TEST(conditions, ReadsGlobalsAndConstants)
{
    program p;
    stopped s(p);

    EXPECT_TRUE(truth(s, "counter == 7"));
    EXPECT_TRUE(truth(s, "counter + 1 == 8 && paint == 2"));
    EXPECT_FALSE(truth(s, "counter > 10 || paint != 2"));
    EXPECT_TRUE(truth(s, "(counter * 2) % 5 == 4"));
    EXPECT_FALSE(truth(s, "!counter"));
    EXPECT_TRUE(truth(s, "-counter < 0 && ~0 == -1"));
    EXPECT_TRUE(truth(s, "0x10 == 16 && 010 == 8 && 'A' == 65 && '\\n' == 10"));
    EXPECT_TRUE(truth(s, "'\\0' == 0 && '\\\\' == 92 && '\\'' == 39"));
    EXPECT_TRUE(truth(s, "1 << 4 == 16 && (6 & 3) == 2 && (6 | 1) == 7 && (6 ^ 2) == 4"));
    EXPECT_TRUE(truth(s, "$rax == 5 && $RSP == 0x17000"));
    EXPECT_TRUE(truth(s, "greeting != 0"));
    EXPECT_TRUE(truth(s, "ratio == 0.5 && ratio * 4 > 1"));
}

TEST(conditions, SaysWhatItCannotEvaluate)
{
    program     p;
    stopped     s(p);
    std::string error;

    truth(s, "nosuch == 1", &error);
    EXPECT_EQ(error, "No symbol \"nosuch\" in the current context");
    truth(s, "origin == 0", &error);
    EXPECT_EQ(error, "The expression is not a number or a pointer");
    truth(s, "counter ==", &error);
    EXPECT_EQ(error, "The expression ends too early");
    truth(s, "counter / 0", &error);
    EXPECT_EQ(error, "Division by zero");
    truth(s, "(counter", &error);
    EXPECT_EQ(error, "A ) is missing");
    truth(s, "counter 7", &error);
    EXPECT_EQ(error, "Syntax error at \"7\"");
    truth(s, "$rzz", &error);
    EXPECT_EQ(error, "There is no register $rzz");
}

TEST(conditions, ReadsTheLocalsOfTheScopeHoldingRip)
{
    program  p;
    uint64_t inside = address_of(p, line_of("total += square;"));
    uint64_t after  = address_of(p, line_of("return total;"));
    stopped  s(p, inside);

    // The stack's words are 42: n, total and the block's square are read from it.
    EXPECT_TRUE(truth(s, "total == 42 && n == 42 && square == 42 && i == 42"));

    // square's block does not hold the return: there is no such variable there.
    std::string error;
    stopped     outside(p, after);

    EXPECT_TRUE(truth(outside, "total == 42"));
    truth(outside, "square == 42", &error);
    EXPECT_EQ(error, "No symbol \"square\" in the current context");
}

TEST(conditions, PlacesVariablesForWatchpoints)
{
    program  p;
    stopped  s(p, address_of(p, line_of("total += square;")));
    uint64_t address, size;
    char     error[256];

    ASSERT_TRUE(dbg_expr_lvalue(&s.env, "counter", &address, &size, error, sizeof(error)));
    EXPECT_EQ(address, dbg_variable_named(&p.info(), "counter")->address);
    EXPECT_EQ(size, 4u);

    ASSERT_TRUE(dbg_expr_lvalue(&s.env, "total", &address, &size, error, sizeof(error)));
    EXPECT_GE(address, stack_low);
    EXPECT_LT(address, stack_high);
    EXPECT_EQ(size, 4u);

    ASSERT_TRUE(dbg_expr_lvalue(&s.env, "origin", &address, &size, error, sizeof(error)));
    EXPECT_EQ(size, 12u);

    EXPECT_FALSE(dbg_expr_lvalue(&s.env, "counter + 1", &address, &size, error, sizeof(error)));
    EXPECT_FALSE(dbg_expr_lvalue(&s.env, "nosuch", &address, &size, error, sizeof(error)));
    EXPECT_STREQ(error, "No symbol \"nosuch\" in the current context");
}

}  // namespace