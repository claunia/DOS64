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
 * @file fat_tests.cpp
 * @brief Unit tests for the FAT driver, reading images made by mkfs.fat and mtools.
 */

#include <set>
#include <string>

#include <gtest/gtest.h>

#include <fs/path.h>

#include "image.h"

namespace
{

class FatRead : public ::testing::TestWithParam<const char *>
{
protected:
    Image      image;
    fs_volume *volume = nullptr;

    void SetUp() override
    {
        std::string path = image_path(GetParam());

        if(path.empty()) GTEST_SKIP() << "test images were not built (mkfs.fat and mtools are needed)";

        ASSERT_TRUE(image.load(path));

        fs_device device = image.device();

        ASSERT_EQ(fs_fat_driver.mount(&device, &volume), FS_OK);
    }

    void TearDown() override { fs_unmount(volume); }

    std::string read_file(const char *path)
    {
        fs_entry entry;

        if(fs_walk(volume, path, &entry) != FS_OK) return "<not found>";

        fs_file *file;

        EXPECT_EQ(volume->driver->file_open(volume, &entry, &file), FS_OK);

        std::string data(entry.size, '\0');
        size_t      done;

        EXPECT_EQ(volume->driver->file_read(file, 0, data.data(), data.size(), &done), FS_OK);
        EXPECT_EQ(done, data.size());
        volume->driver->file_close(file);

        return data;
    }

    std::vector<fs_entry> list(const char *path)
    {
        fs_entry              directory;
        std::vector<fs_entry> entries;

        EXPECT_EQ(fs_walk(volume, path, &directory), FS_OK);

        fs_dir  *dir;
        fs_entry entry;

        EXPECT_EQ(volume->driver->dir_open(volume, &directory, &dir), FS_OK);

        while(volume->driver->dir_read(dir, &entry) == FS_OK) entries.push_back(entry);

        volume->driver->dir_close(dir);

        return entries;
    }
};

}  // namespace

TEST_P(FatRead, VolumeInformation)
{
    fs_volume_info info;

    ASSERT_EQ(volume->driver->info(volume, &info), FS_OK);
    EXPECT_EQ(info.serial, 0x12345678u);

    std::string name = GetParam();

    if(name == "fat12.img")
    {
        EXPECT_STREQ(info.type, "FAT12");
        EXPECT_STREQ(info.label, "FLOPPY12");
    }
    else if(name == "fat16.img")
    {
        EXPECT_STREQ(info.type, "FAT16");
        EXPECT_STREQ(info.label, "DISK16");
    }
    else
    {
        EXPECT_STREQ(info.type, "FAT32");
        EXPECT_STREQ(info.label, "DISK32");
    }

    EXPECT_GT(info.free_clusters, 0u);
    EXPECT_LT(info.free_clusters, info.clusters);
}

TEST_P(FatRead, RootDirectoryWithLongNames)
{
    std::set<std::string> names, shorts;

    for(auto &e : list("\\"))
    {
        names.insert(e.name);
        shorts.insert(e.short_name);
    }

    EXPECT_EQ(names, (std::set<std::string>{"BIG.BIN", "DIR1", "Long File Name.txt", "many",
                                            "na\xC3\xAFve caf\xC3\xA9.txt", "README.TXT"}));
    EXPECT_TRUE(shorts.count("LONGFI~1.TXT"));
}

TEST_P(FatRead, ReadsSmallFiles)
{
    EXPECT_EQ(read_file("\\README.TXT"), "Hello from DOS64\r\n");
    EXPECT_EQ(read_file("\\long file name.TXT"), "A file with a long name.\r\n") << "lookup ignores case";
    EXPECT_EQ(read_file("\\LONGFI~1.TXT"), "A file with a long name.\r\n") << "the alias finds it too";
    EXPECT_EQ(read_file("\\NA\xC3\x8FVE CAF\xC3\x89.TXT"), "Unicode name\r\n");
    EXPECT_EQ(read_file("\\DIR1\\Nested Directory\\deep.txt"), "Deep inside.\r\n");
    EXPECT_EQ(read_file("\\nowhere.txt"), "<not found>");
}

TEST_P(FatRead, ReadsABigFileAcrossClusters)
{
    std::string data = read_file("\\BIG.BIN");

    ASSERT_EQ(data.size(), 300000u);

    for(size_t i = 0; i < data.size(); i++) ASSERT_EQ((uint8_t)data[i], (i * 7) % 251) << i;
}

