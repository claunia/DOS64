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
 * @file image_tests.cpp
 * @brief Tests of DR-DOS DISKCOPY's image footer and raw images' geometry (apps/diskcopy/image.c).
 */

extern "C"
{
#include "image.h"
}

#include <gtest/gtest.h>
#include <cstring>
#include <vector>

namespace
{
/** The first bytes of each record of DR-DOS DISKCOPY's footers, from images it wrote; the rest are zeros. */
const uint8_t hd_record[40] = {0x05, 0x07, 0x02, 0x00, 0x50, 0x00, 0x00, 0x00, 0x02, 0x01, 0x01, 0x00, 0x02, 0xE0,
                               0x00, 0x40, 0x0B, 0xF0, 0x09, 0x00, 0x12, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00,
                               0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x12, 0x00};
const uint8_t dd_record[40] = {0x05, 0x07, 0x02, 0x00, 0x50, 0x00, 0x00, 0x00, 0x02, 0x02, 0x01, 0x00, 0x02, 0x70,
                               0x00, 0xA0, 0x05, 0xF9, 0x05, 0x00, 0x09, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00,
                               0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x09, 0x00};

/** A boot sector with the BPB of @p record, and junk in the hidden sectors as some disks have. */
std::vector<uint8_t> boot_of(const uint8_t *record)
{
    std::vector<uint8_t> boot(512, 0);

    std::memcpy(&boot[11], record + 7, 17);
    boot[30] = boot[31] = 0x4E;
    boot[510]           = 0x55;
    boot[511]           = 0xAA;
    return boot;
}

void expect_record(const uint8_t *footer, const uint8_t *record)
{
    for(int copy = 0; copy < 2; copy++)
    {
        const uint8_t *r = footer + IMG_SIGNATURE + copy * IMG_RECORD;

        EXPECT_EQ(0, std::memcmp(r, record, 40)) << "copy " << copy;

        for(int i = 40; i < IMG_RECORD; i++) EXPECT_EQ(0, r[i]);
    }
}
}  // namespace

TEST(DiskImage, WritesDrDosFooterFromBootSector)
{
    uint8_t      footer[IMG_FOOTER];
    img_geometry hd = {80, 2, 18, 512}, dd = {80, 2, 9, 512};

    img_write_footer(footer, &hd, img_device_type(1440), boot_of(hd_record).data());
    EXPECT_EQ(0, std::memcmp(footer, "DiskImage 2.01 (C) 1990,1991 Digital Research Inc.", 51));
    expect_record(footer, hd_record);

    // A 720K disk in a 1.44M drive keeps the drive's type, and its own BPB (5 sectors a FAT here).
    img_write_footer(footer, &dd, img_device_type(1440), boot_of(dd_record).data());
    expect_record(footer, dd_record);
}

TEST(DiskImage, WritesStandardBpbWithoutOne)
{
    uint8_t              footer[IMG_FOOTER];
    img_geometry         hd = {80, 2, 18, 512};
    std::vector<uint8_t> blank(512, 0);
    uint8_t              expected[40];

    std::memcpy(expected, hd_record, 40);
    img_write_footer(footer, &hd, 7, blank.data());
    expect_record(footer, expected);

    // A 720K disk's standard BPB has 3 sectors a FAT.
    img_geometry dd = {80, 2, 9, 512};

    std::memcpy(expected, dd_record, 40);
    expected[18] = 3;
    img_write_footer(footer, &dd, 7, nullptr);
    expect_record(footer, expected);
}

TEST(DiskImage, ReadsFooter)
{
    uint8_t      footer[IMG_FOOTER], type = 0;
    img_geometry hd = {80, 2, 18, 512}, read = {};

    img_write_footer(footer, &hd, 7, nullptr);
    ASSERT_TRUE(img_read_footer(footer, 1474560 + IMG_FOOTER, &read, &type));
    EXPECT_EQ(80, read.cylinders);
    EXPECT_EQ(2, read.heads);
    EXPECT_EQ(18, read.sectors);
    EXPECT_EQ(512, read.sector_size);
    EXPECT_EQ(7, type);

    // The size must be the sectors' and the footer's.
    EXPECT_FALSE(img_read_footer(footer, 1474560, &read, &type));

    // Another version's signature is still DR-DOS's.
    std::memcpy(footer, "DiskImage 2.00 (C) 1990 Digital Research Inc", 46);
    EXPECT_TRUE(img_read_footer(footer, 1474560 + IMG_FOOTER, &read, &type));

    footer[0] = 'X';
    EXPECT_FALSE(img_read_footer(footer, 1474560 + IMG_FOOTER, &read, &type));
}

TEST(DiskImage, GuessesRawGeometry)
{
    img_geometry g = {};

    ASSERT_TRUE(img_guess_geometry(368640, nullptr, &g));
    EXPECT_EQ(40, g.cylinders);
    EXPECT_EQ(9, g.sectors);
    ASSERT_TRUE(img_guess_geometry(2949120, nullptr, &g));
    EXPECT_EQ(36, g.sectors);
    EXPECT_FALSE(img_guess_geometry(1000000, nullptr, &g));

    // A boot sector's BPB wins: 800K, 10 sectors a track.
    std::vector<uint8_t> boot = boot_of(dd_record);

    boot[24] = 10;
    boot[19] = 0x40;
    boot[20] = 0x06;
    ASSERT_TRUE(img_guess_geometry(819200, boot.data(), &g));
    EXPECT_EQ(80, g.cylinders);
    EXPECT_EQ(2, g.heads);
    EXPECT_EQ(10, g.sectors);
}