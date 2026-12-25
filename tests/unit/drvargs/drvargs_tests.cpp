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
 * @file drvargs_tests.cpp
 * @brief Tests of lib/drvargs: the switches a driver takes, and every other word refused.
 */

#include <gtest/gtest.h>

#include <drvargs/drvargs.h>

namespace
{
struct Switches
{
    bool quiet = false, nomsi = false;

    // /Q, /NOMSI, and /X, accepted and set nowhere.
    bool Read(const char *arguments)
    {
        const drvargs_switch table[] = {
            {    "Q",  &quiet},
            {"NOMSI",  &nomsi},
            {    "X", nullptr},
            {nullptr, nullptr}
        };

        return drvargs_switches(arguments, table);
    }
};
}  // namespace

TEST(DrvArgs, NothingIsAccepted)
{
    Switches s;

    EXPECT_TRUE(s.Read(nullptr));
    EXPECT_TRUE(s.Read(""));
    EXPECT_TRUE(s.Read("  \t "));
    EXPECT_FALSE(s.quiet);
    EXPECT_FALSE(s.nomsi);
}

TEST(DrvArgs, SwitchesInAnyCaseAndWithEitherSign)
{
    Switches s;

    EXPECT_TRUE(s.Read("/q -NoMsi"));
    EXPECT_TRUE(s.quiet);
    EXPECT_TRUE(s.nomsi);

    Switches t;

    EXPECT_TRUE(t.Read("/NOMSI/Q /x"));
    EXPECT_TRUE(t.quiet);
    EXPECT_TRUE(t.nomsi);
}

TEST(DrvArgs, UnknownSwitchesAreRefused)
{
    Switches s;

    EXPECT_FALSE(s.Read("/FAST"));
    EXPECT_FALSE(s.Read("/Q /FAST"));
    EXPECT_FALSE(s.Read("/QUIET"));
    EXPECT_FALSE(s.Read("/NOMS"));
    EXPECT_FALSE(s.Read("/Q:1"));
    EXPECT_FALSE(s.Read("/"));
    EXPECT_FALSE(s.Read("//Q"));
}

TEST(DrvArgs, WordsThatAreNoSwitchesAreRefused)
{
    Switches s;

    EXPECT_FALSE(s.Read("Q"));
    EXPECT_FALSE(s.Read("/Q extra"));
    EXPECT_FALSE(s.Read("123"));
}

TEST(DrvArgs, NoSwitchesTakesNothing)
{
    EXPECT_TRUE(drvargs_switches("", nullptr));
    EXPECT_FALSE(drvargs_switches("/Q", nullptr));
}

TEST(DrvArgs, WordEnds)
{
    EXPECT_TRUE(drvargs_word_end('\0'));
    EXPECT_TRUE(drvargs_word_end(' '));
    EXPECT_TRUE(drvargs_word_end('\t'));
    EXPECT_TRUE(drvargs_word_end('/'));
    EXPECT_FALSE(drvargs_word_end('x'));
    EXPECT_FALSE(drvargs_word_end(':'));
}