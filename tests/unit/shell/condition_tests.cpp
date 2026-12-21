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
 * @file condition_tests.cpp
 * @brief Unit tests for lib/shell's IF conditions.
 */

#include <set>
#include <string>

#include <gtest/gtest.h>

#include <shell/condition.h>

namespace
{

std::set<std::string> files = {"A.TXT", "B.TXT", "C:\\TEMP\\NUL", "C:\\MY FILES\\NUL"}, directories = {"DOS"},
                      variables = {"PATH"};
int                   level     = 3;

bool in(const std::set<std::string> &set, const char *name)
{
    std::string upper(name);

    for(char &c : upper) c = (char)toupper((unsigned char)c);

    return set.count(upper) != 0;
}

const shell_tests tests = {
    nullptr,
    [](void *, const char *name) { return in(variables, name); },
    [](void *, const char *name) { return in(files, name); },
    [](void *, const char *name) { return in(directories, name); },
    nullptr,
    nullptr,
    [](void *, const char *name) { return in({"ECHO", "DIR"}, name); },
    nullptr,
    [](void *) { return level; },
};

struct Result
{
    shell_status status;
    bool         value;
    std::string  rest;
};

Result test(const std::string &text)
{
    Result r{};
    size_t used = 0;

    r.status = shell_condition(text.data(), text.size(), &tests, &r.value, &used);
    r.rest   = text.substr(used);

    return r;
}

bool truth(const std::string &text)
{
    Result r = test(text + " echo");

    EXPECT_EQ(r.status, SHELL_OK) << text;
    EXPECT_EQ(r.rest, "echo") << text;

    return r.value;
}

}  // namespace

TEST(ShellCondition, Comparisons)
{
    EXPECT_TRUE(truth("a == A"));
    EXPECT_TRUE(truth("abc EQ ABC"));
    EXPECT_TRUE(truth("abc ne abd"));
    EXPECT_TRUE(truth("2 lt 19"));
    EXPECT_FALSE(truth("\"2\" lt \"19\""));
    EXPECT_TRUE(truth("a LT abc"));
    EXPECT_TRUE(truth("hello_there GT hello"));
    EXPECT_TRUE(truth("1.5 GE 1.50"));
    EXPECT_TRUE(truth("-3 LE 2"));
    EXPECT_TRUE(truth("\"a b\" == \"A B\""));
}

TEST(ShellCondition, WithoutBlanks)
{
    EXPECT_TRUE(truth("\"\"==\"\""));
    EXPECT_FALSE(truth("\"x\"==\"\""));
    EXPECT_TRUE(truth("abc!=abd"));
    EXPECT_TRUE(truth("x== x"));
    EXPECT_TRUE(truth("errorlevel==3"));
}

TEST(ShellCondition, StatusTests)
{
    EXPECT_TRUE(truth("exist a.txt"));
    EXPECT_TRUE(truth("EXIST \"b.txt\""));
    EXPECT_FALSE(truth("exist c.txt"));
    EXPECT_TRUE(truth("isdir dos"));

    // DOS's test for a directory, which the system's search answers: the path reaches the test whole.
    EXPECT_TRUE(truth("exist C:\\TEMP\\NUL"));
    EXPECT_TRUE(truth("not exist C:\\NOSUCH\\NUL"));
    EXPECT_TRUE(truth("exist \"C:\\My Files\\NUL\""));
    EXPECT_TRUE(truth("direxist dos"));
    EXPECT_TRUE(truth("defined path"));
    EXPECT_FALSE(truth("defined nothing"));
    EXPECT_TRUE(truth("isinternal dir"));
    EXPECT_FALSE(truth("isalias dir"));
    EXPECT_TRUE(truth("errorlevel 3"));
    EXPECT_TRUE(truth("errorlevel 2"));
    EXPECT_FALSE(truth("errorlevel 4"));
    EXPECT_TRUE(truth("errorlevel lt 4"));
    EXPECT_FALSE(truth("errorlevel eq 2"));
}

TEST(ShellCondition, Combinations)
{
    EXPECT_TRUE(truth("not exist c.txt"));
    EXPECT_FALSE(truth("NOT a == a"));
    EXPECT_TRUE(truth("a == a .and. b == b"));
    EXPECT_FALSE(truth("a == a .and. b == c"));
    EXPECT_TRUE(truth("a == b .or. b == b"));
    EXPECT_FALSE(truth("a == a .xor. b == b"));
    EXPECT_TRUE(truth("a == a .xor. b == c"));
    // From left to right, without precedence: (false .or. true) .and. false.
    EXPECT_FALSE(truth("a == b .or. b == b .and. c == d"));
    EXPECT_TRUE(truth("a == b .or. (b == b .and. c == c)"));
    EXPECT_TRUE(truth("(a == a .and. (b == c .or. c == c))"));
    EXPECT_TRUE(truth("not (a == b .or. b == c)"));
    // Parentheses around a single test are part of its strings.
    EXPECT_TRUE(truth("(a == (a"));
}

TEST(ShellCondition, Rest)
{
    Result r = test("exist a.txt (echo yes) else (echo no)");

    EXPECT_EQ(r.status, SHELL_OK);
    EXPECT_TRUE(r.value);
    EXPECT_EQ(r.rest, "(echo yes) else (echo no)");

    r = test("a == a then");
    EXPECT_EQ(r.rest, "then");

    r = test("a == a");
    EXPECT_EQ(r.status, SHELL_OK);
    EXPECT_EQ(r.rest, "");
}

TEST(ShellCondition, Errors)
{
    EXPECT_EQ(test("").status, SHELL_EMPTY);
    EXPECT_EQ(test("a ==").status, SHELL_EMPTY);
    EXPECT_EQ(test("a b").status, SHELL_EMPTY);
    EXPECT_EQ(test("exist").status, SHELL_EMPTY);
    EXPECT_EQ(test("errorlevel").status, SHELL_EMPTY);
}