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
 * @file watch_tests.cpp
 * @brief Unit tests for the debug registers' values of watchpoints: DR7's fields, the alignment rules, DR6's hits.
 */

#include <gtest/gtest.h>

extern "C"
{
#include "arch/watch.h"
}

namespace
{

TEST(Watch, WriteOfFourBytesInSlotOne)
{
    watch_set set = {};

    ASSERT_TRUE(watch_set_one(&set, 1, 0x401000, 4, DOS64_WATCH_WRITE));
    EXPECT_EQ(set.address[1], 0x401000u);
    // L1 (bit 2), LE (bit 8), RW1 = 01 and LEN1 = 11 at bits 20 to 23.
    EXPECT_EQ(set.dr7, (1ULL << 2) | 0x100ULL | (0xDULL << 20));
}

TEST(Watch, LengthsAndConditions)
{
    watch_set set = {};

    ASSERT_TRUE(watch_set_one(&set, 0, 0x1000, 1, DOS64_WATCH_ACCESS));
    EXPECT_EQ(set.dr7 >> 16 & 0xF, 0x3u);  // RW 11, LEN 00
    ASSERT_TRUE(watch_set_one(&set, 0, 0x1000, 2, DOS64_WATCH_WRITE));
    EXPECT_EQ(set.dr7 >> 16 & 0xF, 0x5u);  // RW 01, LEN 01
    ASSERT_TRUE(watch_set_one(&set, 0, 0x1000, 8, DOS64_WATCH_ACCESS));
    EXPECT_EQ(set.dr7 >> 16 & 0xF, 0xBu);  // RW 11, LEN 10
    ASSERT_TRUE(watch_set_one(&set, 3, 0x2345, 1, DOS64_WATCH_EXECUTE));
    EXPECT_EQ(set.dr7 >> 28 & 0xF, 0x0u);  // RW 00, LEN 00
    EXPECT_TRUE(set.dr7 & 1ULL << 6);
    EXPECT_TRUE(watch_is_execute(set.dr7, 3));
    EXPECT_FALSE(watch_is_execute(set.dr7, 0));
    EXPECT_FALSE(watch_is_execute(set.dr7, 1));  // Not enabled.
}

TEST(Watch, AlignmentAndRangeRules)
{
    watch_set set = {};

    EXPECT_FALSE(watch_set_one(&set, 0, 0x1001, 2, DOS64_WATCH_WRITE));
    EXPECT_FALSE(watch_set_one(&set, 0, 0x1004, 8, DOS64_WATCH_WRITE));
    EXPECT_FALSE(watch_set_one(&set, 0, 0x1002, 4, DOS64_WATCH_ACCESS));
    EXPECT_FALSE(watch_set_one(&set, 0, 0x1000, 3, DOS64_WATCH_WRITE));
    EXPECT_FALSE(watch_set_one(&set, 0, 0x1000, 16, DOS64_WATCH_WRITE));
    EXPECT_FALSE(watch_set_one(&set, 0, 0x1000, 4, DOS64_WATCH_EXECUTE));  // Execution is of one byte.
    EXPECT_FALSE(watch_set_one(&set, 0, 0x1000, 4, 4));                    // No I/O, no other kind.
    EXPECT_FALSE(watch_set_one(&set, 4, 0x1000, 4, DOS64_WATCH_WRITE));
    EXPECT_FALSE(watch_set_one(&set, 0, 0xFFFF800000000000ULL, 8, DOS64_WATCH_WRITE));  // The kernel's.
    EXPECT_FALSE(watch_set_one(&set, 0, 0x0000800000000000ULL, 1, DOS64_WATCH_WRITE));
    EXPECT_TRUE(watch_set_one(&set, 0, 0x00007FFFFFFFFFF8ULL, 8, DOS64_WATCH_WRITE));
    EXPECT_TRUE(watch_set_one(&set, 1, 0x1003, 1, DOS64_WATCH_EXECUTE));  // Any byte.

    // A refusal changes nothing.
    uint64_t dr7 = set.dr7;

    EXPECT_FALSE(watch_set_one(&set, 0, 0x1001, 8, DOS64_WATCH_WRITE));
    EXPECT_EQ(set.dr7, dr7);
    EXPECT_EQ(set.address[0], 0x00007FFFFFFFFFF8ULL);
}

TEST(Watch, ClearingLeavesTheOthersAndEndsAtZero)
{
    watch_set set = {};

    ASSERT_TRUE(watch_set_one(&set, 0, 0x1000, 4, DOS64_WATCH_WRITE));
    ASSERT_TRUE(watch_set_one(&set, 2, 0x2000, 8, DOS64_WATCH_ACCESS));
    ASSERT_TRUE(watch_set_one(&set, 0, 0, 0, DOS64_WATCH_OFF));
    EXPECT_EQ(set.dr7, (1ULL << 4) | 0x100ULL | (0xBULL << 24));
    EXPECT_EQ(set.address[0], 0u);
    ASSERT_TRUE(watch_set_one(&set, 2, 0, 0, DOS64_WATCH_OFF));
    EXPECT_EQ(set.dr7, 0u);  // Nothing to load.
}

TEST(Watch, HitsAreOnlyThoseEnabled)
{
    watch_set set = {};

    ASSERT_TRUE(watch_set_one(&set, 1, 0x1000, 4, DOS64_WATCH_WRITE));
    ASSERT_TRUE(watch_set_one(&set, 3, 0x2000, 1, DOS64_WATCH_EXECUTE));
    // B0 may be set for a breakpoint that is not enabled; BS is not a hit.
    EXPECT_EQ(watch_hits(0xFFFF0FF0ULL | 0x1 | 0x2 | 0x4000, set.dr7), 0x2u);
    EXPECT_EQ(watch_hits(0xFFFF0FF0ULL | 0x8, set.dr7), 0x8u);
    EXPECT_EQ(watch_hits(0xFFFF0FF0ULL | 0xF, 0), 0u);
    EXPECT_EQ(watch_hits(0xFFFF0FF0ULL, set.dr7), 0u);
}

}  // namespace