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
 * @file functions_tests.cpp
 * @brief Unit tests for lib/shell's variable functions.
 *
 * The examples are those of the 4DOS help, where it gives them.
 */

#include <string>

#include <gtest/gtest.h>

#include <shell/functions.h>

namespace
{

std::string call(const std::string &name, const std::string &arguments)
{
    shell_function_options options{0, 10, nullptr,
                                   [](void *, long long low, long long high) { return (low + high) / 2; }};
    char                   out[512];
    shell_function_status  status =
        shell_function(name.data(), name.size(), arguments.c_str(), &options, out, sizeof(out));

    return status == SHELL_FUNCTION_OK ? std::string(out) : "<" + std::to_string(status) + ">";
}

}  // namespace

TEST(ShellFunctions, Strings)
{
    EXPECT_EQ(call("len", "hello"), "5");
    EXPECT_EQ(call("upper", "Mixed Case"), "MIXED CASE");
    EXPECT_EQ(call("Lower", "Mixed Case"), "mixed case");
    EXPECT_EQ(call("trim", " \t a b \t "), "a b");
    EXPECT_EQ(call("left", "2,jpsoft"), "jp");
    EXPECT_EQ(call("left", "-2,jpsoft"), "jpso");
    EXPECT_EQ(call("left", "9,jp"), "jp");
    EXPECT_EQ(call("right", "4,jpsoft"), "soft");
    EXPECT_EQ(call("right", "-2,jpsoft"), "soft");
    EXPECT_EQ(call("left", "3,a,b,c"), "a,b") << "the string takes the rest";
    EXPECT_EQ(call("instr", "0,2,12:34:56"), "12");
    EXPECT_EQ(call("instr", "1,-2,12:34:56"), "56");
    EXPECT_EQ(call("instr", "3,,12:34:56"), "34:56");
    EXPECT_EQ(call("substr", "jpsoft,2,2"), "so");
    EXPECT_EQ(call("index", "abcdeabcde,cd"), "2");
    EXPECT_EQ(call("index", "abcdeabcde,cd,2"), "7");
    EXPECT_EQ(call("index", "abcdeabcde,cd,0"), "2");
    EXPECT_EQ(call("index", "abcdeabcde,cd,-1"), "7");
    EXPECT_EQ(call("index", "abc,x"), "-1");
    EXPECT_EQ(call("insert", "1,arm,wing"), "warming");
    EXPECT_EQ(call("replace", "w,ch,warming"), "charming");
    EXPECT_EQ(call("strip", "AaEe,All Good Men"), "ll Good Mn");
    EXPECT_EQ(call("strip", "\",\",a,b,c"), "abc");
    EXPECT_EQ(call("repeat", "-,5"), "-----");
    EXPECT_EQ(call("format", "12,JPSoftware"), "  JPSoftware");
    EXPECT_EQ(call("format", ".3,JPSoftware"), "JPS");
    EXPECT_EQ(call("format", "4,5"), "   5");
    EXPECT_EQ(call("format", "04,5"), "0005");
    EXPECT_EQ(call("format", "-04,5"), "5000");
    EXPECT_EQ(call("format", "-6,ab"), "ab    ");
    EXPECT_EQ(call("ascii", "AB"), "65 66");
    EXPECT_EQ(call("char", "65 66 67"), "ABC");
    EXPECT_EQ(call("caps", "\" \",hello big world"), "Hello Big World");
    EXPECT_EQ(call("wild", "C:\\UTIL\\BIN,*\\UTIL*"), "1");
    EXPECT_EQ(call("wild", "C:\\DOS,*\\UTIL*"), "0");
}

TEST(ShellFunctions, Words)
{
    EXPECT_EQ(call("word", "2,NOW IS THE TIME"), "THE");
    EXPECT_EQ(call("word", "-0,NOW IS THE TIME"), "TIME");
    EXPECT_EQ(call("word", "-2,NOW IS THE TIME"), "IS");
    EXPECT_EQ(call("word", "\"=\",1,2 + 2=4"), "4");
    EXPECT_EQ(call("word", "9,NOW IS"), "");
    EXPECT_EQ(call("words", "NOW  IS THE TIME"), "4");
    EXPECT_EQ(call("words", "\";\",a;b;;c"), "3");
    EXPECT_EQ(call("field", "\";\",2,a;b;;c"), "") << "fields do not skip empty ones";
    EXPECT_EQ(call("field", "\";\",3,a;b;;c"), "c");
}

