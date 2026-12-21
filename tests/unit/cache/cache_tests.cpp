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
 * @file cache_tests.cpp
 * @brief Unit tests for the sector cache.
 */

#include <algorithm>
#include <cstring>
#include <map>
#include <random>
#include <vector>

#include <gtest/gtest.h>

#include "block/cache.h"

namespace
{

constexpr uint32_t kSector = 512;

using Sector = std::vector<uint8_t>;

/** Devices backed by maps, counting what reaches them. */
struct Backend
{
    std::map<std::pair<void *, uint64_t>, Sector> disk;
    int                                           reads       = 0;
    int                                           writes      = 0;
    bool                                          fail_writes = false;
    void                      *fail_device = nullptr;  ///< Writes to it fail, as to a protected disk.
    std::map<void *, uint32_t> generations;            ///< Each device's media generation now.
    void *taken_out = nullptr;  ///< A failed write to it finds its disk gone, as a media check does.

    static int read(void *context, void *device, uint64_t sector, void *data)
    {
        auto *self = static_cast<Backend *>(context);
        auto  it   = self->disk.find({device, sector});

        self->reads++;

        if(it == self->disk.end())
            std::memset(data, 0, kSector);
        else
            std::memcpy(data, it->second.data(), kSector);

        return 0;
    }

    static int write(void *context, void *device, uint64_t sector, const void *data)
    {
        auto *self = static_cast<Backend *>(context);

        if(self->fail_writes || device == self->fail_device)
        {
            if(device == self->taken_out) self->generations[device]++;

            return 5;
        }

        self->writes++;
        self->disk[{device, sector}] = Sector((const uint8_t *)data, (const uint8_t *)data + kSector);

        return 0;
    }

    static uint32_t generation(void *context, void *device)
    { return static_cast<Backend *>(context)->generations[device]; }
};

struct Fixture
{
    Backend                  backend;
    std::vector<cache_entry> entries;
    std::vector<uint8_t>     data;
    cache                    c{};

    /** With @p generations the cache asks the backend which media generation each device is at. */
    explicit Fixture(uint32_t count, bool generations = false) : entries(count), data(count * kSector)
    {
        cache_init(&c, {Backend::read, Backend::write, &backend, nullptr, generations ? Backend::generation : nullptr},
                   entries.data(), data.data(), count, kSector);
    }
};

Sector filled(uint8_t value) { return Sector(kSector, value); }

int   disk_a, disk_b;  // Their addresses identify two devices.
void *A = &disk_a, *B = &disk_b;

}  // namespace

TEST(Cache, ReadsAreCached)
{
    Fixture f(4);
    Sector  out(kSector);

    f.backend.disk[{A, 7}] = filled(0x77);

    ASSERT_EQ(cache_read(&f.c, A, 0, 7, kSector, out.data()), 0);
    EXPECT_EQ(out, filled(0x77));
    ASSERT_EQ(cache_read(&f.c, A, 0, 7, kSector, out.data()), 0);
    EXPECT_EQ(f.backend.reads, 1);
    EXPECT_EQ(f.c.hits, 1u);
    EXPECT_EQ(f.c.misses, 1u);
}

TEST(Cache, WritesAreDeferredUntilFlush)
{
    Fixture f(4);
    Sector  data = filled(0x42), out(kSector);

    ASSERT_EQ(cache_write(&f.c, A, 0, 3, kSector, data.data()), 0);
    EXPECT_EQ(f.backend.writes, 0);
    EXPECT_EQ(cache_dirty_count(&f.c), 1u);

    ASSERT_EQ(cache_read(&f.c, A, 0, 3, kSector, out.data()), 0);
    EXPECT_EQ(out, data) << "reads see the cached write";
    EXPECT_EQ(f.backend.reads, 0) << "a fully written sector is not read first";

    ASSERT_EQ(cache_flush(&f.c, NULL), 0);
    EXPECT_EQ(f.backend.writes, 1);
    EXPECT_EQ((f.backend.disk[{A, 3}]), data);
    EXPECT_EQ(cache_dirty_count(&f.c), 0u);
}

