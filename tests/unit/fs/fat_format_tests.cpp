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
 * @file fat_format_tests.cpp
 * @brief Unit tests for formatting FAT volumes.
 */

#include <string>

#include <gtest/gtest.h>

#include <fs/format.h>

#include "image.h"

namespace
{

/** An empty image of @p bytes, formatted with @p options; checks the result with fsck.fat and mounts it. */
struct Formatted
{
    Image          image;
    fs_volume     *volume = nullptr;
    fs_volume_info info{};
    fs_status      status;

    Formatted(uint64_t bytes, fs_fat_format_options options = {}, uint32_t sector_size = 512)
    {
        image.sector_size = sector_size;
        image.bytes.assign(bytes, 0xF6);

        fs_device device = image.device();

        status = fs_fat_format(&device, &options);

        if(status == FS_OK && fs_fat_driver.mount(&device, &volume) == FS_OK) volume->driver->info(volume, &info);
    }

    ~Formatted()
    {
        if(volume) fs_unmount(volume);
    }

    uint32_t byte(size_t offset) const { return image.bytes[offset]; }

    uint32_t word(size_t offset) const { return byte(offset) | byte(offset + 1) << 8; }
};

}  // namespace

TEST(FatFormat, Floppy144)
{
    Formatted f(1474560);

    ASSERT_EQ(f.status, FS_OK);
    ASSERT_NE(f.volume, nullptr);
    EXPECT_STREQ(f.info.type, "FAT12");
    EXPECT_EQ(f.info.clusters, 2847u);
    EXPECT_EQ(f.info.free_clusters, 2847u);
    EXPECT_EQ(f.word(17), 224u) << "root entries";
    EXPECT_EQ(f.byte(21), 0xF0u) << "media";
    EXPECT_EQ(f.word(24), 18u) << "sectors per track";
    EXPECT_EQ(f.byte(36), 0x00u) << "drive number";
    EXPECT_EQ(f.word(510), 0xAA55u);
    EXPECT_TRUE(fsck_fat_clean(f.image));
}

TEST(FatFormat, Floppy360)
{
    Formatted f(368640);

    ASSERT_EQ(f.status, FS_OK);
    EXPECT_EQ(f.byte(13), 2u) << "sectors per cluster";
    EXPECT_EQ(f.word(17), 112u);
    EXPECT_EQ(f.byte(21), 0xFDu);
    EXPECT_EQ(f.info.clusters, 354u);
    EXPECT_TRUE(fsck_fat_clean(f.image));
}

TEST(FatFormat, DefaultTypes)
{
    Formatted small(8u << 20), medium(64u << 20);

    ASSERT_EQ(small.status, FS_OK);
    EXPECT_STREQ(small.info.type, "FAT12");
    EXPECT_TRUE(fsck_fat_clean(small.image));

    ASSERT_EQ(medium.status, FS_OK);
    EXPECT_STREQ(medium.info.type, "FAT16");
    EXPECT_EQ(medium.info.cluster_size, 2048u);
    EXPECT_EQ(medium.byte(36), 0x80u) << "drive number";
    EXPECT_TRUE(fsck_fat_clean(medium.image));
}

TEST(FatFormat, LargeDisksGetFat32)
{
    Formatted f(520u << 20);

    ASSERT_EQ(f.status, FS_OK);
    EXPECT_STREQ(f.info.type, "FAT32");
    EXPECT_EQ(f.info.cluster_size, 4096u);
    EXPECT_EQ(f.info.free_clusters, f.info.clusters - 1) << "FSInfo counts the root directory's cluster";
}

TEST(FatFormat, Fat32WithFiles)
{
    fs_fat_format_options options{};

    options.type   = 32;
    options.label  = "Fresh Disk";
    options.serial = 0x12345678;

    Formatted f(64u << 20, options);

    ASSERT_EQ(f.status, FS_OK);
    EXPECT_STREQ(f.info.type, "FAT32");
    EXPECT_STREQ(f.info.label, "FRESH DISK");
    EXPECT_EQ(f.info.serial, 0x12345678u);
    EXPECT_EQ(std::memcmp(&f.image.bytes[0], &f.image.bytes[6 * 512], 512), 0) << "backup boot sector";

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
    EXPECT_TRUE(fsck_fat_clean(f.image));
}

