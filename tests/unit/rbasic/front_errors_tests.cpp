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
 * @file front_errors_tests.cpp
 * @brief Syntax errors: each message is the one QBasic 1.1 showed when the same line was typed in its editor.
 *
 * The column is where QBasic puts the cursor, counted from 1 as its status line counts: the start of the token it
 * could not take, or just past the line's end. Columns were read on QBasic for x =, PRINT 1 +, x = 1 2, x = 1E99,
 * x% = 1.5%, x = 1E, PRINT = 1 and x=1E2#; the others follow the same rule.
 */

#include <gtest/gtest.h>

#include "front_helpers.h"

namespace
{
struct Error
{
    const char *typed;
    const char *message;
    unsigned    column;
};

const Error errors[] = {
    // clang-format off
    {"x=", "Expected: expression", 3},
    {"print 1 +", "Expected: expression", 10},
    {"x = (1 + 2", "Expected: )", 11},
    {"if a", "Expected: THEN", 5},
    {"for i=1", "Expected: TO", 8},
    {"for i 1 to 2", "Expected: =", 7},
    {"goto", "Expected: label or line number", 5},
    {"x = 1 2", "Expected: end-of-statement", 7},
    {"next 1", "Expected: variable or end-of-statement", 6},
    {"open \"f\" for input", "Expected: ACCESS or LOCK or SHARED or AS or ,", 19},
    {"open \"f\" for foo as 1", "Expected: APPEND or INPUT or OUTPUT or RANDOM or BINARY", 14},
    {"select a", "Expected: CASE", 8},
    {"loop foo", "Expected: WHILE or UNTIL or end-of-statement", 6},
    {"do foo", "Expected: WHILE or UNTIL or end-of-statement", 4},
    {"end foo", "Expected: DEF or FUNCTION or IF or SELECT or SUB or TYPE or end-of-statement", 5},
    {"exit", "Expected: DEF or FUNCTION or SUB or DO or FOR", 5},
    {"on a", "Expected: GOTO or GOSUB", 5},
    {"on error", "Expected: GOTO", 9},
    {"dim a as", "Expected: INTEGER or LONG or SINGLE or DOUBLE or STRING or identifier", 9},
    {"x = 1e99", "Overflow", 5},
    {"x% = 1.5%", "Illegal number", 6},
    {"x = 40000%", "Illegal number", 5},
    {"sub", "Expected: identifier", 4},
    {"const a", "Expected: =", 8},
    {"x$ = mid$(a$)", "Expected: ,", 13},
    {"x$ = chr$()", "Expected: expression", 11},
    {"x$ = left$(a$ 1)", "Expected: ,", 15},
    {"x = y(1 2)", "Expected: )", 9},
    {"print using", "Expected: expression", 12},
    {"print using \"#\"", "Expected: ;", 16},
    {"line (1,1)", "Expected: -", 11},
    {"circle", "Expected: STEP or (", 7},
    {"pset 1", "Expected: STEP or (", 6},
    {"swap a", "Expected: ,", 7},
    {"let", "Expected: variable=expression", 4},
    {"x = a +* b", "Expected: expression", 8},
    {"x = abs", "Expected: (", 8},
    {"x = timer(1)", "Expected: end-of-statement", 10},
    {"on timer gosub 10", "Expected: (", 10},
    {"key(1)", "Expected: ON or OFF or STOP", 7},
    {"timer", "Expected: ON or OFF or STOP", 6},
    {"uevent=1", "Expected: ON or OFF or STOP", 7},
    {"name \"a\"", "Expected: AS", 9},
    {"field #1, 10", "Expected: AS", 13},
    {"lset a", "Expected: =", 7},
    {"mid$(a$,1)", "Expected: =", 11},
    {"read", "Expected: variable", 5},
    {"erase", "Expected: variable", 6},
    {"declare x", "Expected: FUNCTION or SUB", 9},
    {"x = @", "Expected: expression", 5},
    {")", "Expected: statement", 1},
    {"@", "Expected: statement", 1},
    {"x = 1e", "Expected: end-of-statement", 6},
    {"x = &h", "Overflow", 5},
    {"x(1 = 2", "Expected: )", 8},
    {"print = 1", "Syntax error", 7},
    {"case is", "Expected: <, <=, >, >=, =, or <>", 8},
    {"case", "Expected: ELSE or expression or IS or <, <=, >, >=, =, or <>", 5},
    {"def fn", "Invalid identifier", 5},
    {"type", "Expected: identifier", 5},
    {"x$ = \"a\" \"b\"", "Expected: end-of-statement", 10},
    {"do while", "Expected: expression", 9},
    {"print #", "Expected: expression", 8},
    {"100 100 print", "Expected: statement", 5},
    {"dim", "Expected: SHARED", 4},
    {"redim", "Expected: SHARED or variable", 6},
    {"common", "Expected: SHARED", 7},
    {"sub x(", "Expected: variable or )", 7},
    {"input #", "Expected: expression", 8},
    {"input \"a\" a", "Expected: ; or ,", 11},
    {"input", "Expected: # or ; or string constant or variable", 6},
    {"line input", "Expected: # or ; or string constant or variable", 11},
    {"line", "Expected: STEP or ( or -", 5},
    {"line (1,1)-(2,2),,x", "Expected: BF or B or , or end-of-statement", 19},
    {"for i = 1 to 2 step", "Expected: expression", 20},
    {"for 1 = 1 to 2", "Expected: variable", 5},
    {"next i j", "Expected: , or end-of-statement", 8},
    {"case 1 to", "Expected: expression", 10},
    {"elseif a", "Expected: THEN", 9},
    {"end if x", "Expected: end-of-statement", 8},
    {"type x y", "Expected: identifier or end-of-statement", 8},
    {"declare function f(byval)", "Expected: identifier", 25},
    {"open \"f\" for input as", "Expected: # or expression", 22},
    {"get #1,", "Expected: expression or ,", 8},
    {"get", "Expected: # or expression", 4},
    {"put (1,1)", "Expected: ,", 10},
    {"locate ,,,,,,", "Expected: end-of-statement", 12},
    {"call", "Expected: identifier", 5},
    {"on key(1)", "Expected: GOSUB", 10},
    {"abcdefghijabcdefghijabcdefghijabcdefghijk = 1", "Identifier too long", 1},
    {"cls x y", "Expected: end-of-statement", 7},
    {"dim a(1 to)", "Expected: expression", 11},
    {"dim a as string *", "Syntax error", 18},
    {"def fna(x", "Expected: , or )", 10},
    {"x = instr(", "Expected: expression", 11},
    {"endif=1", "Expected: end-of-statement", 6},
    {"shared a", "Illegal outside of SUB/FUNCTION", 1},
    {"x=1e2#", "Expected: end-of-statement", 6},
    {"x(1) 2", "Expected: end-of-statement", 6},
    {"x 1 2", "Expected: end-of-statement", 5},
    {"x(1, 2)", "Expected: =", 8},
    {"key", "Expected: OFF or ON or LIST or ( or expression", 4},
    {"const", "Expected: identifier", 6},
    {"def x", "Expected: identifier that begins with FN", 5},
    {"for i=1 to 2 3", "Expected: STEP or end-of-statement", 14},
    {"open \"f\"", "Expected: FOR or ACCESS or LOCK or SHARED or AS or ,", 9},
    {"open \"f\" for input access", "Expected: READ or WRITE", 26},
    {"open \"f\" for input access read", "Expected: WRITE or LOCK or SHARED or AS or ,", 31},
    {"put (1,1),a,foo", "Expected: AND or OR or PRESET or PSET or XOR", 13},
    {"defint 1", "Expected: letter", 8},
    {"dim a b", "Expected: , or end-of-statement", 7},
    {"sub foo bar", "Expected: ( or end-of-statement", 9},
    {"case 1 2", "Expected: TO or end-of-statement", 8},
    {"x = a(1).", "Expected: identifier", 10},
    {"write #1 a", "Expected: ,", 10},
    {"option base", "Expected: 0 or 1", 12},
    {"get #1 a", "Expected: , or end-of-statement", 8},
    // clang-format on
};
}  // namespace

TEST(FrontErrors, MessagesAndColumnsAsQBasic)
{
    FrontFixture f;
    for(const Error &e : errors)
        EXPECT_EQ(f.list(e.typed), std::string("error: ") + e.message + " @ " + std::to_string(e.column)) << e.typed;
}

TEST(FrontErrors, SharedOnlyInProcedures)
{
    FrontFixture f;
    EXPECT_EQ(f.list("SHARED a, b()", RBF_CTX_PROC), "SHARED a, b()");
}

TEST(FrontErrors, ErrorLinesKeepTheirText)
{
    FrontFixture f;
    rbf_line    *line = rbf_line_parse(f.names, "if  a", 5, 0);
    char         buf[32];
    rbf_line_list(line, f.names, buf, sizeof(buf));
    EXPECT_STREQ(buf, "if  a");
    EXPECT_EQ(line->body, nullptr);
    rbf_line_free(line);
}