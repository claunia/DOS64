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
 * @file undelete_tests.cpp
 * @brief Unit tests for lib/undelete: delete protection's headers and records, patterns, and the Sentry's purges.
 */

#include <cstring>

#include <gtest/gtest.h>

#include <undelete/undelete.h>

TEST(Undelete, HeaderRoundTrip)
{
    uint8_t         bytes[UNDELETE_HEADER];
    undelete_header header{UNDELETE_TRACKER, 303, 17, 0}, back{};

    undelete_header_write(bytes, &header);
    ASSERT_TRUE(undelete_header_read(bytes, UNDELETE_TRACKER, &back));
    EXPECT_EQ(back.capacity, 303u);
    EXPECT_EQ(back.next, 17u);
    EXPECT_FALSE(undelete_header_read(bytes, UNDELETE_SENTRY, &back)) << "another kind";

    bytes[30] ^= 1;
    EXPECT_FALSE(undelete_header_read(bytes, UNDELETE_TRACKER, &back));
}

TEST(Undelete, RecordRoundTrip)
{
    uint8_t         bytes[UNDELETE_RECORD];
    undelete_record record{}, back{};

    record.deleted      = fs_time{2026, 12, 19, 4, 5, 6, 7};
    record.size         = 123456789012ull;
    record.attributes   = 0x21;
    record.extent_count = 2;
    record.extents[0]   = fs_extent{100, 8};
    record.extents[1]   = fs_extent{5000, 16};
    record.more         = true;
    std::strcpy(record.path, "\\Long Directory\\A file.txt");
    std::strcpy(record.kept, "D0000001.DEL");

    undelete_record_write(bytes, &record);
    ASSERT_TRUE(undelete_record_read(bytes, &back));
    EXPECT_EQ(back.deleted.year, 2026);
    EXPECT_EQ(back.deleted.hundredths, 7);
    EXPECT_EQ(back.size, record.size);
    EXPECT_EQ(back.attributes, 0x21);
    ASSERT_EQ(back.extent_count, 2u);
    EXPECT_EQ(back.extents[1].sector, 5000u);
    EXPECT_TRUE(back.more);
    EXPECT_STREQ(back.path, record.path);
    EXPECT_STREQ(back.kept, record.kept);

    undelete_record_clear(bytes);
    EXPECT_FALSE(undelete_record_read(bytes, &back)) << "a cleared record holds nothing";

    undelete_record_write(bytes, &record);
    bytes[600] ^= 1;
    EXPECT_FALSE(undelete_record_read(bytes, &back)) << "a damaged one";
}

TEST(Undelete, Patterns)
{
    const char *sentry = "*.* -*.TMP -*.SWP";

    EXPECT_TRUE(undelete_wanted(sentry, "LETTER.DOC"));
    EXPECT_TRUE(undelete_wanted(sentry, "README"));
    EXPECT_FALSE(undelete_wanted(sentry, "WORK.TMP"));
    EXPECT_FALSE(undelete_wanted(sentry, "page.swp")) << "without regard to case";
    EXPECT_FALSE(undelete_wanted("*.DOC", "A.TXT"));
    EXPECT_TRUE(undelete_wanted("  *.DOC   *.TXT ", "A.TXT"));
    EXPECT_FALSE(undelete_wanted("", "A.TXT"));
}

TEST(Undelete, TrackerEntries)
{
    EXPECT_EQ(undelete_tracker_entries(368640), 25u);
    EXPECT_EQ(undelete_tracker_entries(737280), 50u);
    EXPECT_EQ(undelete_tracker_entries(1474560), 75u);
    EXPECT_EQ(undelete_tracker_entries(20u << 20), 101u);
    EXPECT_EQ(undelete_tracker_entries(30u << 20), 202u);
    EXPECT_EQ(undelete_tracker_entries(1ull << 40), 303u);
}

TEST(Undelete, Days)
{
    fs_time epoch{1980, 1, 1, 0, 0, 0, 0}, leap{2024, 3, 1, 0, 0, 0, 0}, before{2024, 2, 28, 0, 0, 0, 0};

    EXPECT_EQ(undelete_day(&epoch), 0);
    EXPECT_EQ(undelete_day(&leap) - undelete_day(&before), 2) << "2024 is a leap year";

    fs_time y2000{2000, 1, 1, 0, 0, 0, 0};

    EXPECT_EQ(undelete_day(&y2000), 7305);
}

TEST(Undelete, Purges)
{
    undelete_record records[4]{};
    bool            used[4] = {true, true, false, true}, purge[4];
    fs_time         now{2026, 12, 19, 12, 0, 0, 0};

    records[0].deleted = fs_time{2026, 12, 1, 0, 0, 0, 0};  // 18 days old.
    records[0].size    = 100;
    records[1].deleted = fs_time{2026, 12, 18, 9, 0, 0, 0};
    records[1].size    = 500;
    records[3].deleted = fs_time{2026, 12, 18, 10, 0, 0, 0};
    records[3].size    = 300;

    // By age only.
    EXPECT_EQ(undelete_choose_purge(records, used, 4, &now, 7, 10000, purge), 1u);
    EXPECT_TRUE(purge[0]);
    EXPECT_FALSE(purge[1]);
    EXPECT_FALSE(purge[2]) << "an empty record";

    // And by space: the oldest left goes until the rest fit in 400 bytes.
    EXPECT_EQ(undelete_choose_purge(records, used, 4, &now, 7, 400, purge), 2u);
    EXPECT_TRUE(purge[1]);
    EXPECT_FALSE(purge[3]);

    // Days 0 keeps files whatever their age.
    EXPECT_EQ(undelete_choose_purge(records, used, 4, &now, 0, 10000, purge), 0u);
}