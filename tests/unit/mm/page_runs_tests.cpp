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
 * @file page_runs_tests.cpp
 * @brief Unit tests for the page run allocator.
 */

#include <algorithm>
#include <random>
#include <vector>

#include <gtest/gtest.h>

#include "mm/page_runs.h"

namespace
{

constexpr uint64_t kPage = PAGE_RUNS_PAGE_SIZE;
constexpr uint64_t kMiB  = 1024 * 1024;

struct Runs
{
    std::vector<page_run> storage;
    page_run_set          set{};

    explicit Runs(uint32_t capacity = 16) : storage(capacity) { page_runs_init(&set, storage.data(), capacity); }

    std::vector<std::pair<uint64_t, uint64_t>> list() const
    {
        std::vector<std::pair<uint64_t, uint64_t>> out;

        for(uint32_t i = 0; i < set.count; i++) out.emplace_back(set.runs[i].base, set.runs[i].pages);

        return out;
    }
};

using List = std::vector<std::pair<uint64_t, uint64_t>>;

}  // namespace

TEST(PageRuns, AddKeepsRunsSortedAndMerged)
{
    Runs r;

    ASSERT_TRUE(page_runs_add(&r.set, 0x10000, 4));
    ASSERT_TRUE(page_runs_add(&r.set, 0x2000, 2));
    ASSERT_TRUE(page_runs_add(&r.set, 0x40000, 1));
    EXPECT_EQ(r.list(), (List{
                            { 0x2000, 2},
                            {0x10000, 4},
                            {0x40000, 1}
    }));

    ASSERT_TRUE(page_runs_add(&r.set, 0x4000, 0xC));  // Joins the first two runs.
    EXPECT_EQ(r.list(), (List{
                            { 0x2000, 0x12},
                            {0x40000,    1}
    }));

    ASSERT_TRUE(page_runs_add(&r.set, 0x3F000, 1));  // Joins the next run from below.
    EXPECT_EQ(r.list(), (List{
                            { 0x2000, 0x12},
                            {0x3F000,    2}
    }));
    EXPECT_EQ(r.set.free_pages, 0x14u);
}

TEST(PageRuns, AddRejectsOverlapsAndMisalignment)
{
    Runs r;

    ASSERT_TRUE(page_runs_add(&r.set, 0x10000, 4));
    EXPECT_FALSE(page_runs_add(&r.set, 0x12000, 4));
    EXPECT_FALSE(page_runs_add(&r.set, 0xF000, 2));
    EXPECT_FALSE(page_runs_add(&r.set, 0x20001, 1));
    EXPECT_EQ(r.list(), (List{
                            {0x10000, 4}
    }));
    EXPECT_TRUE(page_runs_add(&r.set, 0x20000, 0)) << "adding nothing succeeds";
}

TEST(PageRuns, AddFailsWhenFull)
{
    Runs r(2);

    ASSERT_TRUE(page_runs_add(&r.set, 0x1000, 1));
    ASSERT_TRUE(page_runs_add(&r.set, 0x3000, 1));
    EXPECT_FALSE(page_runs_add(&r.set, 0x5000, 1));
    EXPECT_TRUE(page_runs_add(&r.set, 0x2000, 1)) << "merging needs no slot";
    EXPECT_EQ(r.list(), (List{
                            {0x1000, 3}
    }));
}

TEST(PageRuns, AllocatesLowestFitFirst)
{
    Runs     r;
    uint64_t base;

    page_runs_add(&r.set, 0x1000, 2);
    page_runs_add(&r.set, 0x10000, 8);

    ASSERT_TRUE(page_runs_allocate(&r.set, 3, kPage, 0, &base));
    EXPECT_EQ(base, 0x10000u);
    ASSERT_TRUE(page_runs_allocate(&r.set, 2, kPage, 0, &base));
    EXPECT_EQ(base, 0x1000u);
    EXPECT_EQ(r.list(), (List{
                            {0x13000, 5}
    }));
    EXPECT_EQ(r.set.free_pages, 5u);
}

TEST(PageRuns, AllocatesAlignedSplittingTheRun)
{
    Runs     r;
    uint64_t base;

    page_runs_add(&r.set, 0x1000, 1024);

    ASSERT_TRUE(page_runs_allocate(&r.set, 512, 2 * kMiB, 0, &base));
    EXPECT_EQ(base, 2 * kMiB);
    EXPECT_EQ(r.list(), (List{
                            {  0x1000, 511},
                            {4 * kMiB,   1}
    }));
}

TEST(PageRuns, RespectsTheLimit)
{
    Runs     r;
    uint64_t base;

    page_runs_add(&r.set, 0x100000, 16);

    EXPECT_FALSE(page_runs_allocate(&r.set, 16, kPage, 0x10F000, &base));
    ASSERT_TRUE(page_runs_allocate(&r.set, 15, kPage, 0x10F000, &base));
    EXPECT_EQ(base, 0x100000u);
    EXPECT_FALSE(page_runs_allocate(&r.set, 1, kPage, 0x100000, &base));
}

