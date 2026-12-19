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
 * @brief Tests of SETUP's write cache: what is read is what was written, and the writes reach the disk in long runs.
 */

#include <random>

#include "cache.h"
#include "disk.h"

TEST(SetupCache, RunsOfWrites)
{
    Disk         disk(4);
    write_cache *cache = cache_open(Image::read, Image::write, &disk.image, 512, 2 * 1024 * 1024);

    ASSERT_NE(cache, nullptr);

    // A cluster at a time, and a FAT sector written again after each, as lib/fs does.
    std::vector<uint8_t> sector(512);

    for(uint32_t i = 0; i < 1024; i++)
    {
        std::fill(sector.begin(), sector.end(), (uint8_t)i);
        ASSERT_TRUE(cache_write(cache, 100 + i, 1, sector.data()));
        sector[0] = 0xFA;
        sector[1] = (uint8_t)i;
        ASSERT_TRUE(cache_write(cache, 10, 1, sector.data()));
    }

    EXPECT_EQ(disk.image.writes, 0);

    // Read back from the cache, before anything is written.
    std::vector<uint8_t> read(512 * 3);

    ASSERT_TRUE(cache_read(cache, 9, 3, read.data()));
    EXPECT_EQ(read[0], 0);
    EXPECT_EQ(read[512], 0xFA);
    EXPECT_EQ(read[513], (uint8_t)1023);
    EXPECT_EQ(read[1024], 0);

    ASSERT_TRUE(cache_flush(cache));
    // The FAT's sector, then the 1024 sectors in one run.
    EXPECT_EQ(disk.image.writes, 2);
    EXPECT_EQ(disk.image.bytes[10 * 512 + 1], (uint8_t)1023);
    EXPECT_EQ(disk.image.bytes[(100 + 77) * 512], 77);
    cache_close(cache);
}

TEST(SetupCache, SameAsTheDisk)
{
    // A small cache, that fills and is written often, and writes long and short in any order.
    Disk         reference(2), disk(2);
    write_cache *cache = cache_open(Image::read, Image::write, &disk.image, 512, 64 * 512);
    std::mt19937 random(42);

    ASSERT_NE(cache, nullptr);

    for(int step = 0; step < 4000; step++)
    {
        uint32_t count  = random() % 4 == 0 ? 512 + random() % 1024 : 1 + random() % 9;
        uint64_t sector = random() % (reference.sectors() - count);

        std::vector<uint8_t> data((size_t)count * 512);

        if(random() % 3)
        {
            for(auto &b : data) b = (uint8_t)random();

            ASSERT_TRUE(cache_write(cache, sector, count, data.data()));
            Image::write(&reference.image, sector, count, data.data());
        }
        else
        {
            std::vector<uint8_t> expected(data.size());

            ASSERT_TRUE(cache_read(cache, sector, count, data.data()));
            Image::read(&reference.image, sector, count, expected.data());
            ASSERT_EQ(data, expected) << "step " << step;
        }
    }

    ASSERT_TRUE(cache_flush(cache));
    EXPECT_EQ(disk.image.bytes, reference.image.bytes);
    cache_close(cache);
}

TEST(SetupCache, WriteErrors)
{
    Disk         disk(1);
    write_cache *cache       = cache_open(Image::read, Image::write, &disk.image, 512, 4 * 512);
    uint8_t      sector[512] = {1};

    // Past the disk's end: the failure shows when the cache is written.
    ASSERT_TRUE(cache_write(cache, disk.sectors() + 5, 1, sector));
    EXPECT_FALSE(cache_flush(cache));
    EXPECT_TRUE(cache_flush(cache));

    for(int i = 0; i < 4; i++) ASSERT_TRUE(cache_write(cache, disk.sectors() + 10 + i, 1, sector));

    // Full: the next write writes the others, and fails.
    EXPECT_FALSE(cache_write(cache, 0, 1, sector));
    cache_close(cache);
}