TEST(Cache, EvictsTheLeastRecentlyUsed)
{
    Fixture f(2);
    Sector  out(kSector);

    cache_read(&f.c, A, 0, 1, kSector, out.data());
    cache_read(&f.c, A, 0, 2, kSector, out.data());
    cache_read(&f.c, A, 0, 1, kSector, out.data());  // 1 is now newer than 2
    cache_read(&f.c, A, 0, 3, kSector, out.data());  // evicts 2
    EXPECT_EQ(f.backend.reads, 3);

    cache_read(&f.c, A, 0, 1, kSector, out.data());
    EXPECT_EQ(f.backend.reads, 3) << "1 stayed";
    cache_read(&f.c, A, 0, 2, kSector, out.data());
    EXPECT_EQ(f.backend.reads, 4) << "2 was evicted";
}

TEST(Cache, EvictionWritesDirtySectors)
{
    Fixture f(1);
    Sector  data = filled(9), out(kSector);

    cache_write(&f.c, A, 0, 5, kSector, data.data());
    ASSERT_EQ(cache_read(&f.c, A, 0, 6, kSector, out.data()), 0);
    EXPECT_EQ(f.backend.writes, 1);
    EXPECT_EQ((f.backend.disk[{A, 5}]), data);
}

TEST(Cache, FailedWriteBackKeepsTheData)
{
    Fixture f(1);
    Sector  data = filled(9), out(kSector);

    cache_write(&f.c, A, 0, 5, kSector, data.data());
    f.backend.fail_writes  = true;
    f.backend.disk[{A, 6}] = filled(6);
    EXPECT_EQ(cache_read(&f.c, A, 0, 6, kSector, out.data()), 0) << "read around the cache, which has no room";
    EXPECT_EQ(out, filled(6));
    EXPECT_FALSE(cache_peek(&f.c, A, 0, 6, kSector, out.data()));
    EXPECT_EQ(cache_flush(&f.c, NULL), 5);

    f.backend.fail_writes = false;
    ASSERT_EQ(cache_read(&f.c, A, 0, 5, kSector, out.data()), 0);
    EXPECT_EQ(out, data) << "the dirty sector survived";
    ASSERT_EQ(cache_flush(&f.c, NULL), 0);
    EXPECT_EQ((f.backend.disk[{A, 5}]), data);
}

TEST(Cache, DevicesAreSeparate)
{
    Fixture f(4);
    Sector  a = filled(1), b = filled(2), out(kSector);

    cache_write(&f.c, A, 0, 0, kSector, a.data());
    cache_write(&f.c, B, 0, 0, kSector, b.data());
    cache_read(&f.c, A, 0, 0, kSector, out.data());
    EXPECT_EQ(out, a);

    cache_flush(&f.c, B);
    EXPECT_EQ(f.backend.writes, 1) << "only B was flushed";
    EXPECT_EQ(cache_dirty_count(&f.c), 1u);
}

TEST(Cache, NewMediaGenerationDropsOldSectors)
{
    Fixture f(4);
    Sector  old = filled(1), out(kSector);

    f.backend.disk[{A, 0}] = filled(8);
    cache_write(&f.c, A, 0, 0, kSector, old.data());

    // The disk was changed: generation 1 must see the backend, and the dirty sector of generation 0 is lost.
    ASSERT_EQ(cache_read(&f.c, A, 1, 0, kSector, out.data()), 0);
    EXPECT_EQ(out, filled(8));
    EXPECT_EQ(f.c.lost, 1u);
    cache_flush(&f.c, NULL);
    EXPECT_EQ((f.backend.disk[{A, 0}]), filled(8)) << "nothing meant for the old disk was written";
}

TEST(Cache, InvalidateForgetsWithoutWriting)
{
    Fixture f(4);
    Sector  data = filled(3), out(kSector);

    cache_write(&f.c, A, 0, 1, kSector, data.data());
    cache_invalidate(&f.c, A);
    EXPECT_EQ(cache_dirty_count(&f.c), 0u);
    cache_flush(&f.c, NULL);
    EXPECT_EQ(f.backend.writes, 0);
}

