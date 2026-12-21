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
 * @file schedule_tests.cpp
 * @brief Tests of SCHEDULER's schedule: days and weekdays, when each frequency occurs, the events due, and
 *        SCHEDULER.INI.
 */

#include <cstring>
#include <string>

#include <gtest/gtest.h>

#include "schedule.h"

namespace
{

long Minute(int y, int mo, int d, int h, int mi) { return sched_day_number({y, mo, d}) * 24 * 60 + h * 60 + mi; }

sched_event Event(int frequency, sched_date date, int hour = 19, int minute = 0)
{
    sched_event e{};

    e.date      = date;
    e.hour      = hour;
    e.minute    = minute;
    e.frequency = frequency;
    snprintf(e.command, sizeof(e.command), "BACKUP");
    return e;
}

TEST(Scheduler, Days)
{
    EXPECT_EQ(sched_day_number({1980, 1, 1}), 0);
    EXPECT_EQ(sched_weekday({1980, 1, 1}), 2);    // A Tuesday.
    EXPECT_EQ(sched_weekday({2026, 12, 19}), 6);  // A Saturday.
    EXPECT_EQ(sched_weekday({2000, 2, 29}), 2);

    for(long n : {0L, 59L, 365L, 7000L, 17000L, 30000L})
    {
        sched_date d = sched_from_day_number(n);

        EXPECT_TRUE(sched_valid_date(d)) << n;
        EXPECT_EQ(sched_day_number(d), n);
    }

    EXPECT_FALSE(sched_valid_date({2026, 2, 29}));
    EXPECT_TRUE(sched_valid_date({2028, 2, 29}));
}

TEST(Scheduler, Frequencies)
{
    schedule s;

    sched_defaults(&s);

    sched_date  saturday = {2026, 12, 19}, monday = {2026, 12, 21}, next_saturday = {2026, 12, 26};
    sched_event e = Event(SCHED_ONCE, saturday);

    EXPECT_TRUE(sched_occurs(&s, &e, saturday));
    EXPECT_FALSE(sched_occurs(&s, &e, next_saturday));
    EXPECT_FALSE(sched_occurs(&s, &e, {2026, 12, 18}));  // Never before its first day.

    e = Event(SCHED_DAILY, saturday);
    EXPECT_TRUE(sched_occurs(&s, &e, monday));

    e = Event(SCHED_WORKDAYS, saturday);
    EXPECT_FALSE(sched_occurs(&s, &e, {2026, 12, 20}));  // Sunday.
    EXPECT_TRUE(sched_occurs(&s, &e, monday));
    s.workdays = 1u << 6;  // Saturdays only.
    EXPECT_TRUE(sched_occurs(&s, &e, next_saturday));
    EXPECT_FALSE(sched_occurs(&s, &e, monday));
    sched_defaults(&s);

    e = Event(SCHED_WEEKLY, saturday);
    EXPECT_TRUE(sched_occurs(&s, &e, next_saturday));
    EXPECT_FALSE(sched_occurs(&s, &e, monday));

    e = Event(SCHED_BIWEEKLY, saturday);
    EXPECT_FALSE(sched_occurs(&s, &e, next_saturday));
    EXPECT_TRUE(sched_occurs(&s, &e, {2027, 1, 2}));

    e = Event(SCHED_MONTHLY_DAY, saturday);
    EXPECT_TRUE(sched_occurs(&s, &e, {2027, 1, 19}));
    EXPECT_FALSE(sched_occurs(&s, &e, {2027, 1, 20}));

    // The third Saturday of December 2026; of January 2027, the 16th.
    e = Event(SCHED_MONTHLY_WEEKDAY, saturday);
    EXPECT_TRUE(sched_occurs(&s, &e, {2027, 1, 16}));
    EXPECT_FALSE(sched_occurs(&s, &e, {2027, 1, 9}));
    EXPECT_FALSE(sched_occurs(&s, &e, {2027, 1, 19}));
}

TEST(Scheduler, Due)
{
    schedule s;

    sched_defaults(&s);
    s.events[s.count++] = Event(SCHED_DAILY, {2026, 12, 19}, 19, 0);
    s.events[s.count++] = Event(SCHED_ONCE, {2026, 12, 20}, 8, 30);

    EXPECT_EQ(sched_due(&s, Minute(2026, 12, 19, 18, 59), Minute(2026, 12, 19, 19, 0), 0), 0);
    EXPECT_EQ(sched_due(&s, Minute(2026, 12, 19, 19, 0), Minute(2026, 12, 19, 19, 1), 0), -1);  // Already past.
    EXPECT_EQ(sched_due(&s, Minute(2026, 12, 19, 18, 0), Minute(2026, 12, 19, 18, 59), 0), -1);

    // A span over midnight finds both; the next search starts after the first.
    long from = Minute(2026, 12, 19, 18, 0), to = Minute(2026, 12, 20, 9, 0);

    EXPECT_EQ(sched_due(&s, from, to, 0), 0);
    EXPECT_EQ(sched_due(&s, from, to, 1), 1);
    EXPECT_EQ(sched_due(&s, from, to, 2), -1);
}

TEST(Scheduler, File)
{
    schedule s;

    sched_defaults(&s);
    s.workdays          = 0x7C;  // Tuesday to Saturday.
    s.list              = SCHED_LIST_ALL;
    s.events[s.count++] = Event(SCHED_MONTHLY_WEEKDAY, {2026, 12, 19}, 7, 5);
    s.events[s.count++] = Event(SCHED_BIWEEKLY, {2027, 1, 2}, 23, 59);
    snprintf(s.events[1].command, sizeof(s.events[1].command), "XCOPY C:\\DOCS D:\\ /S");
    s.events[1].wake = true;

    char   text[4096];
    size_t length = sched_write(&s, text, sizeof(text));

    ASSERT_GT(length, 0u);
    EXPECT_NE(std::string(text, length).find("Workdays=--TWTFS"), std::string::npos);
    EXPECT_NE(std::string(text, length).find("Frequency=Monthly-Fixed Weekday"), std::string::npos);

    schedule r;

    sched_defaults(&r);
    sched_read(text, length, &r);

    EXPECT_EQ(r.workdays, s.workdays);
    EXPECT_EQ(r.list, s.list);
    ASSERT_EQ(r.count, 2);

    for(int i = 0; i < 2; i++)
    {
        EXPECT_EQ(sched_day_number(r.events[i].date), sched_day_number(s.events[i].date));
        EXPECT_EQ(r.events[i].hour, s.events[i].hour);
        EXPECT_EQ(r.events[i].minute, s.events[i].minute);
        EXPECT_EQ(r.events[i].frequency, s.events[i].frequency);
        EXPECT_EQ(r.events[i].wake, s.events[i].wake);
        EXPECT_STREQ(r.events[i].command, s.events[i].command);
    }

    // Events that cannot be are left out.
    const char bad[] = "[Event]\nDate=2026-02-30\nTime=10:00\nCommand=X\n[Event]\nTime=25:00\nCommand=Y\n"
                       "[Event]\nDate=2026-01-01\nTime=10:00\n";

    sched_defaults(&r);
    sched_read(bad, sizeof(bad) - 1, &r);
    EXPECT_EQ(r.count, 0);

    EXPECT_EQ(sched_write(&s, text, 40), 0u);
}

TEST(Scheduler, TypedDatesAndTimes)
{
    sched_date d;
    int        h, m;
    char       text[16];

    EXPECT_TRUE(sched_parse_date("12/19/26", &d));
    EXPECT_EQ(d.year, 2026);
    EXPECT_TRUE(sched_parse_date(" 2/29/2028 ", &d));
    EXPECT_EQ(d.day, 29);
    EXPECT_TRUE(sched_parse_date("1/1/95", &d));
    EXPECT_EQ(d.year, 1995);
    EXPECT_FALSE(sched_parse_date("2/29/27", &d));
    EXPECT_FALSE(sched_parse_date("13/1/27", &d));
    EXPECT_FALSE(sched_parse_date("1/1/27x", &d));

    EXPECT_TRUE(sched_parse_time("7:00p", &h, &m));
    EXPECT_EQ(h, 19);
    EXPECT_TRUE(sched_parse_time("12:05am", &h, &m));
    EXPECT_EQ(h, 0);
    EXPECT_EQ(m, 5);
    EXPECT_TRUE(sched_parse_time("12:30PM", &h, &m));
    EXPECT_EQ(h, 12);
    EXPECT_TRUE(sched_parse_time("23:59", &h, &m));
    EXPECT_EQ(h, 23);
    EXPECT_FALSE(sched_parse_time("13:00pm", &h, &m));
    EXPECT_FALSE(sched_parse_time("7:60a", &h, &m));
    EXPECT_FALSE(sched_parse_time("7:00x", &h, &m));

    sched_format_date({2026, 12, 9}, text);
    EXPECT_STREQ(text, "12/09/26");
    sched_format_time(19, 0, text);
    EXPECT_STREQ(text, "07:00pm");
    sched_format_time(0, 15, text);
    EXPECT_STREQ(text, "12:15am");
}

TEST(Scheduler, AddAndRemove)
{
    schedule s;

    sched_defaults(&s);

    for(int i = 0; i < SCHED_MAX; i++)
    {
        sched_event e = Event(SCHED_ONCE, {2026, 12, 19}, i % 24);

        snprintf(e.command, sizeof(e.command), "E%d", i);
        EXPECT_TRUE(sched_add(&s, &e));
    }

    sched_event extra = Event(SCHED_DAILY, {2026, 12, 19});

    EXPECT_FALSE(sched_add(&s, &extra));
    EXPECT_EQ(s.count, SCHED_MAX);

    sched_remove(&s, 0);
    sched_remove(&s, 10);
    sched_remove(&s, SCHED_MAX);  // No such event.
    EXPECT_EQ(s.count, SCHED_MAX - 2);
    EXPECT_STREQ(s.events[0].command, "E1");
    EXPECT_STREQ(s.events[10].command, "E12");
    EXPECT_STREQ(s.events[s.count - 1].command, "E63");
}

TEST(Scheduler, Listed)
{
    schedule s;
    int      out[SCHED_MAX];

    sched_defaults(&s);

    sched_event late = Event(SCHED_WEEKLY, {2026, 12, 5}, 20);  // Saturdays from 5 December.
    sched_event once = Event(SCHED_ONCE, {2026, 12, 19}, 8);
    sched_event next = Event(SCHED_ONCE, {2027, 1, 2}, 6);
    sched_event work = Event(SCHED_WORKDAYS, {2026, 12, 1}, 9);

    sched_add(&s, &late);
    sched_add(&s, &once);
    sched_add(&s, &next);
    sched_add(&s, &work);

    EXPECT_TRUE(sched_day_has_events(&s, {2026, 12, 19}));
    EXPECT_TRUE(sched_day_has_events(&s, {2026, 12, 21}));   // A Monday: the workdays' event.
    EXPECT_FALSE(sched_day_has_events(&s, {2026, 11, 28}));  // Before the weekly one starts, and a Saturday.

    // The day's: by time.
    ASSERT_EQ(sched_listed(&s, {2026, 12, 19}, out), 2);
    EXPECT_EQ(out[0], 1);
    EXPECT_EQ(out[1], 0);

    // The month's: by the first day each occurs on, the workdays' event on Tuesday 1 December.
    s.list = SCHED_LIST_MONTH;
    ASSERT_EQ(sched_listed(&s, {2026, 12, 31}, out), 3);
    EXPECT_EQ(out[0], 3);
    EXPECT_EQ(out[1], 0);
    EXPECT_EQ(out[2], 1);

    // All: by their dates.
    s.list = SCHED_LIST_ALL;
    ASSERT_EQ(sched_listed(&s, {2026, 12, 19}, out), 4);
    EXPECT_EQ(out[0], 3);
    EXPECT_EQ(out[1], 0);
    EXPECT_EQ(out[2], 1);
    EXPECT_EQ(out[3], 2);
}

TEST(Scheduler, Moves)
{
    auto same = [](sched_date a, sched_date b) { return a.year == b.year && a.month == b.month && a.day == b.day; };

    EXPECT_TRUE(same(sched_add_days({2026, 12, 31}, 1), {2027, 1, 1}));
    EXPECT_TRUE(same(sched_add_days({2028, 3, 1}, -1), {2028, 2, 29}));
    EXPECT_TRUE(same(sched_add_days({2026, 12, 19}, 7), {2026, 12, 26}));
    EXPECT_TRUE(same(sched_add_days({1980, 1, 3}, -7), {1980, 1, 1}));
    EXPECT_TRUE(same(sched_add_days({2099, 12, 30}, 7), {2099, 12, 31}));

    EXPECT_TRUE(same(sched_add_months({2026, 1, 31}, 1), {2026, 2, 28}));
    EXPECT_TRUE(same(sched_add_months({2026, 12, 19}, 1), {2027, 1, 19}));
    EXPECT_TRUE(same(sched_add_months({2027, 1, 19}, -1), {2026, 12, 19}));
    EXPECT_TRUE(same(sched_add_months({2028, 2, 29}, 12), {2029, 2, 28}));
    EXPECT_TRUE(same(sched_add_months({1980, 5, 1}, -12), {1980, 1, 1}));
    EXPECT_TRUE(same(sched_add_months({2099, 5, 1}, 12), {2099, 12, 1}));
}

}  // namespace

