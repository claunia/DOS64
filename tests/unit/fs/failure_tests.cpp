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
 * @file failure_tests.cpp
 * @brief Unit tests for a device that fails: every filesystem returns FS_IO_ERROR, and nothing else, for it.
 *
 * The kernel gives a program the device's own error, "Not ready" or "Write protect error", for FS_IO_ERROR alone: a
 * failed read that became "not found" or "damaged" would hide it.
 */

#include <cstring>
#include <string>

#include <gtest/gtest.h>

#include "image.h"

namespace
{

/** An image whose reads, or writes, fail from when it is told, as a drive whose diskette was taken out. */
struct FailingImage : Image
{
    bool reads_fail  = false;
    bool writes_fail = false;
    int  failures    = 0;

    static bool failing_read(void *context, uint64_t sector, uint32_t count, void *buffer)
    {
        auto *self = static_cast<FailingImage *>(context);

        if(self->reads_fail)
        {
            self->failures++;
            return false;
        }

        return Image::read(context, sector, count, buffer);
    }

    static bool failing_write(void *context, uint64_t sector, uint32_t count, const void *buffer)
    {
        auto *self = static_cast<FailingImage *>(context);

        if(self->writes_fail)
        {
            self->failures++;
            return false;
        }

        return Image::write(context, sector, count, buffer);
    }

    fs_device failing_device()
    {
        fs_device d = device();

        // Image's callbacks take the context as an Image, which a FailingImage starts with.
        d.read    = failing_read;
        d.write   = failing_write;
        d.context = this;

        return d;
    }
};

class DeviceFailure : public ::testing::TestWithParam<const char *>
{
protected:
    FailingImage     image;
    fs_volume       *volume = nullptr;
    const fs_driver *driver = nullptr;

    void SetUp() override
    {
        std::string path = image_path(GetParam());

        if(path.empty()) GTEST_SKIP() << "test images were not built";

        ASSERT_TRUE(image.load(path));

        driver = std::strncmp(GetParam(), "exfat", 5) ? &fs_fat_driver : &fs_exfat_driver;
    }

    void TearDown() override
    {
        image.reads_fail  = false;
        image.writes_fail = false;

        if(volume) fs_unmount(volume);
    }

    void mount()
    {
        fs_device device = image.failing_device();

        ASSERT_EQ(driver->mount(&device, &volume), FS_OK);
    }
};

}  // namespace

TEST_P(DeviceFailure, MountThatCannotReadIsAnIoError)
{
    fs_device device = image.failing_device();

    image.reads_fail = true;

    EXPECT_EQ(driver->mount(&device, &volume), FS_IO_ERROR);
    EXPECT_EQ(volume, nullptr);
    EXPECT_GT(image.failures, 0);
}

TEST_P(DeviceFailure, WalkThatCannotReadIsNotNotFound)
{
    mount();

    fs_entry entry;

    image.reads_fail = true;

    EXPECT_EQ(fs_walk(volume, "\\DIR1\\Nested Directory\\deep.txt", &entry), FS_IO_ERROR);
}

TEST_P(DeviceFailure, FileReadThatCannotReadIsAnIoError)
{
    mount();

    fs_entry entry;
    fs_file *file;
    size_t   done = 0;
    char     buffer[4096];

    ASSERT_EQ(fs_walk(volume, "\\BIG.BIN", &entry), FS_OK);
    ASSERT_EQ(driver->file_open(volume, &entry, &file), FS_OK);

    image.reads_fail = true;

    EXPECT_EQ(driver->file_read(file, 200000, buffer, sizeof(buffer), &done), FS_IO_ERROR);
    driver->file_close(file);
}

TEST_P(DeviceFailure, DirectoryReadThatCannotReadIsAnIoError)
{
    mount();

    fs_entry  directory, entry;
    fs_dir   *dir;
    fs_status status;

    ASSERT_EQ(fs_walk(volume, "\\many", &directory), FS_OK);
    ASSERT_EQ(driver->dir_open(volume, &directory, &dir), FS_OK);

    image.reads_fail = true;

    // Some entries may come from what was read when the directory was opened; the rest cannot.
    while((status = driver->dir_read(dir, &entry)) == FS_OK) {}

    EXPECT_EQ(status, FS_IO_ERROR);
    driver->dir_close(dir);
}

TEST_P(DeviceFailure, WriteThatCannotWriteIsAnIoError)
{
    mount();

    fs_entry root, created;

    ASSERT_EQ(driver->root(volume, &root), FS_OK);

    image.writes_fail = true;

    EXPECT_EQ(driver->create(volume, &root, "NEW.TXT", 0, &created), FS_IO_ERROR);
    EXPECT_GT(image.failures, 0);
}

INSTANTIATE_TEST_SUITE_P(Images, DeviceFailure, ::testing::Values("fat12.img", "fat16.img", "fat32.img", "exfat.img"));