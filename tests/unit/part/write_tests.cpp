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
 * @file write_tests.cpp
 * @brief Unit tests for writing MBR and GPT partition tables.
 */

#include <cstring>
#include <vector>

#include <gtest/gtest.h>

#include <part/part.h>

namespace
{

constexpr uint32_t kSector = 512;

struct Disk
{
    std::vector<uint8_t> bytes;

    explicit Disk(uint64_t sectors) : bytes(sectors * kSector, 0) {}

    uint64_t sectors() const { return bytes.size() / kSector; }

    uint8_t *sector(uint64_t n) { return &bytes[n * kSector]; }

    static bool read(void *context, uint64_t sector, uint32_t count, void *buffer)
    {
        auto *disk = static_cast<Disk *>(context);

        if((sector + count) * kSector > disk->bytes.size()) return false;

        std::memcpy(buffer, disk->sector(sector), count * kSector);
        return true;
    }

    static bool write(void *context, uint64_t sector, uint32_t count, const void *buffer)
    {
        auto *disk = static_cast<Disk *>(context);

        if((sector + count) * kSector > disk->bytes.size()) return false;

        std::memcpy(disk->sector(sector), buffer, count * kSector);
        return true;
    }
};

part_status scan(Disk &disk, part_table &table, part_entry *entries, uint32_t max)
{ return part_scan(Disk::read, &disk, kSector, disk.sectors(), &table, entries, max); }

}  // namespace

TEST(PartWrite, PrimaryPartitions)
{
    Disk     disk(100000);
    part_mbr mbr = {};

    mbr.signature  = 0x12345678;
    mbr.primary[0] = {2048, 20000, 0x0E, true, 0};
    mbr.primary[2] = {30000, 10000, 0x0C, false, 0};

    ASSERT_EQ(part_mbr_write(Disk::read, Disk::write, &disk, kSector, disk.sectors(), &mbr), PART_OK);

    // A blank disk gets the INT 18h stub.
    EXPECT_EQ(disk.sector(0)[0], 0xCD);
    EXPECT_EQ(disk.sector(0)[1], 0x18);

    part_table table;
    part_entry entries[8];

    ASSERT_EQ(scan(disk, table, entries, 8), PART_OK);
    EXPECT_EQ(table.scheme, PART_SCHEME_MBR);
    EXPECT_EQ(table.mbr_signature, 0x12345678u);
    ASSERT_EQ(table.count, 2u);
    EXPECT_EQ(entries[0].first, 2048u);
    EXPECT_EQ(entries[0].sectors, 20000u);
    EXPECT_TRUE(entries[0].active);
    EXPECT_EQ(entries[0].type, 0x0E);
    EXPECT_EQ(entries[1].number, 3u);
    EXPECT_EQ(entries[1].type, 0x0C);
}

TEST(PartWrite, KeepsBootCode)
{
    Disk     disk(100000);
    part_mbr mbr = {};

    mbr.primary[0] = {2048, 1000, 0x06, false, 0};
    ASSERT_EQ(part_mbr_write(Disk::read, Disk::write, &disk, kSector, disk.sectors(), &mbr), PART_OK);

    disk.sector(0)[0]   = 0xEB;
    disk.sector(0)[100] = 0x42;
    mbr.primary[1]      = {4096, 1000, 0x06, false, 0};
    ASSERT_EQ(part_mbr_write(Disk::read, Disk::write, &disk, kSector, disk.sectors(), &mbr), PART_OK);

    EXPECT_EQ(disk.sector(0)[0], 0xEB);
    EXPECT_EQ(disk.sector(0)[100], 0x42);
}

TEST(PartWrite, LogicalPartitions)
{
    Disk     disk(200000);
    part_mbr mbr = {};

    mbr.primary[0]    = {2048, 20000, 0x0E, true, 0};
    mbr.primary[1]    = {30000, 100000, PART_TYPE_EXTENDED_LBA, false, 0};
    mbr.logical_count = 3;
    mbr.logical[0]    = {30000 + 2048, 10000, 0x0E, false, 30000};
    mbr.logical[1]    = {50000 + 2048, 20000, 0x0C, false, 50000};
    mbr.logical[2]    = {80000 + 2048, 30000, 0x0E, false, 80000};

    ASSERT_EQ(part_mbr_write(Disk::read, Disk::write, &disk, kSector, disk.sectors(), &mbr), PART_OK);

    part_table table;
    part_entry entries[8];

    ASSERT_EQ(scan(disk, table, entries, 8), PART_OK);
    ASSERT_EQ(table.count, 4u);
    EXPECT_EQ(entries[1].number, 5u);
    EXPECT_TRUE(entries[1].logical);
    EXPECT_EQ(entries[1].first, 32048u);
    EXPECT_EQ(entries[2].first, 52048u);
    EXPECT_EQ(entries[2].type, 0x0C);
    EXPECT_EQ(entries[3].number, 7u);
    EXPECT_EQ(entries[3].sectors, 30000u);

    // Read back as FDISK sees it: the extended partition and each record's place.
    part_mbr    back;
    part_scheme scheme;

    ASSERT_EQ(part_mbr_read(Disk::read, &disk, kSector, disk.sectors(), &back, &scheme), PART_OK);
    EXPECT_EQ(scheme, PART_SCHEME_MBR);
    EXPECT_EQ(back.primary[1].type, PART_TYPE_EXTENDED_LBA);
    EXPECT_EQ(back.primary[1].sectors, 100000u);
    ASSERT_EQ(back.logical_count, 3u);
    EXPECT_EQ(back.logical[1].ebr, 50000u);
    EXPECT_EQ(back.logical[2].first, 82048u);
}

