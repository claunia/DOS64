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
 * @file exfat_tests.cpp
 * @brief Unit tests for the exFAT driver, reading an image written by the Linux exFAT driver.
 */

#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "image.h"

namespace
{

class ExfatRead : public ::testing::Test
{
protected:
    Image      image;
    fs_volume *volume = nullptr;

    void SetUp() override
    {
        std::string path = image_path("exfat.img");

        if(path.empty()) GTEST_SKIP() << "test images were not built";

        ASSERT_TRUE(image.load(path));
        mount();
    }

    void TearDown() override
    {
        if(volume) fs_unmount(volume);
    }

    fs_status mount()
    {
        if(volume) fs_unmount(volume);

        volume = nullptr;

        fs_device device = image.device(true);
        fs_status status = fs_exfat_driver.mount(&device, &volume);

        if(status != FS_OK) volume = nullptr;

        return status;
    }

    std::string read_file(const char *path)
    {
        fs_entry entry;
        fs_file *file;
        size_t   done;

        if(fs_walk(volume, path, &entry) != FS_OK) return "<not found>";

        std::string data(entry.size, '\0');

        EXPECT_EQ(volume->driver->file_open(volume, &entry, &file), FS_OK);
        EXPECT_EQ(volume->driver->file_read(file, 0, data.data(), data.size(), &done), FS_OK);
        EXPECT_EQ(done, data.size());
        volume->driver->file_close(file);

        return data;
    }

    std::map<std::string, fs_entry> list(const char *path)
    {
        fs_entry                        directory, entry;
        fs_dir                         *dir;
        std::map<std::string, fs_entry> entries;

        EXPECT_EQ(fs_walk(volume, path, &directory), FS_OK);
        EXPECT_EQ(volume->driver->dir_open(volume, &directory, &dir), FS_OK);

        fs_status status;

        while((status = volume->driver->dir_read(dir, &entry)) == FS_OK) entries[entry.name] = entry;

        EXPECT_EQ(status, FS_END);
        volume->driver->dir_close(dir);

        return entries;
    }

    /** Byte offset of the file entry set of @p name in the root directory. */
    size_t root_entry(const char *name)
    {
        fs_entry entry;

        EXPECT_EQ(fs_walk(volume, name, &entry), FS_OK);

        uint32_t heap = 0, root = 0;

        std::memcpy(&heap, &image.bytes[88], 4);
        std::memcpy(&root, &image.bytes[96], 4);

        uint32_t cluster_size = 512u << image.bytes[109];

        return (size_t)heap * 512 + (size_t)(root - 2) * cluster_size + entry.position * 32;
    }
};

}  // namespace

TEST_F(ExfatRead, VolumeInformation)
{
    fs_volume_info info;
    uint32_t       serial;

    std::memcpy(&serial, &image.bytes[100], 4);

    ASSERT_EQ(volume->driver->info(volume, &info), FS_OK);
    EXPECT_STREQ(info.type, "exFAT");
    EXPECT_STREQ(info.label, "DOS64EX");
    EXPECT_EQ(info.serial, serial);
    EXPECT_EQ(info.cluster_size, 4096u);
    EXPECT_EQ(info.clusters, 1536u);
    EXPECT_GT(info.free_clusters, 1000u);
    EXPECT_LT(info.free_clusters, 1536u - 200u) << "BIG.BIN, FRAG1.BIN and FRAG2.BIN take 172 clusters";
}

TEST_F(ExfatRead, RootDirectory)
{
    auto root = list("\\");

    for(const char *name : {"README.TXT", "Long File Name.txt", "naïve café.txt", "BIG.BIN", "DIR1", "many",
                            "FRAG1.BIN", "FRAG2.BIN", "GROWN.BIN"})
        EXPECT_TRUE(root.count(name)) << name;

    EXPECT_EQ(root.size(), 9u) << "no \".\" and \"..\" entries, no label, bitmap or up-case entries";
    EXPECT_STREQ(root["README.TXT"].short_name, "README.TXT");
    EXPECT_STREQ(root["Long File Name.txt"].short_name, "LONGFI~1.TXT");
    EXPECT_TRUE(root["DIR1"].attributes & FS_ATTR_DIRECTORY);
    EXPECT_TRUE(root["README.TXT"].attributes & FS_ATTR_ARCHIVE);
    EXPECT_GE(root["README.TXT"].modified.year, 2026);
}

