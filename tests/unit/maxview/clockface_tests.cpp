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
 * @file clockface_tests.cpp
 * @brief Unit tests for MAXVIEW's Clock: its 12-hour dial and date lines, Up and Down, typed digits, and impossible
 *        dates and times refused.
 */

#include <string>

#include <gtest/gtest.h>

#include "clockface.h"

namespace
{

TEST(MaxviewClock, Lines)
{
    face_time t = {2026, 12, 19, 21, 17};
    char      time[16], date[16];
    int       at[FACE_FIELDS][2];

    face_text(&t, time, date, at);
    EXPECT_STREQ(time, " 9 : 17  pm");
    EXPECT_STREQ(date, "19  DEC  26");
    EXPECT_EQ(std::string(date + at[FACE_MONTH][0], (size_t)at[FACE_MONTH][1]), "DEC");
    EXPECT_EQ(std::string(time + at[FACE_AMPM][0], (size_t)at[FACE_AMPM][1]), "pm");

    t.hour = 0;
    face_text(&t, time, date, at);
    EXPECT_STREQ(time, "12 : 17  am");
    t.hour = 12;
    face_text(&t, time, date, at);
    EXPECT_STREQ(time, "12 : 17  pm");
}

TEST(MaxviewClock, UpAndDown)
{
    face_time t = {2026, 12, 19, 23, 59};

    // The hour goes round the dial, keeping pm; the minute round the hour.
    EXPECT_TRUE(face_step(&t, FACE_HOUR, 1));
    EXPECT_EQ(t.hour, 12);
    EXPECT_TRUE(face_step(&t, FACE_HOUR, -1));
    EXPECT_EQ(t.hour, 23);
    EXPECT_TRUE(face_step(&t, FACE_MINUTE, 1));
    EXPECT_EQ(t.minute, 0);
    EXPECT_EQ(t.hour, 23);
    EXPECT_TRUE(face_step(&t, FACE_AMPM, 1));
    EXPECT_EQ(t.hour, 11);
    EXPECT_TRUE(face_step(&t, FACE_MONTH, 1));
    EXPECT_EQ(t.month, 1);
    EXPECT_TRUE(face_step(&t, FACE_YEAR, -1));
    EXPECT_EQ(t.year, 2025);

    // 31 January to February is no date.
    t = {2026, 1, 31, 10, 0};
    EXPECT_FALSE(face_step(&t, FACE_MONTH, 1));
    EXPECT_EQ(t.month, 1);
    t.day = 28;
    EXPECT_TRUE(face_step(&t, FACE_MONTH, 1));
    EXPECT_TRUE(face_step(&t, FACE_DAY, 1));  // 28 February 2026 goes round to the 1st.
    EXPECT_EQ(t.day, 1);
}

TEST(MaxviewClock, Typing)
{
    face_time t     = {2026, 12, 19, 21, 17};
    int       typed = -1;

    EXPECT_TRUE(face_type(&t, FACE_HOUR, &typed, 1));
    EXPECT_EQ(t.hour, 13);  // 1 pm, and a second digit may come.
    EXPECT_TRUE(face_type(&t, FACE_HOUR, &typed, 1));
    EXPECT_EQ(t.hour, 23);  // 11 pm.
    EXPECT_EQ(typed, -1);

    typed = -1;
    EXPECT_TRUE(face_type(&t, FACE_MINUTE, &typed, 0));
    EXPECT_TRUE(face_type(&t, FACE_MINUTE, &typed, 5));
    EXPECT_EQ(t.minute, 5);
    EXPECT_TRUE(face_type(&t, FACE_MINUTE, &typed, 7));
    EXPECT_EQ(t.minute, 7);  // 57 would do, but 5 was a finished 05.

    typed = -1;
    EXPECT_TRUE(face_type(&t, FACE_YEAR, &typed, 9));  // 09 alone, and a second digit may come.
    EXPECT_EQ(t.year, 2009);
    EXPECT_TRUE(face_type(&t, FACE_YEAR, &typed, 5));
    EXPECT_EQ(t.year, 1995);

    typed = -1;
    EXPECT_FALSE(face_type(&t, FACE_MONTH, &typed, 3));
    EXPECT_FALSE(face_type(&t, FACE_AMPM, &typed, 1));

    // An hour of 0 waits for its second digit.
    typed = -1;
    EXPECT_TRUE(face_type(&t, FACE_HOUR, &typed, 0));
    EXPECT_EQ(typed, 0);
    EXPECT_TRUE(face_type(&t, FACE_HOUR, &typed, 8));
    EXPECT_EQ(t.hour, 20);

    // 30 February cannot be typed.
    t     = {2026, 2, 10, 9, 0};
    typed = -1;
    EXPECT_TRUE(face_type(&t, FACE_DAY, &typed, 3));
    EXPECT_EQ(t.day, 3);
    EXPECT_FALSE(face_type(&t, FACE_DAY, &typed, 0));
    EXPECT_EQ(t.day, 3);
}

}  // namespace