TEST(Cache, RejectsOversizedSectors)
{
    Fixture f(2);
    Sector  big(kSector * 4);

    EXPECT_NE(cache_read(&f.c, A, 0, 0, kSector * 2, big.data()), 0);
    EXPECT_NE(cache_write(&f.c, A, 0, 0, kSector * 2, big.data()), 0);
}

TEST(Cache, RandomisedAgainstAModel)
{
    Fixture                                       f(8);
    std::map<std::pair<void *, uint64_t>, Sector> model;
    std::mt19937                                  random(4242);
    void                                         *devices[2] = {A, B};

    for(int step = 0; step < 20000; step++)
    {
        void    *device = devices[random() % 2];
        uint64_t sector = random() % 24;
        Sector   buffer(kSector);

        if(random() % 3 == 0)
        {
            buffer = filled((uint8_t)random());
            ASSERT_EQ(cache_write(&f.c, device, 0, sector, kSector, buffer.data()), 0);
            model[{device, sector}] = buffer;
        }
        else
        {
            ASSERT_EQ(cache_read(&f.c, device, 0, sector, kSector, buffer.data()), 0);

            auto   it       = model.find({device, sector});
            Sector expected = it == model.end() ? filled(0) : it->second;

            ASSERT_EQ(buffer, expected) << "step " << step;
        }

        if(step % 997 == 0) ASSERT_EQ(cache_flush(&f.c, NULL), 0);
    }

    ASSERT_EQ(cache_flush(&f.c, NULL), 0);

    for(auto &[key, sector] : model) ASSERT_EQ(f.backend.disk[key], sector);
}

TEST(Cache, PeekGivesOnlyWhatIsCached)
{
    Fixture f(4);
    Sector  data = filled(0x5A), out = filled(0);

    EXPECT_FALSE(cache_peek(&f.c, A, 0, 9, kSector, out.data()));
    EXPECT_EQ(out, filled(0)) << "nothing copied";
    EXPECT_EQ(f.backend.reads, 0) << "and nothing read";

    cache_write(&f.c, A, 0, 9, kSector, data.data());
    EXPECT_TRUE(cache_peek(&f.c, A, 0, 9, kSector, out.data()));
    EXPECT_EQ(out, data);
    EXPECT_FALSE(cache_peek(&f.c, A, 1, 9, kSector, out.data())) << "another generation of the media";
}

TEST(Cache, WrittenAroundTheCacheUpdatesItsCopy)
{
    Fixture f(4);
    Sector  old_data = filled(0x11), new_data = filled(0x22), out(kSector);

    cache_write(&f.c, A, 0, 4, kSector, old_data.data());
    ASSERT_EQ(cache_dirty_count(&f.c), 1u);

    // The device took the new data straight; the cache keeps it, clean.
    f.backend.disk[{A, 4}] = new_data;
    cache_written(&f.c, A, 0, 4, kSector, new_data.data());
    EXPECT_EQ(cache_dirty_count(&f.c), 0u) << "the old data is never written over the new";
    ASSERT_EQ(cache_read(&f.c, A, 0, 4, kSector, out.data()), 0);
    EXPECT_EQ(out, new_data);

    // A sector not cached stays not cached.
    cache_written(&f.c, A, 0, 5, kSector, new_data.data());
    EXPECT_FALSE(cache_peek(&f.c, A, 0, 5, kSector, out.data()));
}

TEST(Cache, GetGivesWhatIsCachedAndKeepsItRecent)
{
    Fixture f(2);
    Sector  out = filled(0);

    EXPECT_FALSE(cache_get(&f.c, A, 0, 1, kSector, out.data()));
    EXPECT_EQ(f.backend.reads, 0) << "nothing read";

    cache_write(&f.c, A, 0, 1, kSector, filled(0x11).data());
    cache_write(&f.c, A, 0, 2, kSector, filled(0x22).data());
    EXPECT_TRUE(cache_get(&f.c, A, 0, 1, kSector, out.data()));
    EXPECT_EQ(out, filled(0x11));
    EXPECT_EQ(f.c.hits, 1u);

    // Sector 1 was used last, so sector 2 makes room.
    cache_write(&f.c, A, 0, 3, kSector, filled(0x33).data());
    EXPECT_TRUE(cache_peek(&f.c, A, 0, 1, kSector, out.data()));
    EXPECT_FALSE(cache_peek(&f.c, A, 0, 2, kSector, out.data()));
}

