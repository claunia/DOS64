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

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "syntax.h"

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

/**
 * The classes of a line as letters: . normal, k keyword, t type, c comment, s string, n number, p preprocessor, f
 * function, o operator, l label, w a name.
 */
std::string colours(const ed_syntax *s, unsigned &state, const std::string &line)
{
    std::vector<uint8_t> classes(line.size() + 1);

    state = ed_syntax_line(s, state, line.data(), line.size(), classes.data());

    std::string out;

    for(size_t i = 0; i < line.size(); i++) out += ".ktcsnpfolw"[classes[i]];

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
    EXPECT_EQ(colours(c, state, "int x = 42; // hi"), "ttt.w...nn..ccccc");
    EXPECT_EQ(colours(c, state, "if(s == \"a\\\"b\") return 'c';"), "kk.w....ssssss..kkkkkk.sss.");
    EXPECT_EQ(colours(c, state, "  #include <stdio.h>"), "..pppppppppppppppppp");

    // A block comment over lines carries its state.
    EXPECT_EQ(colours(c, state, "x /* start"), "w.cccccccc");
    EXPECT_NE(state, 0u);
    EXPECT_EQ(colours(c, state, "middle"), "cccccc");
    EXPECT_EQ(colours(c, state, "end */ else"), "cccccc.kkkk");
    EXPECT_EQ(state, 0u);

    // Keywords are whole words; numbers do not start inside words.
    EXPECT_EQ(colours(c, state, "iffy x1 0x1F"), "wwww.ww.nnnn");
    ed_syntax_free(c);
}

TEST(EditorSyntax, ColoursBatch)
{
    ed_syntax *b     = ed_syntax_parse(batch_definition, sizeof(batch_definition) - 1);
    unsigned   state = 0;

    ASSERT_NE(b, nullptr);
    EXPECT_EQ(colours(b, state, "@ECHO %PATH% 12"), ".kkkk.tttttt.ww");
    EXPECT_EQ(colours(b, state, "rem a comment"), "ccccccccccccc");
    EXPECT_EQ(colours(b, state, "REM"), "ccc");
    EXPECT_EQ(colours(b, state, "REMARK"), "wwwwww");
    EXPECT_EQ(colours(b, state, ":LOOP"), "ppppp");
    EXPECT_EQ(colours(b, state, ":: note"), "ccccccc");
    EXPECT_EQ(colours(b, state, "goto loop"), "kkkk.wwww");
    ed_syntax_free(b);
}

namespace
{

const char basic_like[] = "[Syntax]\n"
                          "Name=Test\n"
                          "IgnoreCase=Yes\n"
                          "WordCharacters=_.\n"
                          "Suffixes=$%\n"
                          "NumberPrefixes=&\n"
                          "[Comment]\n"
                          "Line='\n"
                          "Line=REM \n"
                          "Directive=$\n"
                          "[Label]\n"
                          "Suffix=:\n"
                          "LineNumbers=Yes\n"
                          "After=GOTO GOSUB\n"
                          "NumberAfter=THEN\n"
                          "[Keywords]\n"
                          "print if then on screen goto gosub\n"
                          "[Types]\n"
                          "integer\n"
                          "[Functions]\n"
                          "chr$ screen\n"
                          "[Operators]\n"
                          "MOD and\n"
                          "+ < <= <> =\n";

std::string read_file(const std::filesystem::path &path)
{
    std::ifstream     in(path, std::ios::binary);
    std::stringstream text;

    text << in.rdbuf();
    return text.str();
}

std::string colours(const ed_syntax *s, const std::string &line)
{
    unsigned state = 0;

    return colours(s, state, line);
}

}  // namespace

TEST(EditorSyntax, FunctionsAndOperators)
{
    ed_syntax *b = ed_syntax_parse(basic_like, sizeof(basic_like) - 1);

    ASSERT_NE(b, nullptr);
    EXPECT_EQ(colours(b, "x$ = CHR$(65) + y%"), "ww.o.ffff.nn..o.ww");
    EXPECT_EQ(colours(b, "a = b MOD 3 AND c <= d"), "w.o.w.ooo.n.ooo.w.oo.w");
    EXPECT_EQ(colours(b, "IF a<>b THEN"), "kk.woow.kkkk");
    EXPECT_EQ(colours(b, "DIM i AS INTEGER"), "www.w.ww.ttttttt");

    // A word both a keyword and a function: a function before its arguments.
    EXPECT_EQ(colours(b, "SCREEN 12"), "kkkkkk.nn");
    EXPECT_EQ(colours(b, "x = SCREEN (1, 1)"), "w.o.ffffff..n..n.");
    ed_syntax_free(b);
}