TEST(ShellFunctions, Numbers)
{
    EXPECT_EQ(call("eval", "3 + 4 * 2"), "11");
    EXPECT_EQ(call("eval", "1 / 0"), "<" + std::to_string(SHELL_FUNCTION_DIVIDE) + ">");
    EXPECT_EQ(call("inc", "41"), "42");
    EXPECT_EQ(call("dec", "0"), "-1");
    EXPECT_EQ(call("abs", "-12.5"), "12.5");
    EXPECT_EQ(call("int", "-3.75"), "-3");
    EXPECT_EQ(call("int", ".75"), "0");
    EXPECT_EQ(call("decimal", "-3.75"), "75");
    EXPECT_EQ(call("comma", "1234567.5"), "1,234,567.5");
    EXPECT_EQ(call("comma", "-999"), "-999");
    EXPECT_EQ(call("digits", "0123"), "1");
    EXPECT_EQ(call("digits", "1.5"), "0");
    EXPECT_EQ(call("numeric", "-1,234.5"), "1");
    EXPECT_EQ(call("numeric", ".07"), "1");
    EXPECT_EQ(call("numeric", ".a"), "0");
    EXPECT_EQ(call("numeric", ".07.01"), "0");
    EXPECT_EQ(call("max", "3,9,-2"), "9");
    EXPECT_EQ(call("min", "3,9,-2"), "-2");
    EXPECT_EQ(call("convert", "2,10,1010101"), "85");
    EXPECT_EQ(call("convert", "10,16,32"), "20");
    EXPECT_EQ(call("convert", "2,10,102"), "<" + std::to_string(SHELL_FUNCTION_SYNTAX) + ">");
    EXPECT_EQ(call("random", "1,9"), "5");
}

TEST(ShellFunctions, Dates)
{
    EXPECT_EQ(call("date", "1-1-80"), "0");
    EXPECT_EQ(call("date", "01-02-1980"), "1");
    EXPECT_EQ(call("date", "2000-03-01"), call("date", "3/1/00"));
    EXPECT_EQ(call("makedate", "0"), "01-01-80");
    EXPECT_EQ(call("makedate", call("date", "12-16-2026") + ",4"), "2026-12-16");
    EXPECT_EQ(call("makedate", call("date", "12-16-2026") + ",2"), "16/12/26");
    EXPECT_EQ(call("day", "12-16-2026"), "16");
    EXPECT_EQ(call("month", "12-16-2026"), "12");
    EXPECT_EQ(call("year", "12-16-79"), "2079");
    EXPECT_EQ(call("year", "12-16-80"), "1980");
    EXPECT_EQ(call("dow", "12-16-2026"), "Wed");
    EXPECT_EQ(call("dowf", "12-16-2026"), "Wednesday");
    EXPECT_EQ(call("dowi", "12-13-2026"), "1");
    EXPECT_EQ(call("doy", "12-31-2024"), "366");
    EXPECT_EQ(call("date", "2-30-2026"), "<" + std::to_string(SHELL_FUNCTION_SYNTAX) + ">");
    EXPECT_EQ(call("time", "01:02:03"), "3723");
    EXPECT_EQ(call("time", "23:59"), "86340");
    EXPECT_EQ(call("maketime", "3723"), "01:02:03");
    EXPECT_EQ(call("makeage", "01-01-2001,12:00:00"), call("makeage", "01-01-2001,12:00:01"));
    EXPECT_LT(std::stoll(call("makeage", "1-1-85")), std::stoll(call("makeage", "1-1-2026")));
}

TEST(ShellFunctions, Unknown)
{
    EXPECT_EQ(call("nothing", "x"), "<" + std::to_string(SHELL_FUNCTION_UNKNOWN) + ">");
    EXPECT_EQ(call("left", "x"), "<" + std::to_string(SHELL_FUNCTION_SYNTAX) + ">");
}

TEST(ShellFunctions, DatesInTheCountrysOrder)
{
    int y, m, d;

    shell_date_order = 1;  // Day, month, year
    ASSERT_TRUE(shell_parse_date("6.12.26", &y, &m, &d));
    EXPECT_EQ(y, 2026);
    EXPECT_EQ(m, 12);
    EXPECT_EQ(d, 6);

    shell_date_order = 2;  // Year, month, day
    ASSERT_TRUE(shell_parse_date("26-12-06", &y, &m, &d));
    EXPECT_EQ(y, 2026);
    EXPECT_EQ(d, 6);

    ASSERT_TRUE(shell_parse_date("2026-12-06", &y, &m, &d));
    EXPECT_EQ(m, 12);

    shell_date_separator = '.';
    shell_date_order     = 1;
    EXPECT_EQ(call("makedate", "1"), "02.01.80");

    shell_date_separator = 0;
    shell_date_order     = 0;
    EXPECT_EQ(call("makedate", "1"), "01-02-80");
    ASSERT_TRUE(shell_parse_date("12-06-26", &y, &m, &d));
    EXPECT_EQ(m, 12);
    EXPECT_EQ(d, 6);
}