TEST_P(FatRead, ReadsAtOffsets)
{
    fs_entry entry;
    fs_file *file;
    uint8_t  buffer[1000];
    size_t   done;

    ASSERT_EQ(fs_walk(volume, "\\BIG.BIN", &entry), FS_OK);
    ASSERT_EQ(volume->driver->file_open(volume, &entry, &file), FS_OK);

    for(uint64_t offset : {299990ULL, 12345ULL, 0ULL, 65537ULL})
    {
        ASSERT_EQ(volume->driver->file_read(file, offset, buffer, sizeof(buffer), &done), FS_OK);
        ASSERT_EQ(done, std::min<size_t>(sizeof(buffer), 300000 - offset));

        for(size_t i = 0; i < done; i++) ASSERT_EQ(buffer[i], ((offset + i) * 7) % 251);
    }

    volume->driver->file_close(file);
}

TEST_P(FatRead, BigDirectorySpansClusters)
{
    auto entries = list("\\many");

    // Plus "." and "..".
    ASSERT_EQ(entries.size(), 152u);
    EXPECT_EQ(std::string(entries[0].name), ".");
    EXPECT_EQ(std::string(entries[1].name), "..");
    EXPECT_EQ(entries[1].id, 0u) << ".. of a directory in the root is the root";

    std::set<std::string> names;

    for(size_t i = 2; i < entries.size(); i++) names.insert(entries[i].name);

    EXPECT_EQ(names.size(), 150u);
    EXPECT_TRUE(names.count("file number 149.txt"));
    EXPECT_EQ(read_file("\\many\\file number 077.txt"), "077");
}

TEST_P(FatRead, EntriesCarryAttributesAndTimes)
{
    fs_entry entry;

    ASSERT_EQ(fs_walk(volume, "\\DIR1", &entry), FS_OK);
    EXPECT_TRUE(entry.attributes & FS_ATTR_DIRECTORY);
    ASSERT_EQ(fs_walk(volume, "\\README.TXT", &entry), FS_OK);
    EXPECT_FALSE(entry.attributes & FS_ATTR_DIRECTORY);
    EXPECT_EQ(entry.size, 18u);
    EXPECT_GE(entry.modified.year, 2020);
    EXPECT_GE(entry.modified.month, 1);
}

TEST_P(FatRead, WalkGivesNamesAsOnDisk)
{
    fs_entry entry;
    char     named[FS_PATH_MAX];

    ASSERT_EQ(fs_walk_named(volume, "\\dir1\\nested directory", &entry, named, sizeof(named)), FS_OK);
    EXPECT_STREQ(named, "\\DIR1\\Nested Directory");
    ASSERT_EQ(fs_walk_named(volume, "\\longfi~1.txt", &entry, named, sizeof(named)), FS_OK);
    EXPECT_STREQ(named, "\\LONGFI~1.TXT") << "a short name given stays short";
    ASSERT_EQ(fs_walk_named(volume, "\\", &entry, named, sizeof(named)), FS_OK);
    EXPECT_STREQ(named, "\\");
    EXPECT_EQ(fs_walk_named(volume, "\\dir1\\nothing", &entry, named, sizeof(named)), FS_NOT_FOUND);
    EXPECT_EQ(fs_walk_named(volume, "\\DIR1", &entry, named, 4), FS_NAME_INVALID);
}

INSTANTIATE_TEST_SUITE_P(Images, FatRead, ::testing::Values("fat12.img", "fat16.img", "fat32.img"));

TEST(Fat, RejectsOtherVolumes)
{
    Image image;

    image.bytes.assign(1024 * 1024, 0);

    fs_device  device = image.device();
    fs_volume *volume;

    EXPECT_EQ(fs_fat_driver.mount(&device, &volume), FS_NOT_FS);

    // A boot sector whose FAT is too small for its clusters.
    image.bytes[0]  = 0xEB;
    image.bytes[11] = 0x00;
    image.bytes[12] = 0x02;
    image.bytes[13] = 1;
    image.bytes[14] = 1;
    image.bytes[16] = 2;
    image.bytes[17] = 0xE0;
    image.bytes[19] = 0x00;
    image.bytes[20] = 0x08;  // 2048 sectors
    image.bytes[21] = 0xF8;
    image.bytes[22] = 1;  // One FAT sector: room for 341 FAT12 clusters only
    EXPECT_EQ(fs_fat_driver.mount(&device, &volume), FS_NOT_FS);
}