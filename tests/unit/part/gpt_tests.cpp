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
 * @file gpt_tests.cpp
 * @brief Unit tests for GPT partition tables.
 *
 * The tests build GPT disks in memory, with correct CRCs, and then damage them.
 */

#include <cstring>
#include <vector>

#include <gtest/gtest.h>

#include <base/crc32.h>
#include <part/part.h>

namespace
{

constexpr uint32_t kSector  = 512;
constexpr uint64_t kSectors = 4096;
constexpr uint32_t kEntries = 128;

void put32(uint8_t *p, uint32_t v) { std::memcpy(p, &v, 4); }

void put64(uint8_t *p, uint64_t v) { std::memcpy(p, &v, 8); }

struct GptDisk
{
    std::vector<uint8_t> bytes = std::vector<uint8_t>(kSectors * kSector, 0);

    uint8_t *sector(uint64_t n) { return &bytes[n * kSector]; }

    static bool read(void *context, uint64_t sector, uint32_t count, void *buffer)
    {
        auto *disk = static_cast<GptDisk *>(context);

        if(sector + count > kSectors) return false;

        std::memcpy(buffer, disk->sector(sector), count * kSector);

        return true;
    }

    /** Builds a protective MBR, primary and backup tables, with the partitions given. */
    void build(const std::vector<std::pair<uint64_t, uint64_t>> &partitions)
    {
        uint8_t *mbr = sector(0);

        mbr[446 + 4] = 0xEE;
        put32(mbr + 446 + 8, 1);
        put32(mbr + 446 + 12, (uint32_t)(kSectors - 1));
        mbr[510] = 0x55;
        mbr[511] = 0xAA;

        std::vector<uint8_t> entries(kEntries * 128, 0);

        for(size_t i = 0; i < partitions.size(); i++)
        {
            uint8_t *e = &entries[i * 128];

            std::memcpy(e, i == 0 ? part_guid_efi_system : part_guid_basic_data, 16);
            e[16] = (uint8_t)(i + 1);  // Unique GUID
            put64(e + 32, partitions[i].first);
            put64(e + 40, partitions[i].first + partitions[i].second - 1);

            const char *name = i == 0 ? "EFI" : "DOS64";

            for(int c = 0; name[c]; c++) e[56 + c * 2] = (uint8_t)name[c];
        }

        uint32_t entries_crc = base_crc32(0, entries.data(), entries.size());

        // Primary entries at 2-33, backup entries at the end before the backup header.
        std::memcpy(sector(2), entries.data(), entries.size());
        std::memcpy(sector(kSectors - 33), entries.data(), entries.size());
        header(1, kSectors - 1, 2, entries_crc);
        header(kSectors - 1, 1, kSectors - 33, entries_crc);
    }

    void header(uint64_t at, uint64_t alternate, uint64_t entries_lba, uint32_t entries_crc)
    {
        uint8_t *h = sector(at);

        std::memset(h, 0, kSector);
        std::memcpy(h, "EFI PART", 8);
        put32(h + 8, 0x00010000);
        put32(h + 12, 92);
        put64(h + 24, at);
        put64(h + 32, alternate);
        put64(h + 40, 34);
        put64(h + 48, kSectors - 34);
        std::memcpy(h + 56, "0123456789abcdef", 16);
        put64(h + 72, entries_lba);
        put32(h + 80, kEntries);
        put32(h + 84, 128);
        put32(h + 88, entries_crc);
        put32(h + 16, base_crc32(0, h, 92));
    }
};

struct Result
{
    part_status             status;
    part_table              table{};
    std::vector<part_entry> entries;
};

Result scan(GptDisk &disk)
{
    Result r;

    r.entries.resize(16);
    r.status = part_scan(GptDisk::read, &disk, kSector, kSectors, &r.table, r.entries.data(), 16);
    r.entries.resize(r.table.count);

    return r;
}

}  // namespace

TEST(Gpt, ReadsThePartitions)
{
    GptDisk disk;

    disk.build({
        { 34,  100},
        {200, 3000}
    });

    auto r = scan(disk);

    ASSERT_EQ(r.status, PART_OK);
    EXPECT_EQ(r.table.scheme, PART_SCHEME_GPT);
    EXPECT_FALSE(r.table.gpt_from_backup);
    EXPECT_EQ(0, std::memcmp(r.table.disk_guid, "0123456789abcdef", 16));
    ASSERT_EQ(r.table.count, 2u);
    EXPECT_EQ(r.entries[0].first, 34u);
    EXPECT_EQ(r.entries[0].sectors, 100u);
    EXPECT_EQ(r.entries[0].number, 1u);
    EXPECT_EQ(r.entries[0].type, PART_TYPE_GPT);
    EXPECT_EQ(0, std::memcmp(r.entries[0].type_guid, part_guid_efi_system, 16));
    EXPECT_EQ(r.entries[0].name[0], 'E');
    EXPECT_EQ(r.entries[1].first, 200u);
    EXPECT_EQ(r.entries[1].sectors, 3000u);
    EXPECT_EQ(0, std::memcmp(r.entries[1].type_guid, part_guid_basic_data, 16));
    EXPECT_EQ(r.entries[1].name[4], '4');
}

TEST(Gpt, DamagedPrimaryHeaderUsesTheBackup)
{
    GptDisk disk;

    disk.build({
        {34, 100}
    });
    disk.sector(1)[40] ^= 1;  // Breaks the header CRC

    auto r = scan(disk);

    ASSERT_EQ(r.status, PART_OK);
    EXPECT_TRUE(r.table.gpt_from_backup);
    EXPECT_EQ(r.table.count, 1u);
}

TEST(Gpt, DamagedPrimaryEntriesUseTheBackup)
{
    GptDisk disk;

    disk.build({
        {34, 100}
    });
    disk.sector(2)[32] = 99;  // Changes a partition's start: the entries CRC no longer matches

    auto r = scan(disk);

    ASSERT_EQ(r.status, PART_OK);
    EXPECT_TRUE(r.table.gpt_from_backup);
    ASSERT_EQ(r.table.count, 1u);
    EXPECT_EQ(r.entries[0].first, 34u);
}

TEST(Gpt, BothTablesDamagedIsCorrupt)
{
    GptDisk disk;

    disk.build({
        {34, 100}
    });
    disk.sector(1)[40] ^= 1;
    disk.sector(kSectors - 1)[40] ^= 1;

    auto r = scan(disk);

    EXPECT_EQ(r.status, PART_CORRUPT);
    EXPECT_EQ(r.table.scheme, PART_SCHEME_GPT);
    EXPECT_EQ(r.table.count, 0u);
}

TEST(Gpt, PartitionsOutsideTheUsableAreaAreSkipped)
{
    GptDisk disk;

    disk.build({
        {           34, 100},
        {kSectors - 40, 100}
    });

    auto r = scan(disk);

    ASSERT_EQ(r.status, PART_OK);
    EXPECT_EQ(r.table.count, 1u);
}

TEST(Gpt, HeaderPointingElsewhereIsRejected)
{
    GptDisk disk;

    disk.build({
        {34, 100}
    });

    // A header copied from another LBA: valid CRC, but it says it lives elsewhere.
    uint8_t *h = disk.sector(1);

    put64(h + 24, 7);
    put32(h + 16, 0);
    put32(h + 16, base_crc32(0, h, 92));

    auto r = scan(disk);

    EXPECT_TRUE(r.table.gpt_from_backup);
}