TEST(Cache, FillKeepsSectorsReadAroundTheCache)
{
    Fixture f(2);
    Sector  out(kSector);

    ASSERT_EQ(cache_fill(&f.c, A, 0, 5, kSector, filled(0x55).data()), 0);
    EXPECT_EQ(cache_dirty_count(&f.c), 0u) << "it is the disk's, not to be written";
    ASSERT_EQ(cache_read(&f.c, A, 0, 5, kSector, out.data()), 0);
    EXPECT_EQ(out, filled(0x55));
    EXPECT_EQ(f.backend.reads, 0);

    // What the cache holds already is newer than what was read.
    cache_write(&f.c, A, 0, 6, kSector, filled(0x66).data());
    ASSERT_EQ(cache_fill(&f.c, A, 0, 6, kSector, filled(0x99).data()), 0);
    EXPECT_TRUE(cache_peek(&f.c, A, 0, 6, kSector, out.data()));
    EXPECT_EQ(out, filled(0x66));
    EXPECT_EQ(cache_dirty_count(&f.c), 1u);

    // Making room writes the dirty sector it replaces.
    ASSERT_EQ(cache_fill(&f.c, A, 0, 7, kSector, filled(0x77).data()), 0);
    ASSERT_EQ(cache_fill(&f.c, A, 0, 8, kSector, filled(0x88).data()), 0);
    EXPECT_EQ(f.backend.writes, 1);
    EXPECT_EQ((f.backend.disk[{A, 6}]), filled(0x66));
    EXPECT_EQ(cache_dirty_count(&f.c), 0u);

    f.backend.fail_writes = true;
    cache_write(&f.c, A, 0, 9, kSector, filled(0x99).data());
    cache_write(&f.c, A, 0, 10, kSector, filled(0xAA).data());
    EXPECT_NE(cache_fill(&f.c, A, 0, 11, kSector, filled(0xBB).data()), 0) << "no room can be made";
    EXPECT_EQ(cache_dirty_count(&f.c), 2u);
}

TEST(Cache, CountsDirtySectors)
{
    Fixture f(4);

    cache_write(&f.c, A, 0, 1, kSector, filled(1).data());
    cache_write(&f.c, A, 0, 1, kSector, filled(2).data());
    cache_write(&f.c, B, 0, 1, kSector, filled(3).data());
    EXPECT_EQ(cache_dirty_count(&f.c), 2u);

    cache_invalidate(&f.c, B);
    EXPECT_EQ(cache_dirty_count(&f.c), 1u);
    ASSERT_EQ(cache_flush(&f.c, nullptr), 0);
    EXPECT_EQ(cache_dirty_count(&f.c), 0u);
}

TEST(Cache, SpreadsSectorsOverEveryBucket)
{
    // A disk's sectors in a row, as many as the buckets: chains stay short only when most buckets are used.
    Fixture  f(CACHE_HASH_BUCKETS);
    uint32_t used = 0;

    for(uint64_t s = 0; s < CACHE_HASH_BUCKETS; s++) ASSERT_EQ(cache_fill(&f.c, A, 0, s, kSector, filled(1).data()), 0);

    for(cache_entry *bucket : f.c.buckets) used += bucket != nullptr;

    EXPECT_GT(used, CACHE_HASH_BUCKETS / 2u);
}

