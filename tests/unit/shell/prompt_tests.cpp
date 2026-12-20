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
 * @file prompt_tests.cpp
 * @brief Tests of the prompt's $ codes.
 */

extern "C"
{
#include <shell/prompt.h>
}

#include <gtest/gtest.h>
#include <cstring>
#include <string>

namespace
{
bool other(void *, int drive, char *out, size_t size)
{
    snprintf(out, size, "%c:\\GAMES", 'A' + drive);
    return true;
}

std::string shown(const char *prompt)
{
    shell_prompt_values v = {};
    char                out[200];

    v.drive        = 2;
    v.directory    = "C:\\DOS64\\APPS\\EDIT";
    v.short_date   = "12-20-26";
    v.year         = 2026;
    v.month        = 12;
    v.day          = 20;
    v.weekday      = 0;
    v.hour         = 17;
    v.minute       = 5;
    v.second       = 9;
    v.exit_code    = 3;
    v.user         = "ANA";
    v.version      = 0x0700;
    v.level        = 1;
    v.stack_depth  = 2;
    v.directory_of = other;
    shell_prompt_format(prompt, &v, out, sizeof(out));
    return out;
}
}  // namespace

TEST(ShellPrompt, ReplacesEveryCode)
{
    EXPECT_EQ(shown("$P$G"), "C:\\DOS64\\APPS\\EDIT>");
    EXPECT_EQ(shown("$p$g"), "c:\\dos64\\apps\\edit>");
    EXPECT_EQ(shown("$N$Q$L$B$C$F$S$$"), "C=<|() $");
    EXPECT_EQ(shown("$d|$D|$J"), "Sun 12-20-26|Sun  Dec 20, 2026|2026-12-20");
    EXPECT_EQ(shown("$t $T $m $M"), "17:05:09  5:05:09p 17:05 5:05p");
    EXPECT_EQ(shown("$R $U $V $Z $+"), "3 ANA 7.00 1 ++");
    EXPECT_EQ(shown("$W"), "C:\\DOS64\\...\\EDIT");
    EXPECT_EQ(shown("$XD:|$xd:"), "D:\\GAMES|d:\\games");
    EXPECT_EQ(shown("a$_b$Ec$Hd$I"), "a\nb\x1B"
                                     "c\b \bd");
    EXPECT_EQ(shown("$K$"), "$K$");
}

TEST(ShellPrompt, CutsToTheBuffer)
{
    shell_prompt_values v = {};
    char                out[4];

    v.directory = "C:\\DOS64";
    EXPECT_EQ(shell_prompt_format("$P$G", &v, out, sizeof(out)), 3u);
    EXPECT_STREQ(out, "C:\\");
}