TEST(EditorSyntax, Labels)
{
    ed_syntax *b = ed_syntax_parse(basic_like, sizeof(basic_like) - 1);

    ASSERT_NE(b, nullptr);
    EXPECT_EQ(colours(b, "start: PRINT"), "llllll.kkkkk");
    EXPECT_EQ(colours(b, "PRINT: PRINT"), "kkkkk..kkkkk");
    EXPECT_EQ(colours(b, "  10 PRINT 20"), "..ll.kkkkk.nn");
    EXPECT_EQ(colours(b, "GOTO done"), "kkkk.llll");
    EXPECT_EQ(colours(b, "ON i GOSUB a, b.c, 30"), "kk.w.kkkkk.l..lll..ll");
    EXPECT_EQ(colours(b, "IF x THEN 100"), "kk.w.kkkk.lll");
    EXPECT_EQ(colours(b, "IF x THEN y = 1"), "kk.w.kkkk.w.o.n");
    EXPECT_EQ(colours(b, "GOTO a b"), "kkkk.l.w");

    // A suffix twice is no label's (C++'s std::cout).
    const char cpp[] = "[Syntax]\nName=C++\n[Label]\nSuffix=:\n";
    ed_syntax *c     = ed_syntax_parse(cpp, sizeof(cpp) - 1);

    ASSERT_NE(c, nullptr);
    EXPECT_EQ(colours(c, "std::cout"), "www..wwww");
    EXPECT_EQ(colours(c, "out: x"), "llll.w");
    ed_syntax_free(c);
    ed_syntax_free(b);
}

TEST(EditorSyntax, NumbersAndDirectives)
{
    ed_syntax *b = ed_syntax_parse(basic_like, sizeof(basic_like) - 1);

    ASSERT_NE(b, nullptr);
    EXPECT_EQ(colours(b, "x = &H1F + &O17 + 1.5E+3 + .5 + 7%"), "w.o.nnnn.o.nnnn.o.nnnnnn.o.nn.o.nn");
    EXPECT_EQ(colours(b, "x = 1E+ & y"), "w.o.nno...w");
    EXPECT_EQ(colours(b, "REM $STATIC"), "ccccppppppp");
    EXPECT_EQ(colours(b, "' $DYNAMIC arrays"), "ccppppppppccccccc");
    EXPECT_EQ(colours(b, "x = 1 ' $ in comment"), "w.o.n.cccccccccccccc");
    EXPECT_EQ(colours(b, "x = 1: REM note $X"), "w.o.n..ccccccccccc");
    EXPECT_EQ(colours(b, "REMARK = 1"), "wwwwww.o.n");
    ed_syntax_free(b);
}

// Every definition EDIT comes with is read, the old classes in them as before.
TEST(EditorSyntax, ShippedDefinitions)
{
    unsigned count = 0;

    for(const auto &entry : std::filesystem::directory_iterator(DOS64_EDIT_SYNTAX))
    {
        std::string text = read_file(entry.path());
        ed_syntax  *s    = ed_syntax_parse(text.data(), text.size());

        EXPECT_NE(s, nullptr) << entry.path();
        ed_syntax_free(s);
        count++;
    }

    EXPECT_GE(count, 15u);
}

// BASIC.SYN colours QBasic's lines as RBASIC's editor does, but for errors.
TEST(EditorSyntax, BasicAsRbasic)
{
    std::string text = read_file(std::filesystem::path(DOS64_EDIT_SYNTAX) / "BASIC.SYN");
    ed_syntax  *b    = ed_syntax_parse(text.data(), text.size());

    ASSERT_NE(b, nullptr);
    EXPECT_TRUE(ed_syntax_matches(b, "NIBBLES.BAS", nullptr, 0));
    EXPECT_EQ(colours(b, "DECLARE SUB Center (row%, text$)"), "kkkkkkk.kkk.wwwwww..wwww..wwwww.");
    EXPECT_EQ(colours(b, "DIM SHARED arena(1 TO 50) AS INTEGER"), "kkk.kkkkkk.wwwww.n.kk.nn..kk.ttttttt");
    EXPECT_EQ(colours(b, "IF INSTR(a$, \"x\") > 0 THEN PRINT LEFT$(a$, 2)"),
              "kk.fffff.ww..sss..o.n.kkkk.kkkkk.fffff.ww..n.");
    EXPECT_EQ(colours(b, "k = (k MOD 4) + 1: a$ = INKEY$"), "w.o..w.ooo.n..o.n..ww.o.ffffff");
    EXPECT_EQ(colours(b, "PLAY \"T160\": t! = TIMER"), "kkkk.ssssss..ww.o.fffff");
    EXPECT_EQ(colours(b, "MID$(a$, 1, 1) = \"q\""), "ffff.ww..n..n..o.sss");
    EXPECT_EQ(colours(b, "ON ERROR GOTO Handler"), "kk.kkkkk.kkkk.lllllll");
    EXPECT_EQ(colours(b, "Handler:"), "llllllll");
    EXPECT_EQ(colours(b, "100 IF x& < &HFFFF& THEN 200 ELSE 300"), "lll.kk.ww.o.nnnnnnn.kkkk.lll.kkkk.lll");
    EXPECT_EQ(colours(b, "REM $DYNAMIC"), "ccccpppppppp");
    EXPECT_EQ(colours(b, "x# = 1.5D-3 ' rate"), "ww.o.nnnnnn.cccccc");
    EXPECT_EQ(colours(b, "SCREEN 13: c = POINT(1, 2)"), "kkkkkk.nn..w.o.fffff.n..n.");
    EXPECT_EQ(colours(b, "x = a EQV b IMP NOT c XOR d"), "w.o.w.ooo.w.ooo.ooo.w.ooo.w");
    ed_syntax_free(b);
}

