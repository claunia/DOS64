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
 * @file disk_tests.cpp
 * @brief Unit tests for UNDELETE's disk reader: files deleted through lib/fs, found again with their names and data.
 */

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <fs/format.h>

#include "disk.h"
#include "image.h"

namespace
{

std::string pattern(size_t size, int seed)
{
    std::string data(size, '\0');

    for(size_t i = 0; i < size; i++) data[i] = (char)((i * 7 + seed) % 253);

    return data;
}

/**
 * A volume with \DIR holding three files, of which two are deleted, and the kernel's passwords file, deleted too,
 * which UNDELETE never lists (D239).
 */
struct Deleted
{
    Image      image;
    fs_device  device{};
    fs_volume *volume = nullptr;

    Deleted(uint64_t bytes, int type)
    {
        image.bytes.assign(bytes, 0);
        device = image.device();

        if(type == DISK_EXFAT)
        {
            fs_exfat_format_options options{};

            EXPECT_EQ(fs_exfat_format(&device, &options), FS_OK);
            EXPECT_EQ(fs_exfat_driver.mount(&device, &volume), FS_OK);
        }
        else
        {
            fs_fat_format_options options{};

            options.type = type;

            if(type == 32) options.cluster_size = 512;

            EXPECT_EQ(fs_fat_format(&device, &options), FS_OK);
            EXPECT_EQ(fs_fat_driver.mount(&device, &volume), FS_OK);
        }

        fs_entry root, dir, a, b, c, passwords;

        volume->driver->root(volume, &root);
        EXPECT_EQ(volume->driver->create(volume, &root, "DIR", FS_ATTR_DIRECTORY, &dir), FS_OK);
        write(dir, "A long file name.txt", pattern(5000, 1), &a);
        write(dir, "SHORT.DAT", pattern(700, 2), &b);
        write(dir, "KEEP.TXT", pattern(100, 3), &c);
        write(dir, "DOS64.PWD", pattern(61, 4), &passwords);

        EXPECT_EQ(fs_lookup(volume, &dir, "A long file name.txt", &a), FS_OK);
        EXPECT_EQ(volume->driver->remove(volume, &a), FS_OK);
        EXPECT_EQ(fs_lookup(volume, &dir, "SHORT.DAT", &b), FS_OK);
        EXPECT_EQ(volume->driver->remove(volume, &b), FS_OK);
        EXPECT_EQ(fs_lookup(volume, &dir, "DOS64.PWD", &passwords), FS_OK);
        EXPECT_EQ(volume->driver->remove(volume, &passwords), FS_OK);
        fs_unmount(volume);
        volume = nullptr;
    }

    void write(const fs_entry &dir, const char *name, const std::string &data, fs_entry *made)
    {
        fs_file *file;
        size_t   done;

        ASSERT_EQ(volume->driver->create(volume, &dir, name, 0, made), FS_OK);
        ASSERT_EQ(volume->driver->file_open(volume, made, &file), FS_OK);
        ASSERT_EQ(volume->driver->file_write(file, 0, data.data(), data.size(), &done), FS_OK);
        volume->driver->file_close(file);
    }
};

void expect_found(int type, uint64_t bytes)
{
    Deleted v(bytes, type);
    disk    d;

    ASSERT_TRUE(disk_open(&v.device, &d));
    EXPECT_EQ(d.type, type);

    uint8_t *data;
    size_t   size;

    ASSERT_TRUE(disk_directory(&d, "\\dir", &data, &size)) << "names are matched without regard to case";

    std::vector<disk_deleted> found(16);
    size_t                    count = disk_deleted_files(&d, data, size, found.data(), found.size());

    free(data);
    ASSERT_EQ(count, 2u);

    // The long name comes back whole; an 8.3 name alone on FAT lost its first character.
    EXPECT_STREQ(found[0].name, "A long file name.txt");
    EXPECT_TRUE(found[0].known);
    EXPECT_EQ(found[0].size, 5000u);

    if(type == DISK_EXFAT)
    {
        EXPECT_STREQ(found[1].name, "SHORT.DAT");
        EXPECT_TRUE(found[1].known);
    }
    else
    {
        EXPECT_STREQ(found[1].name, "?HORT.DAT");
        EXPECT_FALSE(found[1].known);
    }

    for(size_t i = 0; i < 2; i++)
    {
        EXPECT_EQ(disk_check(&d, found[i].first, found[i].size), DISK_INTACT) << found[i].name;

        std::string back(found[i].size, '\0');

        ASSERT_TRUE(disk_read_file(&d, found[i].first, found[i].size, (uint8_t *)back.data()));
        EXPECT_TRUE(back == pattern(found[i].size, (int)i + 1)) << found[i].name;
    }

    EXPECT_FALSE(disk_directory(&d, "\\NOPE", &data, &size));
    disk_close(&d);
}

}  // namespace

TEST(UndeleteDisk, Fat12) { expect_found(12, 1474560); }

TEST(UndeleteDisk, Fat32) { expect_found(32, 40u << 20); }

TEST(UndeleteDisk, Exfat) { expect_found(DISK_EXFAT, 16u << 20); }

TEST(UndeleteDisk, TakenClustersAreLost)
{
    Deleted v(1474560, 12);

    // A new file takes the first free clusters, the deleted ones'.
    fs_volume  *volume;
    fs_entry    root, made;
    fs_file    *file;
    size_t      done;
    std::string data = pattern(3000, 9);

    ASSERT_EQ(fs_fat_driver.mount(&v.device, &volume), FS_OK);
    volume->driver->root(volume, &root);
    ASSERT_EQ(volume->driver->create(volume, &root, "NEW.TXT", 0, &made), FS_OK);
    ASSERT_EQ(volume->driver->file_open(volume, &made, &file), FS_OK);
    volume->driver->file_write(file, 0, data.data(), data.size(), &done);
    volume->driver->file_close(file);
    fs_unmount(volume);

    disk     d;
    uint8_t *dir;
    size_t   size;

    ASSERT_TRUE(disk_open(&v.device, &d));
    ASSERT_TRUE(disk_directory(&d, "\\DIR", &dir, &size));

    disk_deleted found[4];

    ASSERT_EQ(disk_deleted_files(&d, dir, size, found, 4), 2u);
    EXPECT_NE(disk_check(&d, found[0].first, found[0].size), DISK_INTACT);
    free(dir);
    disk_close(&d);
}