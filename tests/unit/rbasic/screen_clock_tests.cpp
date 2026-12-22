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
 * @file screen_clock_tests.cpp
 * @brief DATE$, TIME$ and TIMER, measured on QBasic 1.1 by qbasic/SCREEN6.BAS.
 */

#include <cmath>

#include <gtest/gtest.h>

#include "screen_helpers.h"

namespace
{
constexpr int ILLEGAL = RB_ERR_ILLEGAL_FUNCTION_CALL;

std::string date(Console &t)
{
    char text[11];
    rbs_date(&t.c, text);
    return text;
}

std::string time_of(Console &t)
{
    char text[9];
    rbs_time(&t.c, text);
    return text;
}

int set_time(Console &t, const std::string &s)
{ return rbs_set_time(&t.c, reinterpret_cast<const uint8_t *>(s.data()), s.size()); }

int set_date(Console &t, const std::string &s)
{ return rbs_set_date(&t.c, reinterpret_cast<const uint8_t *>(s.data()), s.size()); }
}  // namespace

TEST(RbasicScreenClock, DateAndTimeText)
{
    Console t;
    t.now = {2026, 12, 22, 3, 29, 29, 50};
    EXPECT_EQ(date(t), "12-22-2026");
    EXPECT_EQ(time_of(t), "03:29:29");
}

TEST(RbasicScreenClock, TimerStepsWithTheTicks)
{
    /* What TIMER gave, one value after another, from 00:00:05 on: each a tick, as DOS's time showed it. */
    const double steps[] = {5.05, 5.1,  5.16, 5.21, 5.27, 5.32, 5.38, 5.43, 5.49, 5.54, 5.6,  5.65, 5.71, 5.76,
                            5.82, 5.87, 5.93, 5.98, 6.04, 6.09, 6.15, 6.2,  6.26, 6.31, 6.37, 6.42, 6.48, 6.53,
                            6.59, 6.64, 6.7,  6.75, 6.81, 6.86, 6.92, 6.97, 7.03, 7.08, 7.14, 7.19, 7.25};
    Console      t;
    int          previous = 500;
    for(double v : steps)
    {
        int hundredths = (int)std::lround(v * 100);
        /* Every time after the tick before, up to this one, is this tick. */
        for(int h = previous + 1; h <= hundredths; h++)
        {
            t.now = {1995, 6, 15, 0, 0, h / 100, h % 100};
            EXPECT_DOUBLE_EQ(rbs_timer(&t.c), hundredths / 100.0) << h;
        }
        previous = hundredths;
    }
    t.now = {1995, 6, 15, 23, 59, 59, 99};
    EXPECT_LT(rbs_timer(&t.c), 86400.0);
    EXPECT_GT(rbs_timer(&t.c), 86399.9);
    t.now = {1995, 6, 16, 0, 0, 0, 0};
    EXPECT_EQ(rbs_timer(&t.c), 0.0);
}

TEST(RbasicScreenClock, TimeTakesQBasicsForms)
{
    struct Case
    {
        const char *text;
        int         err;
        const char *after;
    };

    const Case cases[] = {
        {       "1", ILLEGAL, "10:20:30"},
        {     "1:2", ILLEGAL, "10:20:30"},
        {"01:02:03",       0, "01:02:03"},
        {  "13:5:7",       0, "13:05:07"},
        {"24:00:00", ILLEGAL, "10:20:30"},
        {"23:59:60", ILLEGAL, "10:20:30"},
        {"23:60:00", ILLEGAL, "10:20:30"},
        { "1:2:3:4",       0, "01:02:03"},
        {        "", ILLEGAL, "10:20:30"},
        {   "  1:2", ILLEGAL, "10:20:30"},
        {   "1.2.3",       0, "01:02:03"},
        {     "12:", ILLEGAL, "10:20:30"},
        {      "aa", ILLEGAL, "10:20:30"},
        {      "-1", ILLEGAL, "10:20:30"},
        {  "1:2:3 ",       0, "01:02:03"},
        {    "1:2:",       0, "01:02:00"},
        { "001:2:3", ILLEGAL, "10:20:30"},
        {"1:02:003",       0, "01:02:00"},
        {"12:3:4.5",       0, "12:03:04"},
        {       "9", ILLEGAL, "10:20:30"},
        {      "25", ILLEGAL, "10:20:30"},
        {   "0:0:0",       0, "00:00:00"},
        {    "1: 2", ILLEGAL, "10:20:30"},
        {  "+1:2:3", ILLEGAL, "10:20:30"},
    };
    for(const Case &k : cases)
    {
        Console t;
        EXPECT_EQ(set_time(t, "10:20:30"), 0);
        EXPECT_EQ(set_time(t, k.text), k.err) << k.text;
        EXPECT_EQ(time_of(t), k.after) << k.text;
    }
}

TEST(RbasicScreenClock, DateTakesQBasicsForms)
{
    struct Case
    {
        const char *text;
        int         err;
        const char *after;
    };

    const Case cases[] = {
        {   "1-2-1990",       0, "01-02-1990"},
        { "01/02/1990",       0, "01-02-1990"},
        {     "1-2-90",       0, "01-02-1990"},
        { "12-31-2099",       0, "12-31-2099"},
        {   "1-1-1979", ILLEGAL, "06-15-1995"},
        {   "1-1-1980",       0, "01-01-1980"},
        {   "1-1-2100", ILLEGAL, "06-15-1995"},
        {  "13-1-1990", ILLEGAL, "06-15-1995"},
        {  "2-30-1990", ILLEGAL, "06-15-1995"},
        {  "2-29-1991", ILLEGAL, "06-15-1995"},
        {  "2-29-1992",       0, "02-29-1992"},
        {        "1-2", ILLEGAL, "06-15-1995"},
        {   "1990-1-2", ILLEGAL, "06-15-1995"},
        {"01-02-1990x",       0, "01-02-1990"},
        {     "1/2-90",       0, "01-02-1990"},
        {      "1-2-0", ILLEGAL, "06-15-1995"},
        {     "1-2-79", ILLEGAL, "06-15-1995"},
        {     "1-2-80",       0, "01-02-1980"},
        {     "1-2-99",       0, "01-02-1999"},
        {    "1-2-100", ILLEGAL, "06-15-1995"},
        {      "1-2-1", ILLEGAL, "06-15-1995"},
        {   "0-1-1990", ILLEGAL, "06-15-1995"},
        {   "1-0-1990", ILLEGAL, "06-15-1995"},
        {  " 1-2-1990", ILLEGAL, "06-15-1995"},
        {  "1-2-1990 ",       0, "01-02-1990"},
        {  "1-2-19900",       0, "01-02-1990"},
        { "001-2-1990", ILLEGAL, "06-15-1995"},
        {   "1.2.1990", ILLEGAL, "06-15-1995"},
        {  "1-2-01990", ILLEGAL, "06-15-1995"},
    };
    for(const Case &k : cases)
    {
        Console t;
        EXPECT_EQ(set_date(t, "06-15-1995"), 0);
        EXPECT_EQ(set_date(t, k.text), k.err) << k.text;
        EXPECT_EQ(date(t), k.after) << k.text;
    }
}