TEST(Cache, FlushWritesNeighboursTogether)
{
    // A backend that takes runs: what it was given, and in how many transfers.
    struct Runs
    {
        Backend backend;
        int     transfers = 0;
        size_t  longest   = 0;

        static int run(void *context, void *device, uint64_t sector, uint32_t count, const uint8_t *const *data)
        {
            auto *self = static_cast<Runs *>(context);

            self->transfers++;
            self->longest = std::max<size_t>(self->longest, count);

            for(uint32_t i = 0; i < count; i++)
                if(int error = Backend::write(&self->backend, device, sector + i, data[i])) return error;

            return 0;
        }

        static int one(void *context, void *device, uint64_t sector, const void *data)
        {
            auto *self = static_cast<Runs *>(context);

            self->transfers++;
            return Backend::write(&self->backend, device, sector, data);
        }
    } runs;

    constexpr uint32_t       kCount = 256;
    std::vector<cache_entry> entries(kCount);
    std::vector<uint8_t>     data(kCount * kSector);
    cache                    c{};

    cache_init(&c, {Backend::read, Runs::one, &runs, Runs::run}, entries.data(), data.data(), kCount, kSector);

    // Three runs on A, written out of order, one of them longer than a transfer takes; a sector alone; one on B.
    for(uint64_t s : {12, 10, 11, 13}) cache_write(&c, A, 0, s, kSector, filled((uint8_t)s).data());
    for(uint64_t s = 299; s >= 200; s--) cache_write(&c, A, 0, s, kSector, filled((uint8_t)s).data());
    for(uint64_t s : {0, 1}) cache_write(&c, A, 0, s, kSector, filled((uint8_t)(s + 1)).data());
    cache_write(&c, A, 0, 50, kSector, filled(50).data());
    cache_write(&c, B, 0, 11, kSector, filled(0xBB).data());

    ASSERT_EQ(cache_dirty_count(&c), 108u);
    ASSERT_EQ(cache_flush(&c, A), 0);
    EXPECT_EQ(cache_dirty_count(&c), 1u) << "B's sector waits";
    EXPECT_EQ(runs.transfers, 5) << "10-13, 200-263 and 264-299, 0-1, and 50";
    EXPECT_EQ(runs.longest, (size_t)CACHE_RUN_SECTORS);
    EXPECT_EQ(c.writes, 107u);

    for(uint64_t s = 200; s < 300; s++) ASSERT_EQ((runs.backend.disk[{A, s}]), filled((uint8_t)s)) << s;

    EXPECT_EQ((runs.backend.disk[{A, 12}]), filled(12));
    EXPECT_EQ((runs.backend.disk[{A, 1}]), filled(2));
    EXPECT_EQ(runs.backend.disk.count({B, 11}), 0u);

    // A run that fails keeps its sectors to be written again.
    cache_write(&c, A, 0, 20, kSector, filled(20).data());
    cache_write(&c, A, 0, 21, kSector, filled(21).data());
    runs.backend.fail_writes = true;
    EXPECT_NE(cache_flush(&c, A), 0);
    EXPECT_EQ(cache_dirty_count(&c), 3u);
    runs.backend.fail_writes = false;
    EXPECT_EQ(cache_flush(&c, nullptr), 0);
    EXPECT_EQ(cache_dirty_count(&c), 0u);
    EXPECT_EQ((runs.backend.disk[{A, 21}]), filled(21));
    EXPECT_EQ((runs.backend.disk[{B, 11}]), filled(0xBB));
}

TEST(Cache, AFailingSectorDoesNotStopAnotherDevice)
{
    // A's sector cannot be written, as on a write-protected diskette; B's transfers make room past it.
    Fixture f(2);
    Sector  out(kSector);

    f.backend.fail_device = A;
    ASSERT_EQ(cache_write(&f.c, A, 0, 1, kSector, filled(0xA1).data()), 0);
    ASSERT_EQ(cache_write(&f.c, B, 0, 1, kSector, filled(0xB1).data()), 0);
    ASSERT_EQ(cache_write(&f.c, B, 0, 2, kSector, filled(0xB2).data()), 0) << "A's sector is skipped, B's written";
    EXPECT_EQ((f.backend.disk[{B, 1}]), filled(0xB1));
    ASSERT_EQ(cache_read(&f.c, B, 0, 3, kSector, out.data()), 0);
    ASSERT_EQ(cache_read(&f.c, B, 0, 4, kSector, out.data()), 0);
    EXPECT_EQ((f.backend.disk[{B, 2}]), filled(0xB2));

    // A's sector still waits, and its own flush reports it.
    EXPECT_TRUE(cache_peek(&f.c, A, 0, 1, kSector, out.data()));
    EXPECT_EQ(out, filled(0xA1));
    EXPECT_EQ(cache_dirty_count(&f.c), 1u);
    EXPECT_EQ(cache_flush(&f.c, B), 0);
    EXPECT_EQ(cache_flush(&f.c, A), 5);
}

