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
 * @file eltorito_tests.cpp
 * @brief Unit tests for reading El Torito boot catalogues.
 */

#include <string>

#include <gtest/gtest.h>

#include <fs/eltorito.h>

#include "image.h"

TEST(ElTorito, BiosAndEfiEntries)
{
    Image       image;
    std::string path = image_path("eltorito.iso");

    if(path.empty()) GTEST_SKIP() << "test images were not built (xorriso is needed)";

    ASSERT_TRUE(image.load(path));

    for(uint32_t sector_size : {2048u, 512u})
    {
        image.sector_size = sector_size;

        fs_device     device = image.device(true);
        fs_boot_entry entries[4];
        size_t        count;
        fs_volume    *volume;
        fs_entry      bios, efi;

        ASSERT_EQ(fs_eltorito_read(&device, entries, 4, &count), FS_OK);
        ASSERT_EQ(count, 2u);

        // The entries point at the files they were made from.
        ASSERT_EQ(fs_iso9660_driver.mount(&device, &volume), FS_OK);
        ASSERT_EQ(fs_walk(volume, "\\BOOT\\BIOS.BIN", &bios), FS_OK);
        ASSERT_EQ(fs_walk(volume, "\\BOOT\\EFI.IMG", &efi), FS_OK);
        fs_unmount(volume);

        EXPECT_EQ(entries[0].platform, FS_BOOT_PLATFORM_X86);
        EXPECT_TRUE(entries[0].bootable);
        EXPECT_EQ(entries[0].media, FS_BOOT_MEDIA_NONE);
        EXPECT_EQ(entries[0].sectors, 4u);
        EXPECT_EQ(entries[0].block, bios.id);

        EXPECT_EQ(entries[1].platform, FS_BOOT_PLATFORM_EFI);
        EXPECT_TRUE(entries[1].bootable);
        EXPECT_EQ(entries[1].media, FS_BOOT_MEDIA_NONE);
        EXPECT_EQ(entries[1].sectors, 2880u) << "the 1.44 MB image in 512-byte sectors";
        EXPECT_EQ(entries[1].block, efi.id);

        // Only as many as asked for are stored, but all are counted.
        ASSERT_EQ(fs_eltorito_read(&device, entries, 1, &count), FS_OK);
        EXPECT_EQ(count, 2u);
    }
}

TEST(ElTorito, DiscsWithoutBootRecord)
{
    Image       image;
    std::string path = image_path("plain.iso");

    if(path.empty()) GTEST_SKIP();

    ASSERT_TRUE(image.load(path));
    image.sector_size = 2048;

    fs_device     device = image.device(true);
    fs_boot_entry entry;
    size_t        count;

    EXPECT_EQ(fs_eltorito_read(&device, &entry, 1, &count), FS_NOT_FS);
    EXPECT_EQ(count, 0u);
}

TEST(ElTorito, BadValidationEntry)
{
    Image       image;
    std::string path = image_path("eltorito.iso");

    if(path.empty()) GTEST_SKIP();

    ASSERT_TRUE(image.load(path));
    image.sector_size = 2048;

    // Find the catalogue through the boot record and spoil its checksum.
    uint32_t catalogue = 0;

    for(size_t block = 16; block < 32 && !catalogue; block++)
        if(image.bytes[block * 2048] == 0 && !std::memcmp(&image.bytes[block * 2048 + 1], "CD001", 5))
            std::memcpy(&catalogue, &image.bytes[block * 2048 + 71], 4);

    ASSERT_NE(catalogue, 0u);
    image.bytes[(size_t)catalogue * 2048 + 28] ^= 1;

    fs_device     device = image.device(true);
    fs_boot_entry entry;
    size_t        count;

    EXPECT_EQ(fs_eltorito_read(&device, &entry, 1, &count), FS_CORRUPT);
}