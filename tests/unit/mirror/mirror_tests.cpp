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
 * @file mirror_tests.cpp
 * @brief Tests of the unformat image's header, tables and MIRORSAV.FIL, and of volumes' layouts (lib/mirror).
 */

extern "C"
{
#include <fs/format.h>
#include <mirror/mirror.h>
}

#include <gtest/gtest.h>
#include <cstring>
#include <vector>

namespace
{
/** A volume in memory, for lib/fs's formatters. */
struct Memory
{
    std::vector<uint8_t> bytes;

    explicit Memory(size_t size) : bytes(size, 0) {}

    static bool read(void *context, uint64_t sector, uint32_t count, void *buffer)
    {
        auto *m = static_cast<Memory *>(context);

        std::memcpy(buffer, m->bytes.data() + sector * 512, (size_t)count * 512);
        return true;
    }

    static bool write(void *context, uint64_t sector, uint32_t count, const void *buffer)
    {
        auto *m = static_cast<Memory *>(context);

        std::memcpy(m->bytes.data() + sector * 512, buffer, (size_t)count * 512);
        return true;
    }

    fs_device device()
    {
        fs_device d{};

        d.sector_size = 512;
        d.sectors     = bytes.size() / 512;
        d.read        = read;
        d.write       = write;
        d.context     = this;
        d.allocate    = malloc;
        d.free        = free;
        return d;
    }
};
}  // namespace

TEST(Mirror, HeaderRoundTrip)
{
    mirror_info info{}, back{};
    uint8_t     header[MIRROR_HEADER];

    info.sector_size    = 512;
    info.volume_sectors = 2880;
    info.serial         = 0x12345678;
    info.filesystem     = MIRROR_FAT12;
    info.by             = MIRROR_BY_FORMAT;
    info.year           = 2026;
    info.month          = 12;
    info.day            = 19;
    std::strcpy(info.label, "MYDISK");
    info.range_count  = 1;
    info.run_count    = 2;
    info.data_sectors = 34;
    info.data_crc     = 0xCAFEBABE;

    mirror_header_write(header, &info);
    ASSERT_TRUE(mirror_header_read(header, &back));
    EXPECT_EQ(back.volume_sectors, 2880u);
    EXPECT_EQ(back.serial, 0x12345678u);
    EXPECT_EQ(back.filesystem, MIRROR_FAT12);
    EXPECT_EQ(back.by, MIRROR_BY_FORMAT);
    EXPECT_STREQ(back.label, "MYDISK");
    EXPECT_EQ(back.data_crc, 0xCAFEBABEu);

    // Header, one sector of each table, then the data.
    EXPECT_EQ(mirror_data_start(&back), 3u);
    EXPECT_EQ(mirror_image_sectors(&back), 37u);

    // A changed byte breaks the checksum.
    header[100] ^= 1;
    EXPECT_FALSE(mirror_header_read(header, &back));
    EXPECT_FALSE(mirror_is_header(header));
}

TEST(Mirror, TablesAndSaveFile)
{
    mirror_range ranges[40], back[40];
    uint32_t     count = 0;

    for(uint32_t i = 0; i < 40; i++) ranges[i] = {i * 100ull + 7, i + 1ull};

    std::vector<uint8_t> table(mirror_table_sectors(40, 512) * 512);

    EXPECT_EQ(mirror_table_sectors(40, 512), 2u);
    mirror_table_write(table.data(), ranges, 40, 512);
    mirror_table_read(table.data(), back, 40);
    EXPECT_EQ(std::memcmp(ranges, back, sizeof(ranges)), 0);

    uint8_t save[MIRROR_HEADER];

    ASSERT_TRUE(mirror_save_write(save, ranges, 3));
    ASSERT_TRUE(mirror_save_read(save, back, 40, &count));
    EXPECT_EQ(count, 3u);
    EXPECT_EQ(back[2].sector, 207u);
    EXPECT_FALSE(mirror_save_write(save, ranges, 40)) << "more runs than the sector holds";

    save[30] ^= 1;
    EXPECT_FALSE(mirror_save_read(save, back, 40, &count));
}

TEST(Mirror, LayoutOfAFloppy)
{
    Memory                floppy(1474560);
    fs_device             device  = floppy.device();
    fs_fat_format_options options = {};
    mirror_layout         layout;

    options.label = "FLOPPY";
    ASSERT_EQ(fs_fat_format(&device, &options), FS_OK);
    ASSERT_TRUE(mirror_layout_read(floppy.bytes.data(), 512, &layout));
    EXPECT_EQ(layout.filesystem, MIRROR_FAT12);
    EXPECT_EQ(layout.sectors, 2880u);
    EXPECT_EQ(layout.system_sectors, 33u) << "1 reserved, 2 FATs of 9, 14 of root directory";
    EXPECT_EQ(layout.cluster_sectors, 1u);
    EXPECT_STREQ(layout.label, "FLOPPY");
    EXPECT_EQ(mirror_head_sectors(&layout, 4), 37u);
    EXPECT_EQ(mirror_head_sectors(&layout, 100000), 2880u) << "never past the volume";
}

