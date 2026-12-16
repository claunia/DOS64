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
 * @file copy_tests.cpp
 * @brief Unit tests for lib/copy: dates, paths, exclusion lists and restart records.
 */

#include <cstdio>
#include <cstring>

#include <gtest/gtest.h>

#include <copy/copy.h>

TEST(Copy, ParsesDates)
{
    copy_time date;

    ASSERT_TRUE(copy_parse_date("12-16-2026", &date));
    EXPECT_EQ(date.year, 2026);
    EXPECT_EQ(date.month, 12);
    EXPECT_EQ(date.day, 16);
    EXPECT_EQ(date.hour, 0);

    ASSERT_TRUE(copy_parse_date("1/2/94", &date));
    EXPECT_EQ(date.year, 1994);
    EXPECT_EQ(date.month, 1);
    EXPECT_EQ(date.day, 2);

    ASSERT_TRUE(copy_parse_date("3.4.05", &date));
    EXPECT_EQ(date.year, 2005);

    ASSERT_TRUE(copy_parse_date("2-29-2024", &date));
}

TEST(Copy, RejectsBadDates)
{
    copy_time date;

    EXPECT_FALSE(copy_parse_date("", &date));
    EXPECT_FALSE(copy_parse_date("13-01-2026", &date));
    EXPECT_FALSE(copy_parse_date("02-30-2026", &date));
    EXPECT_FALSE(copy_parse_date("2-29-2026", &date));
    EXPECT_FALSE(copy_parse_date("1-1", &date));
    EXPECT_FALSE(copy_parse_date("1-1/2026", &date));
    EXPECT_FALSE(copy_parse_date("1-1-2026x", &date));
    EXPECT_FALSE(copy_parse_date("1-1-202", &date));
    EXPECT_FALSE(copy_parse_date("1-1-1979", &date));
}

TEST(Copy, ComparesTimes)
{
    copy_time a = {2026, 12, 16, 10, 0, 0, 0};
    copy_time b = {2026, 12, 16, 10, 0, 1, 0};

    EXPECT_LT(copy_compare_times(&a, &b), 0);
    EXPECT_GT(copy_compare_times(&b, &a), 0);
    EXPECT_EQ(copy_compare_times(&a, &a), 0);

    copy_time c = {2025, 12, 31, 23, 59, 59, 99};

    EXPECT_LT(copy_compare_times(&c, &a), 0);
}

TEST(Copy, PathInside)
{
    EXPECT_TRUE(copy_path_inside("C:\\SRC", "C:\\SRC"));
    EXPECT_TRUE(copy_path_inside("C:\\SRC", "c:\\src\\sub"));
    EXPECT_TRUE(copy_path_inside("C:\\SRC\\", "C:\\SRC\\SUB"));
    EXPECT_FALSE(copy_path_inside("C:\\SRC", "C:\\SRC2"));
    EXPECT_FALSE(copy_path_inside("C:\\SRC", "C:\\"));
    EXPECT_TRUE(copy_path_inside("C:\\", "C:\\ANY\\WHERE"));
    EXPECT_FALSE(copy_path_inside("C:\\", "D:\\ANY"));
}

TEST(Copy, JoinsPaths)
{
    char out[32];

    ASSERT_TRUE(copy_join("C:\\SRC", "Long name.txt", out, sizeof(out)));
    EXPECT_STREQ(out, "C:\\SRC\\Long name.txt");
    ASSERT_TRUE(copy_join("C:\\", "A", out, sizeof(out)));
    EXPECT_STREQ(out, "C:\\A");
    ASSERT_TRUE(copy_join("D:", "A", out, sizeof(out)));
    EXPECT_STREQ(out, "D:A");
    ASSERT_TRUE(copy_join("", "A", out, sizeof(out)));
    EXPECT_STREQ(out, "A");
    EXPECT_FALSE(copy_join("C:\\A\\VERY\\LONG\\DIRECTORY", "AND A LONG NAME", out, sizeof(out)));
}

TEST(Copy, Absolute)
{
    char out[64];

    ASSERT_TRUE(copy_absolute("SRC\\A.TXT", "C:\\DIR", out, sizeof(out)));
    EXPECT_STREQ(out, "C:\\DIR\\SRC\\A.TXT");
    ASSERT_TRUE(copy_absolute("SRC", "C:\\", out, sizeof(out)));
    EXPECT_STREQ(out, "C:\\SRC");
    ASSERT_TRUE(copy_absolute("d:\\x\\.\\y\\..\\z\\", "C:\\DIR", out, sizeof(out)));
    EXPECT_STREQ(out, "D:\\x\\z");
    ASSERT_TRUE(copy_absolute("..\\Long name", "C:\\DIR\\SUB", out, sizeof(out)));
    EXPECT_STREQ(out, "C:\\DIR\\Long name");
    ASSERT_TRUE(copy_absolute(".", "C:\\DIR", out, sizeof(out)));
    EXPECT_STREQ(out, "C:\\DIR");
    ASSERT_TRUE(copy_absolute("..", "C:\\DIR", out, sizeof(out)));
    EXPECT_STREQ(out, "C:\\");
    EXPECT_FALSE(copy_absolute("..\\..", "C:\\DIR", out, sizeof(out)));
    EXPECT_FALSE(copy_absolute("A VERY LONG NAME THAT DOES NOT FIT AT ALL IN THE BUFFER", "C:\\DIR", out, 16));
}

