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
 * @file mbr_tests.cpp
 * @brief Unit tests for MBR partition tables.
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
    int                  fail_at = -1;

    explicit Disk(uint64_t sectors) : bytes(sectors * kSector, 0) {}

    uint64_t sectors() const { return bytes.size() / kSector; }

    uint8_t *sector(uint64_t n) { return &bytes[n * kSector]; }

    static bool read(void *context, uint64_t sector, uint32_t count, void *buffer)
    {
        auto *disk = static_cast<Disk *>(context);

        if(disk->fail_at >= 0 && sector == (uint64_t)disk->fail_at) return false;
        if(sector + count > disk->sectors()) return false;

        std::memcpy(buffer, disk->sector(sector), count * kSector);

        return true;
    }

    void signature(uint64_t n)
    {
        sector(n)[510] = 0x55;
        sector(n)[511] = 0xAA;
    }

    /** Writes partition entry @p index of the boot record at @p n. */
    void entry(uint64_t n, int index, uint8_t type, uint32_t first, uint32_t count, bool active = false)
    {
        uint8_t *e = sector(n) + 446 + index * 16;

        e[0] = active ? 0x80 : 0;
        e[4] = type;
        std::memcpy(e + 8, &first, 4);
        std::memcpy(e + 12, &count, 4);
        signature(n);
    }
};

struct Result
{
    part_status             status;
    part_table              table{};
    std::vector<part_entry> entries;
};

Result scan(Disk &disk, uint32_t max = 16)
{
    Result r;

    r.entries.resize(max);
    r.status = part_scan(Disk::read, &disk, kSector, disk.sectors(), &r.table, r.entries.data(), max);
    r.entries.resize(r.table.count);

    return r;
}

}  // namespace

TEST(Mbr, BlankDiskHasNoTable)
{
    Disk disk(100);
    auto r = scan(disk);

    EXPECT_EQ(r.status, PART_OK);
    EXPECT_EQ(r.table.scheme, PART_SCHEME_NONE);
    EXPECT_EQ(r.table.count, 0u);
}

TEST(Mbr, FatVolumeWithoutTableIsNotAnMbr)
{
    Disk     disk(2880);
    uint8_t *boot = disk.sector(0);

    // A FAT boot sector: jump, OEM name, BPB, and boot code where the partition table would be.
    boot[0] = 0xEB;
    boot[1] = 0x3C;
    boot[2] = 0x90;
    std::memcpy(boot + 3, "MSDOS5.0", 8);
    boot[11] = 0x00;
    boot[12] = 0x02;

    for(int i = 446; i < 510; i++) boot[i] = (uint8_t)(i * 37);

    disk.signature(0);

    auto r = scan(disk);

    EXPECT_EQ(r.table.scheme, PART_SCHEME_NONE);
}

TEST(Mbr, PrimaryPartitions)
{
    Disk disk(10000);

    disk.entry(0, 0, 0x06, 63, 4000, true);
    disk.entry(0, 2, 0x0C, 5000, 3000);
    std::memcpy(disk.sector(0) + 440, "\x78\x56\x34\x12", 4);

    auto r = scan(disk);

    ASSERT_EQ(r.status, PART_OK);
    EXPECT_EQ(r.table.scheme, PART_SCHEME_MBR);
    EXPECT_EQ(r.table.mbr_signature, 0x12345678u);
    ASSERT_EQ(r.table.count, 2u);
    EXPECT_EQ(r.entries[0].number, 1u);
    EXPECT_EQ(r.entries[0].first, 63u);
    EXPECT_EQ(r.entries[0].sectors, 4000u);
    EXPECT_TRUE(r.entries[0].active);
    EXPECT_EQ(r.entries[1].number, 3u) << "numbers follow the table slot";
    EXPECT_EQ(r.entries[1].type, 0x0C);
    EXPECT_FALSE(r.entries[1].logical);
}

