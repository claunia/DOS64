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
 * @file macros_tests.cpp
 * @brief Tests of DOSKEY's macros as COMMAND.COM's aliases (apps/command/macros.c): the $ codes turned into the
 *        shell's forms and back.
 */

extern "C"
{
#include "macros.h"
}

#include <gtest/gtest.h>
#include <string>

namespace
{

std::string ToAlias(const char *text, char separator = '^')
{
    char out[256];

    EXPECT_TRUE(macro_to_alias(text, separator, out, sizeof(out)));
    return out;
}

std::string FromAlias(const char *text, char separator = '^')
{
    char out[256];

    EXPECT_TRUE(macro_from_alias(text, separator, out, sizeof(out)));
    return out;
}

}  // namespace

TEST(Macros, ToAlias)
{
    EXPECT_EQ(ToAlias("DIR /W $*"), "DIR /W %$");
    EXPECT_EQ(ToAlias("COPY $1 $2"), "COPY %1 %2");
    EXPECT_EQ(ToAlias("CD ..$tDIR"), "CD ..^DIR");
    EXPECT_EQ(ToAlias("CD ..$TDIR", '\x14'), "CD ..\x14"
                                             "DIR");
    EXPECT_EQ(ToAlias("TYPE $1 $B MORE $G OUT $L IN"), "TYPE %1 | MORE > OUT < IN");
    EXPECT_EQ(ToAlias("ECHO $$5 $X $"), "ECHO $5 $X $");
    EXPECT_EQ(ToAlias(""), "");
}

TEST(Macros, FromAlias)
{
    EXPECT_EQ(FromAlias("DIR /W %$"), "DIR /W $*");
    EXPECT_EQ(FromAlias("CD ..^DIR"), "CD ..$TDIR");
    EXPECT_EQ(FromAlias("TYPE %1 | MORE > OUT"), "TYPE $1 $B MORE $G OUT");
    EXPECT_EQ(FromAlias("ECHO $5 %PATH%"), "ECHO $$5 %PATH%");

    // What DOSKEY makes, it shows as it was given.
    const char *macros[] = {"COPY $1 $2$TDIR $2", "ECHO $$ $G$G LOG", "FOR %F IN ($*) DO ECHO %F"};

    for(const char *m : macros) EXPECT_EQ(FromAlias(ToAlias(m).c_str()), m) << m;
}

TEST(Macros, TooLong)
{
    char out[4];

    EXPECT_FALSE(macro_to_alias("DIR $*", '^', out, sizeof(out)));
    EXPECT_FALSE(macro_from_alias("DIR %$", '^', out, sizeof(out)));
}