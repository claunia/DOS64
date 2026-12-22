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
 * @file runtime_errors.cpp
 * @brief Tests of QBasic's run-time error messages, read from QBasic 1.1's screen after `ERROR n` for n from 0 to 255.
 */

#include <gtest/gtest.h>

#include <map>
#include <string>

extern "C"
{
#include "common/errors.h"
}

TEST(RbasicErrors, EveryNumberHasQBasicsMessage)
{
    const std::map<int, std::string> measured = {
        { 1,              "NEXT without FOR"},
        { 2,                  "Syntax error"},
        { 3,          "RETURN without GOSUB"},
        { 4,                   "Out of DATA"},
        { 5,         "Illegal function call"},
        { 6,                      "Overflow"},
        { 7,                 "Out of memory"},
        { 8,             "Label not defined"},
        { 9,        "Subscript out of range"},
        {10,          "Duplicate definition"},
        {11,              "Division by zero"},
        {12,        "Illegal in direct mode"},
        {13,                 "Type mismatch"},
        {14,           "Out of string space"},
        {16,    "String formula too complex"},
        {17,               "Cannot continue"},
        {18,          "Function not defined"},
        {19,                     "No RESUME"},
        {20,          "RESUME without error"},
        {24,                "Device timeout"},
        {25,                  "Device fault"},
        {26,              "FOR without NEXT"},
        {27,                  "Out of paper"},
        {29,            "WHILE without WEND"},
        {30,            "WEND without WHILE"},
        {33,               "Duplicate label"},
        {35,        "Subprogram not defined"},
        {37,       "Argument-count mismatch"},
        {38,             "Array not defined"},
        {39,            "CASE ELSE expected"},
        {40,             "Variable required"},
        {50,                "FIELD overflow"},
        {51,                "Internal error"},
        {52,       "Bad file name or number"},
        {53,                "File not found"},
        {54,                 "Bad file mode"},
        {55,             "File already open"},
        {56,        "FIELD statement active"},
        {57,              "Device I/O error"},
        {58,           "File already exists"},
        {59,             "Bad record length"},
        {61,                     "Disk full"},
        {62,        "Input past end of file"},
        {63,             "Bad record number"},
        {64,                 "Bad file name"},
        {67,                "Too many files"},
        {68,            "Device unavailable"},
        {69, "Communication-buffer overflow"},
        {70,             "Permission denied"},
        {71,                "Disk not ready"},
        {72,              "Disk-media error"},
        {73,  "Advanced feature unavailable"},
        {74,           "Rename across disks"},
        {75,        "Path/File access error"},
        {76,                "Path not found"},
    };
    for(int n = 1; n <= 255; n++)
    {
        auto it = measured.find(n);
        EXPECT_STREQ(rb_error_message(n), it == measured.end() ? "Unprintable error" : it->second.c_str()) << n;
    }
    EXPECT_STREQ(rb_error_message(0), "Unprintable error");
    EXPECT_STREQ(rb_error_message(300), "Unprintable error");
}

TEST(RbasicErrors, ErrorOutsideItsRangeIsIllegalFunctionCall)
{
    // ERROR 0, ERROR 256, ERROR -1 and ERROR 32767 all showed Illegal function call.
    EXPECT_EQ(rb_error_raised(0), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(rb_error_raised(256), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(rb_error_raised(-1), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(rb_error_raised(32767), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(rb_error_raised(1), 1);
    EXPECT_EQ(rb_error_raised(100), 100);
    EXPECT_EQ(rb_error_raised(255), 255);
}