TEST_F(ExfatRead, Files)
{
    EXPECT_EQ(read_file("\\readme.txt"), "Hello from DOS64\r\n");
    EXPECT_EQ(read_file("\\Long File Name.txt"), "A file with a long name.\r\n");
    EXPECT_EQ(read_file("\\LONGFI~1.TXT"), "A file with a long name.\r\n");
    EXPECT_EQ(read_file("\\NAÏVE CAFÉ.TXT"), "Unicode name\r\n");
    EXPECT_EQ(read_file("\\DIR1\\Nested Directory\\deep.txt"), "Deep inside.\r\n");
    EXPECT_EQ(read_file("\\many\\file number 149.txt"), "149");
    EXPECT_EQ(list("\\many").size(), 150u);

    std::string big = read_file("\\BIG.BIN");

    ASSERT_EQ(big.size(), 300000u);

    for(size_t i = 0; i < big.size(); i++)
        if((uint8_t)big[i] != (i * 7) % 251) FAIL() << "BIG.BIN differs at " << i;
}

TEST_F(ExfatRead, ContiguousAndChainedFiles)
{
    auto root = list("\\");

    EXPECT_EQ(root["BIG.BIN"].id >> 32, 1u) << "written in one go: no FAT chain";
    EXPECT_EQ(root["FRAG1.BIN"].id >> 32, 0u) << "written in turns with FRAG2.BIN: a FAT chain";
    EXPECT_EQ(root["many"].id >> 32, 0u);

    for(int n : {1, 2})
    {
        std::string path = "\\FRAG" + std::to_string(n) + ".BIN";
        std::string data = read_file(path.c_str());

        ASSERT_EQ(data.size(), 200000u);

        for(size_t i = 0; i < data.size(); i++)
            if((uint8_t)data[i] != (i * 13 + n) % 256) FAIL() << path << " differs at " << i;
    }

    // Reads across clusters, from the middle of the chain.
    fs_entry entry;
    fs_file *file;
    size_t   done;
    uint8_t  buffer[5000];

    ASSERT_EQ(fs_walk(volume, "\\FRAG2.BIN", &entry), FS_OK);
    ASSERT_EQ(volume->driver->file_open(volume, &entry, &file), FS_OK);

    for(uint64_t offset : {150000ull, 4095ull, 8191ull, 199999ull, 0ull})
    {
        ASSERT_EQ(volume->driver->file_read(file, offset, buffer, sizeof(buffer), &done), FS_OK);
        EXPECT_EQ(done, std::min<uint64_t>(sizeof(buffer), 200000 - offset));

        for(size_t i = 0; i < done; i++)
            if(buffer[i] != ((offset + i) * 13 + 2) % 256) FAIL() << "offset " << offset << " + " << i;
    }

    volume->driver->file_close(file);
}

TEST_F(ExfatRead, ValidDataLength)
{
    std::string grown = read_file("\\GROWN.BIN");

    ASSERT_EQ(grown.size(), 20000u);
    EXPECT_EQ(grown.substr(0, 5), "Grown");
    EXPECT_EQ(grown.substr(5), std::string(19995, '\0'));
}

TEST_F(ExfatRead, DamagedEntrySetsAreSkipped)
{
    size_t at = root_entry("\\README.TXT");

    image.bytes[at + 2] ^= 0x55;  // The set checksum.
    ASSERT_EQ(mount(), FS_OK);

    EXPECT_EQ(read_file("\\README.TXT"), "<not found>");
    EXPECT_EQ(read_file("\\BIG.BIN").size(), 300000u);
}

TEST_F(ExfatRead, DamagedBootRegion)
{
    // Boot code, covered by the boot checksum: the backup region, twelve sectors on, mounts the volume read only.
    image.bytes[200] ^= 1;
    EXPECT_EQ(mount(), FS_OK);
    EXPECT_TRUE(volume->device.read_only);

    // Both regions damaged.
    image.bytes[12 * 512 + 200] ^= 1;
    EXPECT_EQ(mount(), FS_CORRUPT);
}

TEST_F(ExfatRead, OtherFilesystemsAreRefused)
{
    Image       fat;
    fs_volume  *other;
    std::string path = image_path("fat16.img");

    ASSERT_FALSE(path.empty());
    ASSERT_TRUE(fat.load(path));

    fs_device fat_device = fat.device(true), exfat_device = image.device(true);

    EXPECT_EQ(fs_exfat_driver.mount(&fat_device, &other), FS_NOT_FS);
    EXPECT_EQ(fs_fat_driver.mount(&exfat_device, &other), FS_NOT_FS);
}