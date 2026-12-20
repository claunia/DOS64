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
 * @file locks_tests.cpp
 * @brief Tests of record locking: who may lock, unlock, read and write which ranges.
 */

extern "C"
{
#include "proc/locks.h"
}

#include <gtest/gtest.h>

namespace
{
int volume, entry_a, entry_b;

const lock_file file  = {&volume, 2, 64};
const lock_file other = {&volume, 2, 96};

const lock_owner a       = {&entry_a, 1};
const lock_owner b       = {&entry_b, 2};
const lock_owner a_child = {&entry_a, 3};  // A's entry, inherited by a child

class Locks : public ::testing::Test
{
protected:
    void SetUp() override { locks_reset(); }
};
}  // namespace

TEST_F(Locks, RangesMayNotOverlap)
{
    ASSERT_EQ(locks_add(&file, a, 100, 50), LOCK_OK);
    EXPECT_EQ(locks_add(&file, b, 149, 10), LOCK_VIOLATION);
    EXPECT_EQ(locks_add(&file, a, 90, 11), LOCK_VIOLATION);  // not even the owner's own
    EXPECT_EQ(locks_add(&file, b, 150, 10), LOCK_OK);
    EXPECT_EQ(locks_add(&file, b, 90, 10), LOCK_OK);
    EXPECT_EQ(locks_add(&other, b, 100, 50), LOCK_OK);  // another file
}

TEST_F(Locks, OthersMayNotReadOrWriteALockedRange)
{
    ASSERT_EQ(locks_add(&file, a, 100, 50), LOCK_OK);
    EXPECT_TRUE(locks_allow(&file, a, 0, 1000));
    EXPECT_FALSE(locks_allow(&file, b, 0, 101));
    EXPECT_TRUE(locks_allow(&file, b, 0, 100));
    EXPECT_TRUE(locks_allow(&file, b, 150, 100));
    EXPECT_FALSE(locks_allow(&file, a_child, 120, 1));  // a child's inherited handle does not own its parent's locks
    EXPECT_TRUE(locks_allow(&other, b, 0, 1000));
}

TEST_F(Locks, UnlockNamesALockExactly)
{
    ASSERT_EQ(locks_add(&file, a, 100, 50), LOCK_OK);
    EXPECT_EQ(locks_remove(&file, a, 100, 49), LOCK_VIOLATION);
    EXPECT_EQ(locks_remove(&file, b, 100, 50), LOCK_VIOLATION);
    EXPECT_EQ(locks_remove(&file, a, 100, 50), LOCK_OK);
    EXPECT_EQ(locks_remove(&file, a, 100, 50), LOCK_VIOLATION);
    EXPECT_TRUE(locks_allow(&file, b, 0, 1000));
}

TEST_F(Locks, EmptyRangesLockNothing)
{
    ASSERT_EQ(locks_add(&file, a, 100, 0), LOCK_OK);
    EXPECT_TRUE(locks_allow(&file, b, 100, 1));
    EXPECT_EQ(locks_add(&file, b, 100, 10), LOCK_OK);
    EXPECT_EQ(locks_remove(&file, a, 100, 0), LOCK_OK);
}

TEST_F(Locks, RangesToTheEndOfWhat64BitsCount)
{
    ASSERT_EQ(locks_add(&file, a, UINT64_MAX - 10, UINT64_MAX), LOCK_OK);
    EXPECT_FALSE(locks_allow(&file, b, UINT64_MAX, 1));
    EXPECT_TRUE(locks_allow(&file, b, 0, UINT64_MAX - 10));
}

TEST_F(Locks, ClosingDropsTheOwnersLocks)
{
    ASSERT_EQ(locks_add(&file, a, 0, 10), LOCK_OK);
    ASSERT_EQ(locks_add(&file, a_child, 10, 10), LOCK_OK);
    ASSERT_EQ(locks_add(&file, b, 20, 10), LOCK_OK);
    locks_drop(a);
    EXPECT_TRUE(locks_allow(&file, b, 0, 10));
    EXPECT_FALSE(locks_allow(&file, b, 10, 10));
    locks_drop_entry(&entry_a);
    EXPECT_TRUE(locks_allow(&file, b, 10, 10));
    EXPECT_FALSE(locks_allow(&file, a, 20, 10));
}

TEST_F(Locks, AnOwnersRangesAreFound)
{
    ASSERT_EQ(locks_add(&file, a, 0, 10), LOCK_OK);
    ASSERT_EQ(locks_add(&file, b, 10, 10), LOCK_OK);
    ASSERT_EQ(locks_add(&other, a, 40, 5), LOCK_OK);

    unsigned at = 0, found = 0;
    uint64_t start, length, sum = 0;

    while(locks_next(a, &at, &start, &length))
    {
        found++;
        sum += start + length;
    }

    EXPECT_EQ(found, 2u);
    EXPECT_EQ(sum, 55u);
    at = 0;
    EXPECT_FALSE(locks_next(a_child, &at, &start, &length));
}

TEST_F(Locks, TheTableFills)
{
    for(unsigned i = 0; i < LOCKS_MAX; i++) ASSERT_EQ(locks_add(&file, a, i * 2, 1), LOCK_OK);
    EXPECT_EQ(locks_add(&file, a, LOCKS_MAX * 2, 1), LOCK_FULL);
    ASSERT_EQ(locks_remove(&file, a, 0, 1), LOCK_OK);
    EXPECT_EQ(locks_add(&file, a, LOCKS_MAX * 2, 1), LOCK_OK);
}