TEST(Copy, NamePart)
{
    EXPECT_STREQ(copy_name_part("C:\\SRC\\A.TXT"), "A.TXT");
    EXPECT_STREQ(copy_name_part("C:A.TXT"), "A.TXT");
    EXPECT_STREQ(copy_name_part("A.TXT"), "A.TXT");
    EXPECT_STREQ(copy_name_part("C:\\SRC\\"), "");
}

TEST(Copy, Excludes)
{
    const char *strings[] = {"\\obj\\", ".BAK", ""};

    EXPECT_TRUE(copy_excluded(strings, 3, "C:\\PROJECT\\OBJ\\MAIN.O"));
    EXPECT_TRUE(copy_excluded(strings, 3, "C:\\PROJECT\\notes.bak"));
    EXPECT_FALSE(copy_excluded(strings, 3, "C:\\PROJECT\\MAIN.C"));
    EXPECT_FALSE(copy_excluded(strings, 0, "C:\\PROJECT\\notes.bak"));
}

static copy_restart sample()
{
    copy_restart record = {};

    record.size     = 100 * 1024 * 1024;
    record.modified = {2026, 12, 16, 10, 30, 15, 50};
    record.done     = 8 * 1024 * 1024;
    snprintf(record.source, sizeof(record.source), "%s", "C:\\DATA\\Big file.bin");

    return record;
}

TEST(Copy, RestartRecordsRoundTrip)
{
    copy_restart record = sample(), read;
    uint8_t      bytes[COPY_RESTART_BYTES];
    size_t       size = copy_restart_encode(&record, bytes, sizeof(bytes));

    ASSERT_EQ(size, 44 + strlen(record.source));
    ASSERT_TRUE(copy_restart_decode(bytes, size, &read));
    EXPECT_EQ(read.size, record.size);
    EXPECT_EQ(read.done, record.done);
    EXPECT_EQ(copy_compare_times(&read.modified, &record.modified), 0);
    EXPECT_STREQ(read.source, record.source);

    // Too small a buffer.
    EXPECT_EQ(copy_restart_encode(&record, bytes, 20), 0u);
}

TEST(Copy, RejectsTornRestartRecords)
{
    copy_restart record = sample(), read;
    uint8_t      bytes[COPY_RESTART_BYTES];
    size_t       size = copy_restart_encode(&record, bytes, sizeof(bytes));

    EXPECT_FALSE(copy_restart_decode(bytes, size - 1, &read));
    EXPECT_FALSE(copy_restart_decode(bytes, 10, &read));

    bytes[33] ^= 0x40;
    EXPECT_FALSE(copy_restart_decode(bytes, size, &read));
    bytes[33] ^= 0x40;

    bytes[0] = 'X';
    EXPECT_FALSE(copy_restart_decode(bytes, size, &read));
}

TEST(Copy, ResumesOnlyTheSameSource)
{
    copy_restart saved = sample(), now = sample();

    now.done = 0;
    EXPECT_EQ(copy_restart_resume(&saved, &now, saved.done), saved.done);
    EXPECT_EQ(copy_restart_resume(&saved, &now, saved.done + 4096), saved.done);

    // The name's case does not matter.
    snprintf(now.source, sizeof(now.source), "%s", "c:\\data\\BIG FILE.BIN");
    EXPECT_EQ(copy_restart_resume(&saved, &now, saved.done), saved.done);

    // The copy lost what the record says it holds.
    EXPECT_EQ(copy_restart_resume(&saved, &now, saved.done - 1), 0u);

    now = sample();
    now.size++;
    EXPECT_EQ(copy_restart_resume(&saved, &now, saved.done), 0u);

    now = sample();
    now.modified.second++;
    EXPECT_EQ(copy_restart_resume(&saved, &now, saved.done), 0u);

    now = sample();
    snprintf(now.source, sizeof(now.source), "%s", "C:\\DATA\\Other.bin");
    EXPECT_EQ(copy_restart_resume(&saved, &now, saved.done), 0u);

    saved.done = saved.size + 1;
    now        = sample();
    EXPECT_EQ(copy_restart_resume(&saved, &now, saved.done), 0u);
}

TEST(Copy, NamesRestartRecords)
{
    char name[32];

    ASSERT_TRUE(copy_restart_name("D:\\BACKUP\\BIG.BIN", name, sizeof(name)));
    EXPECT_STREQ(name, "D:\\BACKUP\\BIG.BIN.$XZ");
    EXPECT_FALSE(copy_restart_name("D:\\A\\VERY\\LONG\\PATH\\NAME.BIN", name, 16));
}