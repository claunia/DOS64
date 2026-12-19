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
 * @file exfat_format_tests.cpp
 * @brief Unit tests for formatting exFAT volumes.
 */

#include <string>

#include <gtest/gtest.h>

#include <fs/format.h>

#include "image.h"

namespace
{

/** An empty image of @p bytes formatted with @p options, mounted. */
struct Formatted
{
    Image          image;
    fs_volume     *volume = nullptr;
    fs_volume_info info{};
    fs_status      status;

    Formatted(uint64_t bytes, fs_exfat_format_options options = {}, uint32_t sector_size = 512)
    {
        image.sector_size = sector_size;
        image.bytes.assign(bytes, 0xF6);

        fs_device device = image.device();

        status = fs_exfat_format(&device, &options);

        if(status == FS_OK && fs_exfat_driver.mount(&device, &volume) == FS_OK) volume->driver->info(volume, &info);
    }

    ~Formatted()
    {
        if(volume) fs_unmount(volume);
    }
};

}  // namespace

TEST(ExfatFormat, SmallVolume)
{
    Formatted f(8u << 20);

    ASSERT_EQ(f.status, FS_OK);
    ASSERT_NE(f.volume, nullptr);
    EXPECT_STREQ(f.info.type, "exFAT");
    EXPECT_EQ(f.info.cluster_size, 4096u);
    EXPECT_STREQ(f.info.label, "");
    EXPECT_EQ(f.info.serial, 0x140C440Fu) << "made from Image::now, as on FAT";
    EXPECT_EQ(f.info.clusters - f.info.free_clusters, 3u) << "the bitmap, the up-case table and the root directory";
    EXPECT_TRUE(fsck_exfat_clean(f.image));
}

TEST(ExfatFormat, ClusterSizesBySize)
{
    Formatted medium(300u << 20);

    ASSERT_EQ(medium.status, FS_OK);
    EXPECT_EQ(medium.info.cluster_size, 32768u);
    EXPECT_TRUE(fsck_exfat_clean(medium.image));

    fs_exfat_format_options options{};

    options.cluster_size = 512;

    Formatted small_clusters(16u << 20, options);

    ASSERT_EQ(small_clusters.status, FS_OK);
    EXPECT_EQ(small_clusters.info.cluster_size, 512u);
    EXPECT_GT(small_clusters.info.clusters, 30000u);
    EXPECT_TRUE(fsck_exfat_clean(small_clusters.image)) << "a bitmap of several clusters";
}

TEST(ExfatFormat, LabelAndFiles)
{
    fs_exfat_format_options options{};

    options.label  = "Fresh Disk";
    options.serial = 0x12345678;

    Formatted f(32u << 20, options);

    ASSERT_EQ(f.status, FS_OK);
    EXPECT_STREQ(f.info.label, "Fresh Disk");
    EXPECT_EQ(f.info.serial, 0x12345678u);

    const fs_driver *d = f.volume->driver;
    fs_entry         root, folder, file;
    fs_file         *handle;
    size_t           done;
    std::string      data(100000, 'z');

    ASSERT_EQ(d->root(f.volume, &root), FS_OK);
    ASSERT_EQ(d->create(f.volume, &root, "A Folder", FS_ATTR_DIRECTORY, &folder), FS_OK);
    ASSERT_EQ(d->create(f.volume, &folder, "a file.txt", 0, &file), FS_OK);
    ASSERT_EQ(d->file_open(f.volume, &file, &handle), FS_OK);
    ASSERT_EQ(d->file_write(handle, 0, data.data(), data.size(), &done), FS_OK);
    d->file_close(handle);
    ASSERT_EQ(d->flush(f.volume), FS_OK);
    EXPECT_TRUE(fsck_exfat_clean(f.image));

    // Names are hashed and compared through the up-case table formatting wrote.
    fs_entry found;

    EXPECT_EQ(fs_walk(f.volume, "\\A FOLDER\\A FILE.TXT", &found), FS_OK);
    EXPECT_EQ(d->create(f.volume, &folder, "À FILE.txt", 0, &file), FS_OK);
    EXPECT_EQ(d->create(f.volume, &folder, "à file.TXT", 0, &file), FS_EXISTS);
    ASSERT_EQ(d->flush(f.volume), FS_OK);
    EXPECT_TRUE(fsck_exfat_clean(f.image));
}

TEST(ExfatFormat, LargeSectors)
{
    Formatted f(64u << 20, {}, 4096);

    ASSERT_EQ(f.status, FS_OK);
    EXPECT_EQ(f.info.cluster_size, 4096u);
    EXPECT_TRUE(fsck_exfat_clean(f.image));
}

TEST(ExfatFormat, ImpossibleOptions)
{
    fs_exfat_format_options odd{};

    EXPECT_EQ(Formatted(512u << 10).status, FS_UNSUPPORTED) << "smaller than 1 MiB";

    odd.cluster_size = 3000;
    EXPECT_EQ(Formatted(8u << 20, odd).status, FS_UNSUPPORTED);

    fs_exfat_format_options long_label{};

    long_label.label = "twelve chars";
    EXPECT_EQ(Formatted(8u << 20, long_label).status, FS_NAME_INVALID);
}

TEST(ExfatFormat, BackupBootRegion)
{
    Formatted f(32u << 20);

    ASSERT_EQ(f.status, FS_OK);

    const fs_driver *d = f.volume->driver;
    fs_entry         root, file;
    fs_file         *handle;
    size_t           done;
    std::string      data(10000, 'k');

    ASSERT_EQ(d->root(f.volume, &root), FS_OK);
    ASSERT_EQ(d->create(f.volume, &root, "kept.txt", 0, &file), FS_OK);
    ASSERT_EQ(d->file_open(f.volume, &file, &handle), FS_OK);
    ASSERT_EQ(d->file_write(handle, 0, data.data(), data.size(), &done), FS_OK);
    d->file_close(handle);
    ASSERT_EQ(d->flush(f.volume), FS_OK);
    fs_unmount(f.volume);
    f.volume = nullptr;

    fs_device  device = f.image.device();
    fs_volume *v      = nullptr;
    auto       reads  = [&](fs_volume *volume)
    {
        fs_entry    found;
        fs_file    *h;
        std::string back(data.size(), '\0');

        EXPECT_EQ(fs_walk(volume, "\\KEPT.TXT", &found), FS_OK);
        EXPECT_EQ(d->file_open(volume, &found, &h), FS_OK);
        EXPECT_EQ(d->file_read(h, 0, back.data(), back.size(), &done), FS_OK);
        d->file_close(h);
        EXPECT_EQ(back, data);
    };

    // The main region's checksum broken, as by a write cut short: the backup region mounts it, read only.
    f.image.bytes[11 * 512] ^= 0xFF;
    ASSERT_EQ(fs_exfat_driver.mount(&device, &v), FS_OK);
    reads(v);
    ASSERT_EQ(d->root(v, &root), FS_OK);
    EXPECT_NE(d->create(v, &root, "new.txt", 0, &file), FS_OK);
    fs_unmount(v);

    // The main boot sector gone altogether.
    memset(f.image.bytes.data(), 0, 512);
    ASSERT_EQ(fs_exfat_driver.mount(&device, &v), FS_OK);
    reads(v);
    fs_unmount(v);

    // Both regions damaged: no volume.
    f.image.bytes[23 * 512] ^= 0xFF;
    EXPECT_NE(fs_exfat_driver.mount(&device, &v), FS_OK);
}