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
 * @file parse_tests.cpp
 * @brief Unit tests for lib/shell's command line parser.
 *
 * Trees are written back as text: commands in [ ], sequences as ; and pipes, conditions and groups as typed.
 */

#include <cstring>
#include <string>

#include <gtest/gtest.h>

#include <shell/parse.h>

namespace
{

std::string show(const shell_node *n)
{
    if(!n) return "-";

    switch(n->kind)
    {
        case SHELL_COMMAND:
            return "[" + std::string(n->text, n->length) + "]";
        case SHELL_SEQUENCE:
            return "(" + show(n->left) + " ; " + show(n->right) + ")";
        case SHELL_AND:
            return "(" + show(n->left) + " && " + show(n->right) + ")";
        case SHELL_OR:
            return "(" + show(n->left) + " || " + show(n->right) + ")";
        case SHELL_PIPE:
            return "(" + show(n->left) + (n->pipe_errors ? " |& " : " | ") + show(n->right) + ")";
        case SHELL_GROUP:
            return "{" + show(n->body) + "}" + (n->length ? "<" + std::string(n->text, n->length) + ">" : "");
    }

    return "?";
}

/** The tree of a line as text, or the status's name when it fails. */
std::string parse(const std::string &line, char separator = '^', bool no_quotes = false)
{
    shell_syntax syntax;
    shell_node   nodes[64];
    shell_node  *root;

    shell_syntax_default(&syntax);
    syntax.separator = separator;
    syntax.no_quotes = no_quotes;

    switch(shell_parse(line.data(), line.size(), &syntax, nodes, 64, &root))
    {
        case SHELL_OK:
            return show(root);
        case SHELL_UNBALANCED:
            return "unbalanced";
        case SHELL_EMPTY:
            return "empty";
        case SHELL_TOO_COMPLEX:
            return "too complex";
    }

    return "?";
}

}  // namespace

TEST(ShellParse, SingleCommands)
{
    EXPECT_EQ(parse("dir /w"), "[dir /w]");
    EXPECT_EQ(parse("   echo  hello  "), "[echo  hello]");
    EXPECT_EQ(parse(""), "-");
    EXPECT_EQ(parse("   "), "-");
}

TEST(ShellParse, Separators)
{
    EXPECT_EQ(parse("cd \\ ^ dir"), "([cd \\] ; [dir])");
    EXPECT_EQ(parse("a ^ b ^ c"), "(([a] ; [b]) ; [c])");
    EXPECT_EQ(parse("a ^ ^ b ^"), "([a] ; [b])");
    EXPECT_EQ(parse("a & b", '&'), "([a] ; [b])");
}

TEST(ShellParse, ConditionsAndPipesBindTighterThanSeparators)
{
    EXPECT_EQ(parse("a && b || c ^ d"), "((([a] && [b]) || [c]) ; [d])");
    EXPECT_EQ(parse("dir | sort && echo done"), "(([dir] | [sort]) && [echo done])");
    EXPECT_EQ(parse("dir |& more"), "([dir] |& [more])");
    EXPECT_EQ(parse("a | b | c"), "(([a] | [b]) | [c])");
}

TEST(ShellParse, QuotesEscapesAndParenthesesProtect)
{
    EXPECT_EQ(parse("echo \"a ^ b | c\" ^ x"), "([echo \"a ^ b | c\"] ; [x])");
    EXPECT_EQ(parse("echo `a ^ b` ^ x"), "([echo `a ^ b`] ; [x])");
    EXPECT_EQ(parse("echo a\x18^b"), "[echo a\x18^b]");
    EXPECT_EQ(parse("if exist x (echo a ^ echo b) ^ dir"), "([if exist x (echo a ^ echo b)] ; [dir])");
}

TEST(ShellParse, QuotesProtectNothingWhenTurnedOff)
{
    EXPECT_EQ(parse("echo \"a ^ b\"", '^', true), "([echo \"a] ; [b\"])");
    EXPECT_EQ(parse("echo `a | b`", '^', true), "([echo `a] | [b`])");
}

TEST(ShellParse, RedirectionIsCommandText)
{
    EXPECT_EQ(parse("dir >& all.txt ^ type <in.txt >>out.txt"), "([dir >& all.txt] ; [type <in.txt >>out.txt])");
    EXPECT_EQ(parse("dir >&> nul"), "[dir >&> nul]");
}

TEST(ShellParse, Groups)
{
    EXPECT_EQ(parse("(echo a ^ echo b) > out.txt"), "{([echo a] ; [echo b])}<> out.txt>");
    EXPECT_EQ(parse("(a && (b || c)) ^ d"), "({([a] && {([b] || [c])})} ; [d])");
    EXPECT_EQ(parse("(dir) | sort"), "({[dir]} | [sort])");
}

TEST(ShellParse, ParenthesesOutsideGroupsAreText)
{
    EXPECT_EQ(parse("echo a)"), "[echo a)]");
    EXPECT_EQ(parse("rem (dates, times ^ more"), "([rem (dates, times] ; [more])");
    EXPECT_EQ(parse("rem the version) and the rest"), "[rem the version) and the rest]");
    EXPECT_EQ(parse("(echo a) ^ echo b)"), "({[echo a]} ; [echo b)])");
}

TEST(ShellParse, Errors)
{
    EXPECT_EQ(parse("echo \"open"), "unbalanced");
    EXPECT_EQ(parse("(echo a"), "unbalanced");
    EXPECT_EQ(parse("()"), "empty");
    EXPECT_EQ(parse("&& b"), "empty");
    EXPECT_EQ(parse("a |"), "empty");
}

TEST(ShellParse, RunsOutOfRoomCleanly)
{
    shell_syntax syntax;
    shell_node   nodes[2];
    shell_node  *root;
    std::string  line = "a ^ b ^ c";

    shell_syntax_default(&syntax);
    EXPECT_EQ(shell_parse(line.data(), line.size(), &syntax, nodes, 2, &root), SHELL_TOO_COMPLEX);
    EXPECT_EQ(root, nullptr);
}