TEST(PartWrite, EmptyExtendedPartition)
{
    Disk     disk(100000);
    part_mbr mbr = {};

    mbr.primary[0] = {2048, 50000, PART_TYPE_EXTENDED_LBA, false, 0};
    ASSERT_EQ(part_mbr_write(Disk::read, Disk::write, &disk, kSector, disk.sectors(), &mbr), PART_OK);
    EXPECT_EQ(disk.sector(2048)[510], 0x55);

    part_mbr    back;
    part_scheme scheme;

    ASSERT_EQ(part_mbr_read(Disk::read, &disk, kSector, disk.sectors(), &back, &scheme), PART_OK);
    EXPECT_EQ(back.primary[0].sectors, 50000u);
    EXPECT_EQ(back.logical_count, 0u);

    // Deleting every partition leaves an empty table.
    mbr = {};
    ASSERT_EQ(part_mbr_write(Disk::read, Disk::write, &disk, kSector, disk.sectors(), &mbr), PART_OK);
    ASSERT_EQ(part_mbr_read(Disk::read, &disk, kSector, disk.sectors(), &back, &scheme), PART_OK);
    EXPECT_EQ(back.primary[0].sectors, 0u);
}

TEST(PartWrite, Gpt)
{
    Disk          disk(100000);
    const uint8_t guid[16]   = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    part_entry    entries[2] = {};
    uint64_t      first, last;

    part_gpt_usable(kSector, disk.sectors(), &first, &last);
    EXPECT_EQ(first, 34u);
    EXPECT_EQ(last, disk.sectors() - 34);

    entries[0].number  = 1;
    entries[0].first   = 2048;
    entries[0].sectors = 20000;
    std::memcpy(entries[0].type_guid, part_guid_efi_system, 16);
    entries[0].unique_guid[0] = 0xAA;
    entries[0].name[0]        = 'E';
    entries[0].name[1]        = 'S';
    entries[0].name[2]        = 'P';
    entries[1].number         = 3;
    entries[1].first          = 30000;
    entries[1].sectors        = 50000;
    std::memcpy(entries[1].type_guid, part_guid_basic_data, 16);

    ASSERT_EQ(part_gpt_write(Disk::write, &disk, kSector, disk.sectors(), guid, entries, 2, 0), PART_OK);

    part_table table;
    part_entry found[8];

    ASSERT_EQ(scan(disk, table, found, 8), PART_OK);
    EXPECT_EQ(table.scheme, PART_SCHEME_GPT);
    EXPECT_FALSE(table.gpt_from_backup);
    EXPECT_EQ(std::memcmp(table.disk_guid, guid, 16), 0);
    ASSERT_EQ(table.count, 2u);
    EXPECT_EQ(found[0].first, 2048u);
    EXPECT_EQ(std::memcmp(found[0].type_guid, part_guid_efi_system, 16), 0);
    EXPECT_EQ(found[0].name[2], 'P');
    EXPECT_EQ(found[1].number, 3u);
    EXPECT_EQ(found[1].sectors, 50000u);

    // The backup takes over when the primary header is damaged.
    disk.sector(1)[0] = 'X';
    ASSERT_EQ(scan(disk, table, found, 8), PART_OK);
    EXPECT_TRUE(table.gpt_from_backup);
    EXPECT_EQ(table.count, 2u);

    // part_mbr_read() sees a GPT disk, and no MBR partitions.
    part_mbr    mbr;
    part_scheme scheme;

    ASSERT_EQ(part_mbr_read(Disk::read, &disk, kSector, disk.sectors(), &mbr, &scheme), PART_OK);
    EXPECT_EQ(scheme, PART_SCHEME_GPT);
}