TEST(PageRuns, SplitWithoutASlotFailsCleanly)
{
    Runs     r(1);
    uint64_t base;

    page_runs_add(&r.set, 0x1000, 1024);

    EXPECT_FALSE(page_runs_allocate(&r.set, 1, 2 * kMiB, 0, &base));
    EXPECT_EQ(r.list(), (List{
                            {0x1000, 1024}
    }));
    ASSERT_TRUE(page_runs_allocate(&r.set, 1, kPage, 0, &base)) << "taking from the start needs no split";
    EXPECT_EQ(base, 0x1000u);
}

TEST(PageRuns, RejectsBadRequests)
{
    Runs     r;
    uint64_t base;

    page_runs_add(&r.set, 0x1000, 4);

    EXPECT_FALSE(page_runs_allocate(&r.set, 0, kPage, 0, &base));
    EXPECT_FALSE(page_runs_allocate(&r.set, 1, 3 * kPage, 0, &base));
    EXPECT_FALSE(page_runs_allocate(&r.set, 1, 512, 0, &base));
    EXPECT_FALSE(page_runs_allocate(&r.set, 5, kPage, 0, &base));
}

TEST(PageRuns, RemoveCutsAcrossRuns)
{
    Runs r;

    page_runs_add(&r.set, 0x1000, 4);   // 0x1000-0x5000
    page_runs_add(&r.set, 0x8000, 4);   // 0x8000-0xC000
    page_runs_add(&r.set, 0x20000, 4);  // 0x20000-0x24000

    ASSERT_TRUE(page_runs_remove(&r.set, 0x3000, 7));  // 0x3000-0xA000
    EXPECT_EQ(r.list(), (List{
                            { 0x1000, 2},
                            { 0xA000, 2},
                            {0x20000, 4}
    }));

    ASSERT_TRUE(page_runs_remove(&r.set, 0x21000, 1));  // Splits a run.
    EXPECT_EQ(r.list(), (List{
                            { 0x1000, 2},
                            { 0xA000, 2},
                            {0x20000, 1},
                            {0x22000, 2}
    }));

    ASSERT_TRUE(page_runs_remove(&r.set, 0, 0x100));  // Everything.
    EXPECT_TRUE(r.list().empty());
    EXPECT_EQ(r.set.free_pages, 0u);
}

TEST(PageRuns, RemoveWithoutASlotFailsCleanly)
{
    Runs r(1);

    page_runs_add(&r.set, 0x1000, 8);

    EXPECT_FALSE(page_runs_remove(&r.set, 0x3000, 1));
    EXPECT_EQ(r.list(), (List{
                            {0x1000, 8}
    }));
}

TEST(PageRuns, RandomisedAgainstABitmap)
{
    constexpr uint64_t                         kPages = 4096;
    Runs                                       r(4096);
    std::vector<bool>                          free(kPages, false);
    std::mt19937_64                            random(64);
    std::vector<std::pair<uint64_t, uint64_t>> allocated;

    page_runs_add(&r.set, 0, kPages);
    std::fill(free.begin(), free.end(), true);

    for(int step = 0; step < 20000; step++)
    {
        if(allocated.empty() || random() % 3)
        {
            uint64_t pages     = 1 + random() % 16;
            uint64_t alignment = kPage << (random() % 4);
            uint64_t base;

            if(page_runs_allocate(&r.set, pages, alignment, 0, &base))
            {
                ASSERT_EQ(base % alignment, 0u);

                for(uint64_t p = 0; p < pages; p++)
                {
                    ASSERT_TRUE(free[base / kPage + p]) << "page handed out twice";
                    free[base / kPage + p] = false;
                }

                allocated.emplace_back(base, pages);
            }
        }
        else
        {
            size_t index       = random() % allocated.size();
            auto [base, pages] = allocated[index];

            ASSERT_TRUE(page_runs_add(&r.set, base, pages));

            for(uint64_t p = 0; p < pages; p++) free[base / kPage + p] = true;

            allocated.erase(allocated.begin() + index);
        }

        uint64_t free_count = std::count(free.begin(), free.end(), true);

        ASSERT_EQ(r.set.free_pages, free_count);
    }

    // Runs must describe the bitmap exactly: sorted, not touching, covering only free pages.
    for(uint32_t i = 0; i < r.set.count; i++)
    {
        if(i > 0) ASSERT_LT(r.set.runs[i - 1].base + r.set.runs[i - 1].pages * kPage, r.set.runs[i].base);

        for(uint64_t p = 0; p < r.set.runs[i].pages; p++) ASSERT_TRUE(free[r.set.runs[i].base / kPage + p]);
    }
}