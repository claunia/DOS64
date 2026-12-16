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
 * @file alias_tests.cpp
 * @brief Unit tests for lib/shell's alias parameters.
 */

#include <string>

#include <gtest/gtest.h>

#include <shell/alias.h>

namespace
{

std::string alias(const char *value, const char *arguments, const char *name = "AL")
{
    char out[256];

    if(shell_alias_arguments(name, value, arguments, out, sizeof(out)) != SHELL_OK) return "<error>";

    return out;
}

}  // namespace

TEST(ShellAlias, ArgumentsFollowAValueWithoutParameters)
{
    EXPECT_EQ(alias("dir /w", "*.txt /p"), "dir /w *.txt /p");
    EXPECT_EQ(alias("dir /w", ""), "dir /w");
    EXPECT_EQ(alias("*dir /2/p", "  c:\\  "), "*dir /2/p c:\\");
}

TEST(ShellAlias, Parameters)
{
    EXPECT_EQ(alias("copy %1 %2.bak", "a.txt b"), "copy a.txt b.bak");
    EXPECT_EQ(alias("echo %2 %1", "one two three"), "echo two one");
    EXPECT_EQ(alias("echo [%3]", "one"), "echo []");
    EXPECT_EQ(alias("echo %0", "x"), "echo AL");
    EXPECT_EQ(alias("echo %&", "a  b \"c d\""), "echo a  b \"c d\"");
    EXPECT_EQ(alias("echo %2&", "a b c"), "echo b c");
    EXPECT_EQ(alias("echo %4&", "a b c"), "echo ");
    EXPECT_EQ(alias("echo %1", "\"two words\" next"), "echo \"two words\"");
}

TEST(ShellAlias, OtherPercentsStay)
{
    EXPECT_EQ(alias("echo %%path %path%", "x"), "echo %%path %path% x");
    EXPECT_EQ(alias("echo 100%% %1", "x"), "echo 100%% x");
}

TEST(ShellAlias, TooLong)
{
    char out[8];

    EXPECT_EQ(shell_alias_arguments("AL", "echo %1", "long argument", out, sizeof(out)), SHELL_TOO_COMPLEX);
}