TEST(Scheduler, NextWake)
{
    schedule s;

    sched_defaults(&s);

    auto minute = [](sched_date d, int hour, int minute) { return sched_day_number(d) * 24 * 60 + hour * 60 + minute; };

    // Only the events that wake the computer count.
    s.events[s.count++] = Event(SCHED_DAILY, {2026, 12, 1}, 6, 0);
    EXPECT_EQ(sched_next_wake(&s, minute({2026, 12, 21}, 1, 0)), -1);

    s.events[s.count++] = Event(SCHED_WEEKLY, {2026, 12, 4}, 8, 30);  // Fridays.
    s.events[1].wake    = true;
    EXPECT_EQ(sched_next_wake(&s, minute({2026, 12, 21}, 1, 0)), minute({2026, 12, 25}, 8, 30));

    // At its minute, the next one.
    EXPECT_EQ(sched_next_wake(&s, minute({2026, 12, 25}, 8, 30)), minute({2027, 1, 1}, 8, 30));

    // The earlier of two.
    s.events[0].wake = true;
    EXPECT_EQ(sched_next_wake(&s, minute({2026, 12, 21}, 7, 0)), minute({2026, 12, 22}, 6, 0));

    // One time only, gone by.
    schedule once;

    sched_defaults(&once);
    once.events[once.count++] = Event(SCHED_ONCE, {2026, 12, 24}, 20, 0);
    once.events[0].wake       = true;
    EXPECT_EQ(sched_next_wake(&once, minute({2026, 12, 21}, 0, 0)), minute({2026, 12, 24}, 20, 0));
    EXPECT_EQ(sched_next_wake(&once, minute({2026, 12, 24}, 20, 0)), -1);
}