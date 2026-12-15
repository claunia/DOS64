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
 * @file heap_tests.cpp
 * @brief Unit tests for the heap.
 */

#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <set>
#include <vector>

#include <gtest/gtest.h>

#include <mm/heap.h>

namespace
{

/** Page provider backed by aligned_alloc, tracking what is outstanding. */
struct Pages
{
    std::map<void *, size_t> outstanding;

    static void *allocate(void *context, size_t pages)
    {
        auto *self = static_cast<Pages *>(context);
        void *p    = std::aligned_alloc(HEAP_PAGE_SIZE, pages * HEAP_PAGE_SIZE);

        self->outstanding[p] = pages;

        return p;
    }

    static void release(void *context, void *pages, size_t count)
    {
        auto *self = static_cast<Pages *>(context);
        auto  it   = self->outstanding.find(pages);

        ASSERT_NE(it, self->outstanding.end());
        ASSERT_EQ(it->second, count);
        self->outstanding.erase(it);
        std::free(pages);
    }
};

struct Heap
{
    Pages pages;
    heap  h{};

    Heap() { heap_init(&h, {Pages::allocate, Pages::release, &pages}); }
};

}  // namespace

TEST(Heap, ZeroSizeReturnsNull)
{
    Heap t;

    EXPECT_EQ(heap_allocate(&t.h, 0), nullptr);
    EXPECT_TRUE(heap_free(&t.h, nullptr));
}

TEST(Heap, SmallAllocationsAreAlignedAndSized)
{
    Heap t;

    for(size_t size : {1, 15, 16, 17, 100, 512, 513, 1024})
    {
        void *p = heap_allocate(&t.h, size);

        ASSERT_NE(p, nullptr);
        EXPECT_EQ((uintptr_t)p % 16, 0u);
        EXPECT_GE(heap_usable_size(&t.h, p), size);
        std::memset(p, 0xAB, size);
        EXPECT_TRUE(heap_free(&t.h, p));
    }
}

TEST(Heap, LargeAllocationsGetTheirOwnPages)
{
    Heap  t;
    void *p = heap_allocate(&t.h, 10000);

    ASSERT_NE(p, nullptr);
    EXPECT_EQ((uintptr_t)p % 16, 0u);
    EXPECT_GE(heap_usable_size(&t.h, p), 10000u);
    EXPECT_EQ(t.h.pages_in_use, 3u);
    std::memset(p, 0xCD, 10000);
    EXPECT_TRUE(heap_free(&t.h, p));
    EXPECT_EQ(t.h.pages_in_use, 0u);
    EXPECT_TRUE(t.pages.outstanding.empty());
}

TEST(Heap, ObjectsDoNotOverlap)
{
    Heap                t;
    std::vector<char *> blocks;

    for(int i = 0; i < 1000; i++)
    {
        auto *p = static_cast<char *>(heap_allocate(&t.h, 48));

        ASSERT_NE(p, nullptr);
        std::memset(p, i & 0xFF, 48);
        blocks.push_back(p);
    }

    for(int i = 0; i < 1000; i++)
        for(int j = 0; j < 48; j++) ASSERT_EQ((unsigned char)blocks[i][j], (unsigned)(i & 0xFF));

    for(char *p : blocks) EXPECT_TRUE(heap_free(&t.h, p));

    EXPECT_EQ(t.h.bytes_in_use, 0u);
    EXPECT_EQ(t.h.pages_in_use, 1u) << "one empty slab is kept per class";
}

TEST(Heap, ZeroedAllocationIsZero)
{
    Heap  t;
    void *dirty = heap_allocate(&t.h, 64);

    std::memset(dirty, 0xFF, 64);
    heap_free(&t.h, dirty);

    auto *p = static_cast<unsigned char *>(heap_allocate_zeroed(&t.h, 64));

    for(int i = 0; i < 64; i++) EXPECT_EQ(p[i], 0);
}

TEST(Heap, DetectsDoubleAndForeignFrees)
{
    Heap  t;
    void *small = heap_allocate(&t.h, 32);
    void *large = heap_allocate(&t.h, 5000);
    void *keep  = heap_allocate(&t.h, 32);  // Keeps the slab alive after the first free.

    EXPECT_TRUE(heap_free(&t.h, small));
    EXPECT_FALSE(heap_free(&t.h, small));
    EXPECT_FALSE(heap_free(&t.h, (char *)keep + 8)) << "not the start of an object";
    EXPECT_FALSE(heap_free(&t.h, (char *)large + 16)) << "not the start of a large allocation";
    EXPECT_TRUE(heap_free(&t.h, large));
    EXPECT_TRUE(heap_free(&t.h, keep));
}

TEST(Heap, FailsWhenTheProviderIsEmpty)
{
    heap h;

    heap_init(&h, {[](void *, size_t) -> void * { return nullptr; }, [](void *, void *, size_t) {}, nullptr});

    EXPECT_EQ(heap_allocate(&h, 32), nullptr);
    EXPECT_EQ(heap_allocate(&h, 50000), nullptr);
}

TEST(Heap, RandomisedChurnReturnsEverything)
{
    Heap                                               t;
    std::mt19937                                       random(1985);
    std::map<void *, std::pair<size_t, unsigned char>> live;

    for(int step = 0; step < 20000; step++)
    {
        if(live.empty() || random() % 2)
        {
            size_t size = random() % 4 ? 1 + random() % 1024 : 1025 + random() % 20000;
            auto  *p    = static_cast<unsigned char *>(heap_allocate(&t.h, size));

            ASSERT_NE(p, nullptr);
            ASSERT_EQ(live.count(p), 0u) << "pointer handed out twice";

            unsigned char fill = step & 0xFF;

            std::memset(p, fill, size);
            live[p] = {size, fill};
        }
        else
        {
            auto it = live.begin();

            std::advance(it, random() % live.size());

            auto *p = static_cast<unsigned char *>(it->first);

            for(size_t i = 0; i < it->second.first; i++) ASSERT_EQ(p[i], it->second.second) << "memory was overwritten";

            ASSERT_TRUE(heap_free(&t.h, p));
            live.erase(it);
        }
    }

    for(auto &[p, info] : live) ASSERT_TRUE(heap_free(&t.h, p));

    EXPECT_EQ(t.h.bytes_in_use, 0u);
    EXPECT_LE(t.h.pages_in_use, (size_t)HEAP_CLASSES);
}