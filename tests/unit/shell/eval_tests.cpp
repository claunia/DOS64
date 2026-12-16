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
 * @file eval_tests.cpp
 * @brief Unit tests for lib/shell's expression evaluator.
 */

#include <string>

#include <gtest/gtest.h>

#include <shell/eval.h>

namespace
{

std::string eval(const std::string &expression, unsigned low = 0, unsigned high = 10)
{
    char              out[64];
    shell_eval_status status = shell_eval(expression.data(), expression.size(), low, high, out, sizeof(out));

    if(status != SHELL_EVAL_OK) return "error " + std::to_string(status);

    return out;
}

}  // namespace

TEST(ShellEval, Arithmetic)
{
    EXPECT_EQ(eval("1 + 2"), "3");
    EXPECT_EQ(eval("3 + 4 * 2"), "11");
    EXPECT_EQ(eval("(3 + 4) * 2"), "14");
    EXPECT_EQ(eval("10 - 20"), "-10");
    EXPECT_EQ(eval("-5 + +2"), "-3");
    EXPECT_EQ(eval("2 ** 10"), "1024");
    EXPECT_EQ(eval("2 ** -2"), "0.25");
    EXPECT_EQ(eval("-2 ** 2"), "4");
    EXPECT_EQ(eval("7 \\ 2"), "3");
    EXPECT_EQ(eval("-7 \\ 2"), "-3");
    EXPECT_EQ(eval("20 % 3"), "2");
    EXPECT_EQ(eval("1.5 * 1.5"), "2.25");
    EXPECT_EQ(eval("0x10 + 0x10"), "32");
    EXPECT_EQ(eval("1,000 + 1"), "1001");
    EXPECT_EQ(eval("  42  "), "42");
}

TEST(ShellEval, Decimals)
{
    EXPECT_EQ(eval("3 / 7"), "0.4285714285");
    EXPECT_EQ(eval("3 / 6=2.4"), "0.50");
    EXPECT_EQ(eval("3 / 6=4.4"), "0.5000");
    EXPECT_EQ(eval("3 / 7=.4"), "0.4286");
    EXPECT_EQ(eval("3 / 7=2"), "0.43");
    EXPECT_EQ(eval("2 / 3", 0, 2), "0.67");
    EXPECT_EQ(eval("1 / 3", 0, 0), "0");
    EXPECT_EQ(eval("-1 / 3=2"), "-0.33");
    EXPECT_EQ(eval("1.10 + 0"), "1.1");
}

TEST(ShellEval, Bitwise)
{
    EXPECT_EQ(eval("12 AND 10"), "8");
    EXPECT_EQ(eval("12 & 10"), "8");
    EXPECT_EQ(eval("12 or 3"), "15");
    EXPECT_EQ(eval("12 | 3"), "15");
    EXPECT_EQ(eval("12 XOR 10"), "6");
    EXPECT_EQ(eval("12 ^ 10"), "6");
    EXPECT_EQ(eval("1 << 4"), "16");
    EXPECT_EQ(eval("256 >> 4"), "16");
    EXPECT_EQ(eval("1 + 1 << 2"), "8");
}

TEST(ShellEval, Limits)
{
    EXPECT_EQ(eval("99999999999999999999 + 0"), "99999999999999999999");
    EXPECT_EQ(eval("99999999999999999999 + 1"), "error " + std::to_string(SHELL_EVAL_OVERFLOW));
    EXPECT_EQ(eval("10000000000 * 10000000000"), "error " + std::to_string(SHELL_EVAL_OVERFLOW));
    EXPECT_EQ(eval("1234567890 * 1234567890"), "1524157875019052100");
    EXPECT_EQ(eval("0.0000000001 * 0.5=.10"), "0");
    EXPECT_EQ(eval("1 / 0"), "error " + std::to_string(SHELL_EVAL_DIVIDE));
    EXPECT_EQ(eval("1 % 0"), "error " + std::to_string(SHELL_EVAL_DIVIDE));
    EXPECT_EQ(eval("1 +"), "error " + std::to_string(SHELL_EVAL_SYNTAX));
    EXPECT_EQ(eval("(1"), "error " + std::to_string(SHELL_EVAL_SYNTAX));
    EXPECT_EQ(eval("1 2"), "error " + std::to_string(SHELL_EVAL_SYNTAX));
    EXPECT_EQ(eval("2 ** 0.5"), "error " + std::to_string(SHELL_EVAL_SYNTAX));
}

TEST(ShellEval, Numbers)
{
    EXPECT_TRUE(shell_is_number("12", 2));
    EXPECT_TRUE(shell_is_number("-1.5", 4));
    EXPECT_TRUE(shell_is_number(".07", 3));
    EXPECT_FALSE(shell_is_number(".07.01", 6));
    EXPECT_FALSE(shell_is_number(".a", 2));
    EXPECT_FALSE(shell_is_number("-", 1));
    EXPECT_FALSE(shell_is_number("\"2\"", 3));

    EXPECT_LT(shell_number_compare("2", 1, "19", 2), 0);
    EXPECT_GT(shell_number_compare("2.5", 3, "-19", 3), 0);
    EXPECT_EQ(shell_number_compare("2.50", 4, "+2.5", 4), 0);
}