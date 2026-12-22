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
 * @file edit_colour_tests.cpp
 * @brief The editor's syntax colours: each column's class from the front end's tokens (D329).
 *
 * Each test writes a line's classes as one letter a column: n names, k keywords, t types, f functions, o operators,
 * 9 numbers, s strings, c comments, d directives, l labels, e errors.
 */

#include <gtest/gtest.h>

#include <string>

#include "edit/edit.h"

namespace
{
/** The classes of @p typed once listed, as letters, and the listing in @p listed. */
std::string classes(const std::string &typed, std::string *listed = nullptr, unsigned ctx = 0)
{
    static const char letters[] = "nktfo9scdle";
    rbf_names        *names     = rbf_names_new();
    rbf_line         *line      = rbf_line_parse(names, typed.data(), typed.size(), ctx);
    char              text[600];
    size_t            len        = 0;
    bool              typed_cols = line->error != RBF_MSG_NONE;
    if(typed_cols)
        len = (size_t)snprintf(text, sizeof(text), "%s", line->typed);
    else
        len = rbf_line_list(line, names, text, sizeof(text));
    uint8_t cls[600];
    rbe_colour_line(line, text, len, typed_cols, true, cls, len);
    std::string out;
    for(size_t i = 0; i < len; i++) out += letters[cls[i]];
    if(listed) *listed = std::string(text, len);
    rbf_line_free(line);
    rbf_names_free(names);
    return out;
}
}  // namespace

TEST(EditColour, KeywordsNamesOperatorsNumbersStrings)
{
    std::string listed;
    EXPECT_EQ(classes("print x+1,\"ab\"", &listed), "kkkkkknnoo9oossss");
    EXPECT_EQ(listed, "PRINT x + 1, \"ab\"");
}

TEST(EditColour, FunctionsAndTypes)
{
    std::string listed;
    EXPECT_EQ(classes("dim a as integer: a = len(b$)", &listed), "kkkknnkkktttttttoonnoofffonno");
    EXPECT_EQ(listed, "DIM a AS INTEGER: a = LEN(b$)");
}

TEST(EditColour, AStatementThatIsAFunctionToo)
{
    std::string listed;
    EXPECT_EQ(classes("screen 1: x = screen(1, 1)", &listed), "kkkkkkk9oonnooffffffo9oo9o");
    EXPECT_EQ(listed, "SCREEN 1: x = SCREEN(1, 1)");
}

TEST(EditColour, LabelsAndLineNumbers)
{
    std::string listed;
    EXPECT_EQ(classes("10 goto top", &listed), "lllkkkkklll");
    EXPECT_EQ(listed, "10 GOTO top");
    EXPECT_EQ(classes("top: gosub 20", &listed), "lllllkkkkkkll");
    EXPECT_EQ(listed, "top: GOSUB 20");
}

TEST(EditColour, AColonBetweenStatements)
{
    std::string listed;
    EXPECT_EQ(classes("for i=1 to 3000000:next", &listed), "kkkknnoo99kkk9999999ookkkk");
    EXPECT_EQ(listed, "FOR i = 1 TO 3000000: NEXT");
}

TEST(EditColour, OperatorWords) { EXPECT_EQ(classes("x = a and not b mod 2"), "nnoonnoooooooonnoooo9"); }

TEST(EditColour, CommentsAndMetacommands)
{
    std::string listed;
    EXPECT_EQ(classes("rem $dynamic", &listed), "ccccdddddddd");
    EXPECT_EQ(listed, "REM $DYNAMIC");
    EXPECT_EQ(classes("x = 1 ' set x", &listed), "nnoo99ccccccc");
    EXPECT_EQ(listed, "x = 1 ' set x");
}

TEST(EditColour, DataItems)
{
    std::string listed;
    EXPECT_EQ(classes("data 1, \"a\", b", &listed), "kkkkn9onsssonn");
    EXPECT_EQ(listed, "DATA 1, \"a\", b");
}

TEST(EditColour, ALineWithAnErrorIsTheErrorsColour)
{
    std::string listed;
    EXPECT_EQ(classes("print (1", &listed), "eeeeeeee");
    EXPECT_EQ(classes("x = (", &listed), "eeeee");
    EXPECT_EQ(classes("x = 1 1", &listed), "eeeeeee");
}