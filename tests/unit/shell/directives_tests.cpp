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
 * @file directives_tests.cpp
 * @brief Tests of COMMAND.INI's table of directives.
 */

extern "C"
{
#include <shell/directives.h>
}

#include <gtest/gtest.h>
#include <cstring>

TEST(ShellDirectives, AreSortedAndFoundInAnyCase)
{
    for(size_t i = 1; i < shell_directive_count; i++)
        EXPECT_LT(strcasecmp(shell_directives[i - 1].name, shell_directives[i].name), 0) << shell_directives[i].name;

    ASSERT_NE(shell_directive_find("historY"), nullptr);
    EXPECT_STREQ(shell_directive_find("historY")->name, "History");
    EXPECT_EQ(shell_directive_find("Swapping")->kind, SHELL_DIRECTIVE_IGNORED);
    EXPECT_STREQ(shell_directive_find("4startpath")->name, "4StartPath");
    EXPECT_EQ(shell_directive_find("Nonsense"), nullptr);
}

TEST(ShellDirectives, ParseWhatEachTakes)
{
    shell_directive_value v;

    EXPECT_TRUE(shell_directive_parse(shell_directive_find("BatchEcho"), "off", &v));
    EXPECT_FALSE(v.yes);
    EXPECT_FALSE(shell_directive_parse(shell_directive_find("BatchEcho"), "maybe", &v));
    EXPECT_TRUE(shell_directive_parse(shell_directive_find("History"), "4096", &v));
    EXPECT_EQ(v.number, 4096);
    EXPECT_FALSE(shell_directive_parse(shell_directive_find("History"), "100", &v));
    EXPECT_TRUE(shell_directive_parse(shell_directive_find("EscapeChar"), "24", &v));
    EXPECT_EQ(v.c, 24);
    EXPECT_FALSE(shell_directive_parse(shell_directive_find("CommandSep"), "|", &v));
    EXPECT_TRUE(shell_directive_parse(shell_directive_find("DecimalChar"), "auto", &v));
    EXPECT_EQ(v.c, 0);
    EXPECT_TRUE(shell_directive_parse(shell_directive_find("EditMode"), "initinsert", &v));
    EXPECT_EQ(v.choice, 3u);
    EXPECT_FALSE(shell_directive_parse(shell_directive_find("HistDups"), "Both", &v));
}

TEST(ShellDirectives, EveryDefaultIsAValue)
{
    shell_directive_value v;

    for(size_t i = 0; i < shell_directive_count; i++)
        if(shell_directives[i].default_value)
            EXPECT_TRUE(shell_directive_parse(&shell_directives[i], shell_directives[i].default_value, &v))
                << shell_directives[i].name;
}