TEST(Mirror, LayoutOfFat32AndExfat)
{
    Memory                disk(64 * 1024 * 1024);
    fs_device             device = disk.device();
    fs_fat_format_options fat    = {};
    mirror_layout         layout;

    fat.type = 32;
    ASSERT_EQ(fs_fat_format(&device, &fat), FS_OK);
    ASSERT_TRUE(mirror_layout_read(disk.bytes.data(), 512, &layout));
    EXPECT_EQ(layout.filesystem, MIRROR_FAT32);

    const uint8_t *b = disk.bytes.data();

    EXPECT_EQ(layout.system_sectors, (uint64_t)(b[14] | b[15] << 8) + 2ull * (b[36] | b[37] << 8 | b[38] << 16));

    fs_exfat_format_options exfat = {};

    ASSERT_EQ(fs_exfat_format(&device, &exfat), FS_OK);
    ASSERT_TRUE(mirror_layout_read(disk.bytes.data(), 512, &layout));
    EXPECT_EQ(layout.filesystem, MIRROR_EXFAT);
    EXPECT_EQ(layout.system_sectors, (uint64_t)(b[88] | b[89] << 8 | b[90] << 16 | b[91] << 24));
    EXPECT_EQ(layout.sectors, 131072u);

    disk.bytes[510] = 0;
    EXPECT_FALSE(mirror_layout_read(disk.bytes.data(), 512, &layout));
}

TEST(Mirror, RunsOutsideTheFormatsArea)
{
    // A file of three runs; a format writes sectors 0 to 99 and 150 to 159.
    mirror_range runs[] = {
        { 50, 100},
        {200,  10},
        {155,  20}
    };
    mirror_range avoid[] = {
        {  0, 100},
        {150,  10}
    };
    mirror_range out[8];
    uint64_t     at[8], total;
    uint32_t     n = mirror_runs_outside(runs, 3, avoid, 2, out, at, 8, &total);

    ASSERT_EQ(n, 3u);
    EXPECT_EQ(out[0].sector, 100u) << "sectors 50 to 99 are the format's";
    EXPECT_EQ(out[0].count, 50u);
    EXPECT_EQ(at[0], 50u) << "the file's 51st sector";
    EXPECT_EQ(out[1].sector, 200u);
    EXPECT_EQ(at[1], 100u);
    EXPECT_EQ(out[2].sector, 160u) << "155 to 159 are the format's";
    EXPECT_EQ(out[2].count, 15u);
    EXPECT_EQ(at[2], 115u);
    EXPECT_EQ(total, 50u + 10u + 15u);

    // Nothing to avoid: the runs as they are.
    EXPECT_EQ(mirror_runs_outside(runs, 3, nullptr, 0, out, at, 8, &total), 3u);
    EXPECT_EQ(total, 130u);
}

TEST(Mirror, PartitionRecords)
{
    std::vector<uint8_t> sector(512, 0);
    mirror_partn         record{}, back{};
    uint8_t              bytes[MIRROR_PARTN_RECORD];

    // An MBR disk: sector 0 alone.
    mirror_partn_ranges(sector.data(), 512, 1000000, &record);
    ASSERT_EQ(record.range_count, 1u);
    EXPECT_EQ(record.ranges[0].count, 1u);

    // A GPT disk: the MBR, the header and 32 sectors of entries, and the backup at the end.
    std::memcpy(sector.data(), "EFI PART", 8);
    mirror_partn_ranges(sector.data(), 512, 1000000, &record);
    ASSERT_EQ(record.range_count, 2u);
    EXPECT_EQ(record.ranges[0].count, 34u);
    EXPECT_EQ(record.ranges[1].sector, 1000000u - 33u);
    EXPECT_EQ(record.ranges[1].count, 33u);

    record.disk     = 0x80;
    record.data_crc = 77;
    mirror_partn_write(bytes, &record);
    ASSERT_TRUE(mirror_partn_read(bytes, &back));
    EXPECT_EQ(back.disk, 0x80);
    EXPECT_EQ(back.sectors, 1000000u);
    EXPECT_EQ(back.ranges[1].sector, record.ranges[1].sector);
    EXPECT_EQ(back.data_crc, 77u);

    bytes[20] ^= 1;
    EXPECT_FALSE(mirror_partn_read(bytes, &back));
}