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
 * @file syntax_tests.cpp
 * @brief Tests of EDIT's syntax highlighting: definitions, file matching and colouring.
 */

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <editor/syntax.h>

namespace
{

const char c_definition[] = "; C\r\n"
                            "[Syntax]\r\n"
                            "Name=C\r\n"
                            "Files=*.c *.h\r\n"
                            "Escape=\\\r\n"
                            "[Comment]\r\n"
                            "Line=//\r\n"
                            "Block=/* */\r\n"
                            "[String]\r\n"
                            "Delimiters=\" '\r\n"
                            "[Line]\r\n"
                            "Preprocessor=#\r\n"
                            "[Keywords]\r\n"
                            "while if return\r\n"
                            "else\r\n"
                            "[Types]\r\n"
                            "int char\r\n";

const char batch_definition[] = "[Syntax]\n"
                                "Name=Batch\n"
                                "Files=*.bat *.btm\n"
                                "IgnoreCase=Yes\n"
                                "Numbers=No\n"
                                "[Comment]\n"
                                "LineStart=REM \n"
                                "LineStart=::\n"
                                "[Line]\n"
                                "Preprocessor=:\n"
                                "[Region]\n"
                                "Type=% %\n"
                                "[Keywords]\n"
                                "echo goto if\n";

/** The classes of a line as letters: . normal, k keyword, t type, c comment, s string, n number, p preprocessor. */
std::string colours(const ed_syntax *s, unsigned &state, const std::string &line)
{
    std::vector<uint8_t> classes(line.size() + 1);

    state = ed_syntax_line(s, state, line.data(), line.size(), classes.data());

    std::string out;

    for(size_t i = 0; i < line.size(); i++) out += ".ktcsnp"[classes[i]];

    return out;
}

}  // namespace

TEST(EditorSyntax, ParsesAndMatches)
{
    ed_syntax *c = ed_syntax_parse(c_definition, sizeof(c_definition) - 1);

    ASSERT_NE(c, nullptr);
    EXPECT_STREQ(ed_syntax_name(c), "C");
    EXPECT_TRUE(ed_syntax_matches(c, "MAIN.C", nullptr, 0));
    EXPECT_TRUE(ed_syntax_matches(c, "stdio.h", nullptr, 0));
    EXPECT_FALSE(ed_syntax_matches(c, "MAIN.CPP", nullptr, 0));
    ed_syntax_free(c);

    // No name, no definition.
    EXPECT_EQ(ed_syntax_parse("[Keywords]\nif\n", 13), nullptr);

    const char shell[] = "[Syntax]\nName=Shell\nFirstLine=#!*sh\n";
    ed_syntax *sh      = ed_syntax_parse(shell, sizeof(shell) - 1);

    ASSERT_NE(sh, nullptr);
    EXPECT_TRUE(ed_syntax_matches(sh, "script", "#!/bin/sh", 9));
    EXPECT_FALSE(ed_syntax_matches(sh, "script", "echo", 4));
    ed_syntax_free(sh);

    EXPECT_TRUE(ed_wildcard("CMakeLists.txt", "cmakelists.TXT"));
    EXPECT_TRUE(ed_wildcard("*.?", "A.C"));
}

TEST(EditorSyntax, ColoursC)
{
    ed_syntax *c     = ed_syntax_parse(c_definition, sizeof(c_definition) - 1);
    unsigned   state = 0;

    ASSERT_NE(c, nullptr);
    EXPECT_EQ(colours(c, state, "int x = 42; // hi"), "ttt.....nn..ccccc");
    EXPECT_EQ(colours(c, state, "if(s == \"a\\\"b\") return 'c';"), "kk......ssssss..kkkkkk.sss.");
    EXPECT_EQ(colours(c, state, "  #include <stdio.h>"), "..pppppppppppppppppp");

    // A block comment over lines carries its state.
    EXPECT_EQ(colours(c, state, "x /* start"), "..cccccccc");
    EXPECT_NE(state, 0u);
    EXPECT_EQ(colours(c, state, "middle"), "cccccc");
    EXPECT_EQ(colours(c, state, "end */ else"), "cccccc.kkkk");
    EXPECT_EQ(state, 0u);

    // Keywords are whole words; numbers do not start inside words.
    EXPECT_EQ(colours(c, state, "iffy x1 0x1F"), "........nnnn");
    ed_syntax_free(c);
}

TEST(EditorSyntax, ColoursBatch)
{
    ed_syntax *b     = ed_syntax_parse(batch_definition, sizeof(batch_definition) - 1);
    unsigned   state = 0;

    ASSERT_NE(b, nullptr);
    EXPECT_EQ(colours(b, state, "@ECHO %PATH% 12"), ".kkkk.tttttt...");
    EXPECT_EQ(colours(b, state, "rem a comment"), "ccccccccccccc");
    EXPECT_EQ(colours(b, state, "REM"), "ccc");
    EXPECT_EQ(colours(b, state, "REMARK"), "......");
    EXPECT_EQ(colours(b, state, ":LOOP"), "ppppp");
    EXPECT_EQ(colours(b, state, ":: note"), "ccccccc");
    EXPECT_EQ(colours(b, state, "goto loop"), "kkkk.....");
    ed_syntax_free(b);
}