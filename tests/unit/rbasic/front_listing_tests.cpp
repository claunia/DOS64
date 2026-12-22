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
 * @file front_listing_tests.cpp
 * @brief How lines are listed again: each expected text is what QBasic 1.1 made of the same line typed in its editor.
 */

#include <gtest/gtest.h>

#include "front_helpers.h"

class FrontListing : public ::testing::Test, public FrontFixture
{
};

TEST_F(FrontListing, Basics)
{
    EXPECT_EQ(list("print 1+2"), "PRINT 1 + 2");
    EXPECT_EQ(list("?\"hi\";a$,b"), "PRINT \"hi\"; a$, b");
    EXPECT_EQ(list("a=1:b =2 :   c= 3"), "a = 1: b = 2: c = 3");
}

TEST_F(FrontListing, TypedInTheEditor)
{
    EXPECT_EQ(list("print 1 2"), "PRINT 1; 2");
    EXPECT_EQ(list("print 1 2 \"a\" a$ b"), "PRINT 1; 2; \"a\"; a$; b");
    EXPECT_EQ(list("? tab(2) 1"), "PRINT TAB(2); 1");
    EXPECT_EQ(list("case < 5"), "CASE IS < 5");
    EXPECT_EQ(list("Case  Is=1 , 2 TO 3"), "CASE IS = 1, 2 TO 3");
    EXPECT_EQ(list("x(1)"), "x (1)");
    EXPECT_EQ(list("x  (1)"), "x (1)");
    EXPECT_EQ(list("foo (1), 2"), "foo (1), 2");
    EXPECT_EQ(list("goto 1.5"), "GOTO 1.5");
    EXPECT_EQ(list("screen"), "SCREEN");
    EXPECT_EQ(list("return x"), "RETURN x");
    EXPECT_EQ(list("endif"), "END IF");
}

TEST_F(FrontListing, ElseOfAnIfInOneLine)
{
    EXPECT_EQ(list("if a then cls else beep"), "IF a THEN CLS  ELSE BEEP");
    EXPECT_EQ(list("if a then return else 10"), "IF a THEN RETURN ELSE 10");
    EXPECT_EQ(list("if a then end else 10"), "IF a THEN END ELSE 10");
    EXPECT_EQ(list("if(a)then print(1)else print"), "IF (a) THEN PRINT (1) ELSE PRINT");
    EXPECT_EQ(list("if a then else print"), "IF a THEN  ELSE PRINT");
    EXPECT_EQ(list("if a then rem x"), "IF a THEN REM x");
    EXPECT_EQ(list("if a then x=1 else rem y"), "IF a THEN x = 1 ELSE REM y");
    EXPECT_EQ(list("if a then x=1 'c"), "IF a THEN x = 1'c");
    EXPECT_EQ(list("if a then x=1:else 10"), "IF a THEN x = 1:  ELSE 10");
    EXPECT_EQ(list("if a then x=1  :  else 10"), "IF a THEN x = 1:  ELSE 10");
    EXPECT_EQ(list("print 1;:print"), "PRINT 1; : PRINT");
}

TEST_F(FrontListing, NamesTakeTheLastSpelling)
{
    rbf_line *first = rbf_line_parse(names, "Abc = 1", 7, 0);
    EXPECT_EQ(list("print abc$"), "PRINT abc$");
    char buf[32];
    rbf_line_list(first, names, buf, sizeof(buf));
    EXPECT_STREQ(buf, "abc = 1");
    // A line with an error does not respell its names.
    EXPECT_EQ(list("print ABC +"), "error: Expected: expression @ 12");
    rbf_line_list(first, names, buf, sizeof(buf));
    EXPECT_STREQ(buf, "abc = 1");
    rbf_line_free(first);
}

TEST_F(FrontListing, ColumnsInTheListing)
{
    rbf_line *line = rbf_line_parse(names, "  x=a+b:print x", 15, 0);
    ASSERT_EQ(line->error, RBF_MSG_NONE);
    // "  x = a + b: PRINT x"
    EXPECT_EQ(line->tokens[0].lcol, 2);
    EXPECT_EQ(line->tokens[2].lcol, 6);
    EXPECT_EQ(line->tokens[4].lcol, 10);
    EXPECT_EQ(line->tokens[6].lcol, 13);
    EXPECT_EQ(line->tokens[0].col, 2);
    EXPECT_EQ(line->tokens[6].col, 8);
    rbf_line_free(line);
}

TEST_F(FrontListing, LabelsAndIndentation)
{
    EXPECT_EQ(list("  label2:   print"), "label2:   PRINT");
    EXPECT_EQ(list(" 30 print"), "30 PRINT");
    EXPECT_EQ(list("  40  print"), "40  PRINT");
    EXPECT_EQ(list("label:print"), "label: PRINT");
    EXPECT_EQ(list("100"), "100");
    EXPECT_EQ(list("\tx=1"), "\tx = 1");
    EXPECT_EQ(list(""), "");
}