// The other definitions' labels and functions.
TEST(EditorSyntax, ShippedLabelsAndFunctions)
{
    auto parse = [](const char *name)
    {
        std::string text = read_file(std::filesystem::path(DOS64_EDIT_SYNTAX) / name);

        return ed_syntax_parse(text.data(), text.size());
    };
    ed_syntax *batch = parse("BATCH.SYN"), *nasm = parse("NASM.SYN"), *rexx = parse("REXX.SYN");

    ASSERT_NE(batch, nullptr);
    ASSERT_NE(nasm, nullptr);
    ASSERT_NE(rexx, nullptr);
    EXPECT_EQ(colours(batch, ":again"), "llllll");
    EXPECT_EQ(colours(batch, "GOTO again"), "kkkk.lllll");
    EXPECT_EQ(colours(nasm, ".next: mov eax, 1"), "llllll.kkk.ttt..n");
    EXPECT_EQ(colours(rexx, "main: say length(x)"), "lllll.kkk.ffffff.w.");
    ed_syntax_free(batch);
    ed_syntax_free(nasm);
    ed_syntax_free(rexx);
}

// SRS.SYN colours Sapphire's resource scripts as srsc reads them (D455).
TEST(EditorSyntax, SrsResourceScripts)
{
    std::string text = read_file(std::filesystem::path(DOS64_EDIT_SYNTAX) / "SRS.SYN");
    ed_syntax  *s    = ed_syntax_parse(text.data(), text.size());

    ASSERT_NE(s, nullptr);
    EXPECT_STREQ(ed_syntax_name(s), "SRS");
    EXPECT_TRUE(ed_syntax_matches(s, "MAXVIEW.SRS", nullptr, 0));
    EXPECT_TRUE(ed_syntax_matches(s, "cpanel.srs", nullptr, 0));
    EXPECT_FALSE(ed_syntax_matches(s, "README.TXT", nullptr, 0));

    EXPECT_EQ(colours(s, "DIALOG 100"), "kkkkkk.nnn");
    EXPECT_EQ(colours(s, "MENU 1"), "kkkk.n");
    EXPECT_EQ(colours(s, "STRINGTABLE 1"), "kkkkkkkkkkk.n");
    EXPECT_EQ(colours(s, "BEGIN"), "kkkkk");
    EXPECT_EQ(colours(s, "END"), "kkk");
    EXPECT_EQ(colours(s, "LANGUAGE 0x0409"), "kkkkkkkk.nnnnnn");
    EXPECT_EQ(colours(s, "    SEPARATOR"), "....kkkkkkkkk");
    EXPECT_EQ(colours(s, "    BOX 0,0,363,183,\"Title\""), "....ttt.n.n.nnn.nnn.sssssss");
    EXPECT_EQ(colours(s, "    TEXT 5,5,100,20,\"Name\",301"), "....tttt.n.n.nnn.nn.ssssss.nnn");
    EXPECT_EQ(colours(s, "FIELD 10,10,100,20,50,\"label\",SELECTABLE|EDITABLE"),
              "ttttt.nn.nn.nnn.nn.nn.sssssss.kkkkkkkkkk.kkkkkkkk");
    EXPECT_EQ(colours(s, "    \"New &Window\",32 ; CMD_NEWWINDOW"), "....sssssssssssss.nn.ccccccccccccccc");
    EXPECT_EQ(colours(s, "3 \"No help.\" ; CP_STR_NO_HELP"), "n.ssssssssss.cccccccccccccccc");
    EXPECT_EQ(colours(s, "ICON 1 \"../icons/theme.svg\""), "kkkk.n.ssssssssssssssssssss");
    EXPECT_EQ(colours(s, "DATA 1 \"file.bin\""), "kkkk.n.ssssssssss");
    EXPECT_EQ(colours(s, "\"&File\""), "sssssss");
    EXPECT_EQ(colours(s, "\"a\\\"b\""), "ssssss");
    EXPECT_EQ(colours(s, "; a comment"), "ccccccccccc");
    // srsc reads its keywords in upper case only, so a lower-case word is a name, not a keyword.
    EXPECT_EQ(colours(s, "dialog 100"), "wwwwww.nnn");
    ed_syntax_free(s);
}