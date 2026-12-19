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
 * @file calc_tests.cpp
 * @brief Unit tests for MAXVIEW's Calculator: entering numbers, the operations, %, +\-, EC and C, the memory keys and
 *        keys typed by their names.
 */

#include <string>

#include <gtest/gtest.h>

#include "calc.h"

namespace
{

std::string Type(calc &c, const char *keys)
{
    for(const char *p = keys; *p; p++) calc_typed(&c, *p);

    char out[32];

    calc_display(&c, out, sizeof(out));
    return out;
}

std::string Keys(const char *keys)
{
    calc c;

    calc_init(&c);
    return Type(c, keys);
}

TEST(MaxviewCalc, Entering)
{
    EXPECT_EQ(Keys(""), "0");
    EXPECT_EQ(Keys("007"), "7");
    EXPECT_EQ(Keys(".5"), "0.5");
    EXPECT_EQ(Keys("1.2.3"), "1.23");
    EXPECT_EQ(Keys("1,5"), "1.5");
    EXPECT_EQ(Keys("1234567890123"), "123456789012");  // Twelve digits at most.
}

TEST(MaxviewCalc, Operations)
{
    EXPECT_EQ(Keys("2+3="), "5");
    EXPECT_EQ(Keys("2+3*4="), "20");  // As it goes, as a calculator does.
    EXPECT_EQ(Keys("10/4="), "2.5");
    EXPECT_EQ(Keys("1/3="), "0.33333333333");  // Twelve digits, the 0 one of them.
    EXPECT_EQ(Keys("5-8="), "-3");
    EXPECT_EQ(Keys("2+*3="), "6");  // The second operation replaces the first.
    EXPECT_EQ(Keys("2+3+"), "5");   // A running total.
    EXPECT_EQ(Keys("0.1+0.2="), "0.3");
}

TEST(MaxviewCalc, PercentAndSign)
{
    EXPECT_EQ(Keys("200+10%"), "220");
    EXPECT_EQ(Keys("200*10%"), "20");
    EXPECT_EQ(Keys("5\\"), "-5");
    EXPECT_EQ(Keys("5\\\\"), "5");
    EXPECT_EQ(Keys("2+3=\\"), "-5");
}

TEST(MaxviewCalc, ClearingAndErrors)
{
    EXPECT_EQ(Keys("9+8EC1="), "10");  // EC clears the last entry.
    EXPECT_EQ(Keys("9+8C"), "0");
    EXPECT_EQ(Keys("1/0="), "Error");
    EXPECT_EQ(Keys("1/0=5+"), "Error");  // Until C.
    EXPECT_EQ(Keys("1/0=C7"), "7");
    EXPECT_EQ(Keys("999999*999999="), "999998000001");
    EXPECT_EQ(Keys("9999999*9999999="), "Error");  // Too large for the window.
}

TEST(MaxviewCalc, Memory)
{
    calc c;

    calc_init(&c);
    EXPECT_FALSE(calc_memory(&c));
    EXPECT_EQ(Type(c, "6M+"), "6");
    EXPECT_TRUE(calc_memory(&c));
    EXPECT_EQ(Type(c, "4M+"), "4");
    EXPECT_EQ(Type(c, "1M-"), "1");
    EXPECT_EQ(Type(c, "C"), "0");
    EXPECT_TRUE(calc_memory(&c));  // C leaves the memory.
    EXPECT_EQ(Type(c, "MR"), "9");
    EXPECT_EQ(Type(c, "*MR="), "81");
    EXPECT_EQ(Type(c, "MC"), "81");
    EXPECT_FALSE(calc_memory(&c));

    EXPECT_FALSE(calc_typed(&c, 'x'));
}

}  // namespace