TEST(FatFormat, NamesMayMatchTheLabel)
{
    fs_fat_format_options options{};

    options.label = "EFI";

    Formatted f(8u << 20, options);
    fs_entry  root, made;

    ASSERT_EQ(f.status, FS_OK);
    ASSERT_EQ(f.volume->driver->root(f.volume, &root), FS_OK);
    EXPECT_EQ(f.volume->driver->create(f.volume, &root, "EFI", FS_ATTR_DIRECTORY, &made), FS_OK);
    EXPECT_TRUE(fsck_fat_clean(f.image));
}

TEST(FatFormat, SerialFromTheClock)
{
    Formatted f(1474560);

    // 2026-12-15 12:34:56.00, as Image::now gives it.
    EXPECT_EQ(f.info.serial, 0x140C440Fu);
}

TEST(FatFormat, ImpossibleOptions)
{
    fs_fat_format_options fat32{}, fat12{}, odd{};

    fat32.type = 32;
    EXPECT_EQ(Formatted(16u << 20, fat32).status, FS_UNSUPPORTED) << "too few clusters for FAT32";

    fat12.type         = 12;
    fat12.cluster_size = 512;
    EXPECT_EQ(Formatted(64u << 20, fat12).status, FS_UNSUPPORTED) << "too many clusters for FAT12";

    odd.cluster_size = 3000;
    EXPECT_EQ(Formatted(8u << 20, odd).status, FS_UNSUPPORTED);
}

TEST(FatFormat, LargeSectors)
{
    Formatted f(64u << 20, {}, 4096);

    ASSERT_EQ(f.status, FS_OK);
    EXPECT_STREQ(f.info.type, "FAT16");
    EXPECT_EQ(f.info.cluster_size, 4096u);
    EXPECT_TRUE(fsck_fat_clean(f.image));
}

TEST(FatFormat, FloppyDmf)
{
    Formatted f(1720320);

    ASSERT_EQ(f.status, FS_OK);
    EXPECT_STREQ(f.info.type, "FAT12");
    EXPECT_EQ(f.byte(13), 4u) << "sectors per cluster";
    EXPECT_EQ(f.word(17), 16u) << "root entries";
    EXPECT_EQ(f.word(24), 21u) << "sectors per track";
    EXPECT_TRUE(fsck_fat_clean(f.image));
}

/** A FAT of more sectors than the volume needs, as XDF's 3.68M diskettes have: 22, where 11 would do. */
TEST(FatFormat, FatOfMoreSectorsThanNeeded)
{
    fs_fat_format_options options{};

    options.type              = 12;
    options.cluster_size      = 1024;
    options.root_entries      = 224;
    options.fat_sectors       = 22;
    options.sectors_per_track = 46;
    options.heads             = 2;
    options.media             = 0xF9;

    Formatted f(7360 * 512, options);

    ASSERT_EQ(f.status, FS_OK);
    ASSERT_NE(f.volume, nullptr);
    EXPECT_STREQ(f.info.type, "FAT12");
    EXPECT_EQ(f.word(22), 22u) << "sectors per FAT";
    EXPECT_EQ(f.info.clusters, (7360u - 1 - 2 * 22 - 14) / 2);

    // Fewer than the volume needs are not taken: it gets what it needs.
    options.fat_sectors = 3;

    Formatted small(7360 * 512, options);

    ASSERT_EQ(small.status, FS_OK);
    EXPECT_EQ(small.word(22), 11u);
}

TEST(FatFormat, MarkBad)
{
    for(uint64_t bytes : {1474560ull, 64ull << 20, 520ull << 20})
    {
        Formatted f(bytes);

        ASSERT_EQ(f.status, FS_OK);
        fs_unmount(f.volume);
        f.volume = nullptr;

        fs_device device = f.image.device();
        uint64_t  last   = bytes / 512 - 1;

        // Two sectors that may share a cluster, in the middle of the data area, and one near its end.
        uint64_t bad[] = {last / 2, last / 2 + 1, last - 40};
        uint32_t marked;

        ASSERT_EQ(fs_fat_mark_bad(&device, bad, 3, &marked), FS_OK) << bytes;
        EXPECT_GE(marked, 2u);
        EXPECT_LE(marked, 3u);

        fs_volume     *volume;
        fs_volume_info info{};

        ASSERT_EQ(fs_fat_driver.mount(&device, &volume), FS_OK);
        volume->driver->info(volume, &info);
        EXPECT_EQ(f.info.free_clusters - info.free_clusters, marked) << bytes;
        fs_unmount(volume);
        EXPECT_TRUE(fsck_fat_clean(f.image)) << bytes;

        uint64_t boot[] = {0};

        EXPECT_EQ(fs_fat_mark_bad(&device, boot, 1, &marked), FS_IO_ERROR);
    }
}