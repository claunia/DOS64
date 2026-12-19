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
 * @file volume_tests.cpp
 * @brief Unit tests for DEFRAG's volume model, on FAT and exFAT volumes lib/fs makes and fragments.
 */

#include <string>

#include <gtest/gtest.h>

#include <fs/format.h>

#include "image.h"
#include "volume.h"

namespace
{

std::string pattern(size_t size, int seed)
{
    std::string data(size, '\0');

    for(size_t i = 0; i < size; i++) data[i] = (char)((i * 13 + seed) % 251);

    return data;
}

/** A volume with two files written in turns, so that each is in many pieces, and a directory with a file. */
struct Fragmented
{
    Image      image;
    fs_device  device{};
    fs_volume *fs            = nullptr;
    uint64_t   free_clusters = 0;

    Fragmented(uint64_t bytes, bool exfat)
    {
        image.bytes.assign(bytes, 0);
        device = image.device();

        if(exfat)
        {
            fs_exfat_format_options options{};

            options.cluster_size = 4096;
            EXPECT_EQ(fs_exfat_format(&device, &options), FS_OK);
            EXPECT_EQ(fs_exfat_driver.mount(&device, &fs), FS_OK);
        }
        else
        {
            fs_fat_format_options options{};

            options.cluster_size = 2048;
            EXPECT_EQ(fs_fat_format(&device, &options), FS_OK);
            EXPECT_EQ(fs_fat_driver.mount(&device, &fs), FS_OK);
        }

        fs_entry root, a, b, dir, c;
        fs_file *fa, *fb, *fc;
        size_t   done;

        fs->driver->root(fs, &root);
        fs->driver->create(fs, &root, "A.DAT", 0, &a);
        fs->driver->create(fs, &root, "B.DAT", 0, &b);
        fs->driver->file_open(fs, &a, &fa);
        fs->driver->file_open(fs, &b, &fb);

        // Turns of one cluster each.
        std::string chunk_a = pattern(4096, 1), chunk_b = pattern(4096, 2);

        for(int i = 0; i < 10; i++)
        {
            fs->driver->file_write(fa, (uint64_t)i * 4096, chunk_a.data(), 4096, &done);
            fs->driver->file_write(fb, (uint64_t)i * 4096, chunk_b.data(), 4096, &done);
        }

        fs->driver->file_close(fa);
        fs->driver->file_close(fb);

        fs->driver->create(fs, &root, "Sub directory", FS_ATTR_DIRECTORY, &dir);
        fs->driver->create(fs, &dir, "inner file.txt", 0, &c);
        fs->driver->file_open(fs, &c, &fc);
        fs->driver->file_write(fc, 0, "hello", 5, &done);
        fs->driver->file_close(fc);

        fs_volume_info info;

        fs->driver->info(fs, &info);
        free_clusters = info.free_clusters;
        fs_unmount(fs);
    }
};

const object *find(volume &v, const char *path)
{
    for(uint32_t i = 0; i < v.object_count; i++)
        if(std::string(v.objects[i].path) == path) return &v.objects[i];

    return nullptr;
}

void expect_model(Fragmented &f, int type)
{
    volume v;

    ASSERT_TRUE(volume_open(&f.device, &v));
    EXPECT_EQ(v.type, type);

    const object *a = find(v, "\\A.DAT"), *b = find(v, "\\B.DAT"), *dir = find(v, "\\Sub directory");
    const object *inner = find(v, "\\Sub directory\\inner file.txt");

    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    ASSERT_NE(dir, nullptr);
    ASSERT_NE(inner, nullptr) << "long names, below a directory";

    EXPECT_EQ(a->kind, OBJECT_FILE);
    EXPECT_EQ(dir->kind, OBJECT_DIRECTORY);
    EXPECT_EQ(a->size, 40960u);
    EXPECT_EQ(a->count * v.cluster_bytes, 40960u);
    EXPECT_GT(a->fragments, 1u) << "written in turns with B";
    EXPECT_GT(b->fragments, 1u);
    EXPECT_EQ(inner->count, 1u);

    // Every cluster an object has is its own, and the free ones are as many as the filesystem counts.
    for(uint32_t i = 0; i < v.object_count; i++)
        for(uint32_t k = 0; k < v.objects[i].count; k++) EXPECT_EQ(v.owner[v.objects[i].clusters[k]], i + 1);

    volume_stats s;

    volume_stats_of(&v, &s);
    EXPECT_EQ(s.free, f.free_clusters);
    // exFAT also keeps a file of short names in each directory DOS64 wrote to.
    EXPECT_EQ(s.files, type == VOLUME_EXFAT ? 5u : 3u);
    EXPECT_EQ(s.directories, 1u);
    EXPECT_GE(s.fragmented, 2u);
    EXPECT_GT(s.percent, 0u);
    EXPECT_GE(s.free_runs, 1u);
    volume_close(&v);
}

}  // namespace

TEST(DefragVolume, Fat16)
{
    Fragmented f(32u << 20, false);
    expect_model(f, 16);
}

TEST(DefragVolume, Exfat)
{
    Fragmented f(32u << 20, true);

    expect_model(f, VOLUME_EXFAT);

    volume v;

    ASSERT_TRUE(volume_open(&f.device, &v));
    EXPECT_NE(find(v, "(allocation bitmap)"), nullptr);
    EXPECT_NE(find(v, "(up-case table)"), nullptr);
    volume_close(&v);
}

TEST(DefragVolume, NotAVolume)
{
    Image image;

    image.bytes.assign(1u << 20, 0);

    fs_device device = image.device();
    volume    v;

    EXPECT_FALSE(volume_open(&device, &v));
}