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
 * @file ranges_tests.cpp
 * @brief Unit tests for lib/shell's file ranges.
 */

#include <string>

#include <gtest/gtest.h>

#include <shell/ranges.h>

namespace
{

const shell_stamp now = {2026, 12, 16, 15, 30, 0};

shell_ranges parse(const std::string &text)
{
    shell_ranges r{};
    size_t       used = 0;

    EXPECT_TRUE(shell_range_parse(text.c_str(), &now, &r, &used)) << text;
    EXPECT_EQ(used, text.size()) << text;
    return r;
}

bool match(const shell_ranges &r, unsigned long long size, shell_stamp written, const char *name = "FILE.TXT")
{
    shell_range_file f{name, "", size, written, written, written};

    return shell_range_match(&r, &f);
}

}  // namespace

TEST(ShellRanges, Sizes)
{
    auto r = parse("/[s100,200]");

    EXPECT_TRUE(match(r, 100, now));
    EXPECT_TRUE(match(r, 200, now));
    EXPECT_FALSE(match(r, 201, now));

    EXPECT_TRUE(match(parse("/[s200,100]"), 150, now)) << "reversed";
    EXPECT_TRUE(match(parse("/[s0,0]"), 0, now));
    EXPECT_FALSE(match(parse("/[s0,0]"), 1, now));
    EXPECT_TRUE(match(parse("/[s1M]"), 1048576, now));
    EXPECT_FALSE(match(parse("/[s1M]"), 1048575, now));
    EXPECT_TRUE(match(parse("/[s10k,+200]"), 10200, now));
    EXPECT_FALSE(match(parse("/[s10k,+200]"), 10201, now));
}

TEST(ShellRanges, Dates)
{
    shell_stamp yesterday = {2026, 12, 15, 9, 0, 0}, older = {2026, 12, 10, 9, 0, 0};

    EXPECT_TRUE(match(parse("/[d]"), 1, now));
    EXPECT_FALSE(match(parse("/[d]"), 1, yesterday));
    EXPECT_TRUE(match(parse("/[d-1]"), 1, yesterday));
    EXPECT_TRUE(match(parse("/[d-1,+0]"), 1, yesterday));
    EXPECT_FALSE(match(parse("/[d-1,+0]"), 1, now));
    EXPECT_TRUE(match(parse("/[d12-1-26,12-12-26]"), 1, older));
    EXPECT_FALSE(match(parse("/[d12-11-26,+3]"), 1, older));
    EXPECT_TRUE(match(parse("/[d-3,1/1/80]"), 1, older)) << "three days ago or earlier";
    EXPECT_FALSE(match(parse("/[d-3,1/1/80]"), 1, yesterday));
    EXPECT_TRUE(match(parse("/[d12-15-26@8:00a,12-15-26@6:00p]"), 1, yesterday));
    EXPECT_FALSE(match(parse("/[d12-15-26@10:00,12-15-26@18:00]"), 1, yesterday));
}

TEST(ShellRanges, Times)
{
    shell_stamp noon = {2020, 1, 1, 13, 0, 0}, morning = {2020, 1, 1, 9, 0, 0};

    EXPECT_TRUE(match(parse("/[t12:00p,+120]"), 1, noon));
    EXPECT_FALSE(match(parse("/[t12:00p,+120]"), 1, morning));
    EXPECT_TRUE(match(parse("/[t0:00,11:59]"), 1, morning));
    shell_stamp two = {2020, 1, 1, 14, 0, 0};

    EXPECT_TRUE(match(parse("/[t-120,+120]"), 1, two)) << "from two hours ago (13:30) to now (15:30)";
    EXPECT_FALSE(match(parse("/[t-120,+120]"), 1, noon));
}

TEST(ShellRanges, Exclusions)
{
    auto r = parse("/[!*.bak *.bkp]");

    EXPECT_FALSE(match(r, 1, now, "OLD.BAK"));
    EXPECT_FALSE(match(r, 1, now, "x.bkp"));
    EXPECT_TRUE(match(r, 1, now, "NEW.TXT"));
}

TEST(ShellRanges, Bad)
{
    shell_ranges r{};
    size_t       used;

    EXPECT_FALSE(shell_range_parse("/[x1]", &now, &r, &used));
    EXPECT_FALSE(shell_range_parse("/[s1", &now, &r, &used));
    EXPECT_FALSE(shell_range_parse("/[sabc]", &now, &r, &used));
    EXPECT_FALSE(shell_range_parse("/[d2-30-26]", &now, &r, &used));
}