TEST(Mbr, LogicalPartitionsInAnExtendedPartition)
{
    Disk disk(20000);

    disk.entry(0, 0, 0x06, 63, 1000);
    disk.entry(0, 1, PART_TYPE_EXTENDED_LBA, 2000, 15000);

    // Three logical partitions, each described by a boot record at the start of its slot.
    disk.entry(2000, 0, 0x06, 63, 1000);                      // 2063-3062
    disk.entry(2000, 1, PART_TYPE_EXTENDED_CHS, 4000, 4000);  // next EBR at 2000+4000
    disk.entry(6000, 0, 0x0B, 63, 2000);                      // 6063-8062
    disk.entry(6000, 1, PART_TYPE_EXTENDED_CHS, 8000, 4000);  // next EBR at 10000
    disk.entry(10000, 0, 0x0E, 2, 3000);                      // 10002-13001

    auto r = scan(disk);

    ASSERT_EQ(r.status, PART_OK);
    ASSERT_EQ(r.table.count, 4u);
    EXPECT_EQ(r.entries[0].number, 1u);
    EXPECT_EQ(r.entries[1].number, 5u);
    EXPECT_TRUE(r.entries[1].logical);
    EXPECT_EQ(r.entries[1].first, 2063u);
    EXPECT_EQ(r.entries[2].number, 6u);
    EXPECT_EQ(r.entries[2].first, 6063u);
    EXPECT_EQ(r.entries[2].type, 0x0B);
    EXPECT_EQ(r.entries[3].number, 7u);
    EXPECT_EQ(r.entries[3].first, 10002u);
}

TEST(Mbr, ExtendedChainLoopsStop)
{
    Disk disk(20000);

    disk.entry(0, 0, PART_TYPE_EXTENDED_LBA, 2000, 15000);
    disk.entry(2000, 0, 0x06, 63, 1000);
    disk.entry(2000, 1, PART_TYPE_EXTENDED_CHS, 0, 4000);  // Points back at itself

    auto r = scan(disk);

    EXPECT_EQ(r.status, PART_OK);
    EXPECT_EQ(r.table.count, 1u);
}

TEST(Mbr, PartitionsOutsideTheDiskAreRejected)
{
    Disk disk(10000);

    disk.entry(0, 0, 0x06, 63, 4000);
    disk.entry(0, 1, 0x06, 8000, 4000);  // Ends past the disk

    auto r = scan(disk);

    EXPECT_EQ(r.table.scheme, PART_SCHEME_NONE) << "an impossible table is not trusted at all";
}

TEST(Mbr, LogicalPartitionsMustStayInsideTheExtendedOne)
{
    Disk disk(20000);

    disk.entry(0, 0, PART_TYPE_EXTENDED_LBA, 2000, 3000);
    disk.entry(2000, 0, 0x06, 63, 5000);  // Runs past the extended partition's end at 5000

    auto r = scan(disk);

    EXPECT_EQ(r.table.count, 0u);
}

TEST(Mbr, TooManyPartitions)
{
    Disk disk(10000);

    disk.entry(0, 0, 0x06, 100, 100);
    disk.entry(0, 1, 0x06, 300, 100);
    disk.entry(0, 2, 0x06, 500, 100);

    auto r = scan(disk, 2);

    EXPECT_EQ(r.status, PART_TOO_MANY);
    EXPECT_EQ(r.table.count, 2u);
}

TEST(Mbr, ReadErrors)
{
    Disk disk(20000);

    disk.entry(0, 0, PART_TYPE_EXTENDED_LBA, 2000, 15000);
    disk.fail_at = 2000;
    EXPECT_EQ(scan(disk).status, PART_IO_ERROR);

    disk.fail_at = 0;
    EXPECT_EQ(scan(disk).status, PART_IO_ERROR);
}

TEST(Mbr, DosTypes)
{
    for(uint8_t t : {0x01, 0x04, 0x06, 0x07, 0x0B, 0x0C, 0x0E, 0xEF}) EXPECT_TRUE(part_type_is_dos(t)) << (int)t;
    for(uint8_t t : {0x00, 0x05, 0x0F, 0x82, 0x83, 0xEE}) EXPECT_FALSE(part_type_is_dos(t)) << (int)t;
}