TEST(Cache, WithoutRoomTransfersGoAroundTheCache)
{
    // Every entry holds a sector of A that cannot be written: B's transfers go to the backend, and succeed.
    Fixture f(2);
    Sector  out(kSector);

    cache_write(&f.c, A, 0, 1, kSector, filled(1).data());
    cache_write(&f.c, A, 0, 2, kSector, filled(2).data());
    f.backend.fail_device = A;

    ASSERT_EQ(cache_write(&f.c, B, 0, 7, kSector, filled(0x77).data()), 0);
    EXPECT_EQ((f.backend.disk[{B, 7}]), filled(0x77));
    f.backend.disk[{B, 8}] = filled(0x88);
    ASSERT_EQ(cache_read(&f.c, B, 0, 8, kSector, out.data()), 0);
    EXPECT_EQ(out, filled(0x88));
    EXPECT_EQ(cache_dirty_count(&f.c), 2u);

    // A's own transfer fails with A's own error.
    EXPECT_EQ(cache_write(&f.c, A, 0, 3, kSector, filled(3).data()), 5);

    f.backend.fail_device = nullptr;
    ASSERT_EQ(cache_flush(&f.c, nullptr), 0);
    EXPECT_EQ((f.backend.disk[{A, 1}]), filled(1));
    EXPECT_EQ((f.backend.disk[{A, 2}]), filled(2));
}

TEST(Cache, ChangedMediaDropsDirtySectors)
{
    Fixture f(1, true);
    Sector  out(kSector);

    // The diskette was changed after the sector was written: making room drops it rather than writing it.
    cache_write(&f.c, A, 0, 1, kSector, filled(1).data());
    f.backend.generations[A] = 1;
    ASSERT_EQ(cache_read(&f.c, B, 0, 0, kSector, out.data()), 0);
    EXPECT_EQ(f.backend.writes, 0);
    EXPECT_EQ(f.c.lost, 1u);

    // A flush drops it too.
    cache_write(&f.c, A, 1, 2, kSector, filled(2).data());
    f.backend.generations[A] = 2;
    EXPECT_EQ(cache_flush(&f.c, nullptr), 0);
    EXPECT_EQ(f.backend.writes, 0);
    EXPECT_EQ(f.c.lost, 2u);
    EXPECT_EQ(cache_dirty_count(&f.c), 0u);
}

TEST(Cache, MediaTakenOutAsItIsWrittenDropsTheSector)
{
    // The write fails and the media check it makes finds the disk gone: the sector is not kept forever.
    Fixture f(1, true);
    Sector  out(kSector);

    cache_write(&f.c, A, 0, 1, kSector, filled(1).data());
    f.backend.fail_device = A;
    f.backend.taken_out   = A;
    ASSERT_EQ(cache_read(&f.c, B, 0, 0, kSector, out.data()), 0);
    EXPECT_EQ(f.c.lost, 1u);
    EXPECT_EQ(cache_dirty_count(&f.c), 0u);
    EXPECT_TRUE(cache_peek(&f.c, B, 0, 0, kSector, out.data())) << "B's sector took the entry";

    cache_write(&f.c, A, 1, 1, kSector, filled(1).data());
    EXPECT_EQ(cache_flush(&f.c, A), 0);
    EXPECT_EQ(f.c.lost, 2u);
}