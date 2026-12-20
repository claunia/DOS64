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
 * @file layout_tests.cpp
 * @brief Tests of SETUP's partition layouts: erasing a disk, free space, a partition there is, and the sizes each
 * file system takes.
 */

#include <fs/format.h>

#include "disk.h"

namespace
{
constexpr uint64_t MiB = 1024 * 1024;

uint32_t seed = 1;

layout_plan plan_for(const layout_disk *disk, const layout_choice &choice, layout_status expected = LAYOUT_OK)
{
    layout_plan plan;

    EXPECT_EQ(layout_make(disk, &choice, test_random, &seed, &plan), expected);
    return plan;
}

layout_choice erase(part_scheme scheme, layout_fs fs, uint64_t sectors = 0)
{ return layout_choice{LAYOUT_ERASE, scheme, 0, 0, fs, sectors}; }

/** Adds an MBR primary partition, as FDISK would have. */
void add_mbr(Disk &disk, std::vector<part_mbr_slot> slots)
{
    part_mbr mbr{};

    mbr.signature = 0x12345678;

    for(size_t i = 0; i < slots.size(); i++) mbr.primary[i] = slots[i];

    ASSERT_EQ(part_mbr_write(Image::read, Image::write, &disk.image, 512, disk.sectors(), &mbr), PART_OK);
}

part_entry gpt_entry(uint32_t number, uint64_t first, uint64_t sectors, const uint8_t *type)
{
    part_entry e{};

    e.number  = number;
    e.first   = first;
    e.sectors = sectors;
    e.type    = PART_TYPE_GPT;
    std::memcpy(e.type_guid, type, 16);
    e.unique_guid[0] = (uint8_t)number;
    return e;
}

const uint8_t linux_guid[16] = {0xAF, 0x3D, 0xC6, 0x0F, 0x83, 0x84, 0x72, 0x47,
                                0x8E, 0x79, 0x3D, 0x69, 0xD8, 0x47, 0x7D, 0xE4};
}  // namespace

TEST(SetupLayout, EraseGptFat32)
{
    Disk        disk(256);
    layout_plan plan = plan_for(disk.read(), erase(PART_SCHEME_GPT, LAYOUT_FAT32));

    EXPECT_TRUE(plan.write_table);
    EXPECT_TRUE(plan.has_esp);
    EXPECT_TRUE(plan.new_esp);
    EXPECT_EQ(plan.system.first, 2048u);
    EXPECT_EQ(plan.system.number, 1u);
    EXPECT_EQ(plan.esp.number, 2u);
    EXPECT_EQ(plan.esp.sectors, 8 * MiB / 512);
    // The EFI System partition right after the system one, which takes the rest on MiB boundaries.
    EXPECT_EQ(plan.esp.first, plan.system.first + plan.system.sectors);
    EXPECT_EQ((plan.esp.first + plan.esp.sectors) % 2048, 0u);
    EXPECT_GT(plan.esp.first + plan.esp.sectors + 2048, disk.sectors() - 34);

    disk.write(plan);

    layout_disk *read = disk.read();

    ASSERT_EQ(read->scheme, PART_SCHEME_GPT);
    ASSERT_EQ(read->count, 2u);
    EXPECT_EQ(read->entries[0].first, plan.system.first);
    EXPECT_EQ(read->entries[0].sectors, plan.system.sectors);
    EXPECT_EQ(std::memcmp(read->entries[0].type_guid, part_guid_basic_data, 16), 0);
    EXPECT_TRUE(layout_is_esp(&read->entries[1]));
    // Boot entries find the partitions by their GUIDs.
    EXPECT_EQ(std::memcmp(read->entries[0].unique_guid, plan.system.signature, 16), 0);
    EXPECT_EQ(std::memcmp(read->entries[1].unique_guid, plan.esp.signature, 16), 0);
    EXPECT_TRUE(plan.system.gpt);
}

TEST(SetupLayout, EraseMbrExfat)
{
    Disk        disk(128);
    layout_plan plan = plan_for(disk.read(), erase(PART_SCHEME_MBR, LAYOUT_EXFAT));

    // The EFI System partition first, as the firmware cannot read exFAT.
    EXPECT_EQ(plan.esp.first, 2048u);
    EXPECT_EQ(plan.system.first, 2048u + 8 * MiB / 512);
    EXPECT_EQ(plan.esp.number, 1u);
    EXPECT_EQ(plan.system.number, 2u);
    EXPECT_FALSE(plan.system.gpt);

    disk.write(plan);

    layout_disk *read = disk.read();

    ASSERT_EQ(read->scheme, PART_SCHEME_MBR);
    ASSERT_EQ(read->count, 2u);
    EXPECT_EQ(read->entries[0].type, 0xEF);
    EXPECT_EQ(read->entries[1].type, 0x07);
    EXPECT_TRUE(read->entries[1].active);
    EXPECT_NE(read->mbr.signature, 0u);
    EXPECT_EQ(std::memcmp(&read->mbr.signature, plan.system.signature, 4), 0);
    EXPECT_EQ(read->entries[1].first + read->entries[1].sectors, disk.sectors());
}

TEST(SetupLayout, MbrReplacesGpt)
{
    Disk disk(64);

    disk.write(plan_for(disk.read(), erase(PART_SCHEME_GPT, LAYOUT_FAT16)));
    disk.write(plan_for(disk.read(), erase(PART_SCHEME_MBR, LAYOUT_FAT16)));

    // No GPT header is left at either end.
    EXPECT_NE(std::memcmp(&disk.image.bytes[512], "EFI PART", 8), 0);
    EXPECT_NE(std::memcmp(&disk.image.bytes[disk.image.bytes.size() - 512], "EFI PART", 8), 0);
    EXPECT_EQ(disk.read()->scheme, PART_SCHEME_MBR);
    EXPECT_EQ(disk.read()->count, 2u);
}

TEST(SetupLayout, Fat16StopsAt2GiB)
{
    // A sparse disk would do as well: only the tables are written.
    Disk        disk(3000);
    layout_plan plan = plan_for(disk.read(), erase(PART_SCHEME_MBR, LAYOUT_FAT16));

    EXPECT_EQ(plan.system.sectors, 2047 * MiB / 512);
    EXPECT_EQ(plan.esp.first, plan.system.first + plan.system.sectors);
}

TEST(SetupLayout, Sizes)
{
    Disk disk(128);

    EXPECT_EQ(plan_for(disk.read(), erase(PART_SCHEME_GPT, LAYOUT_FAT16, 50 * MiB / 512)).system.sectors,
              50 * MiB / 512);
    // Rounded up to a MiB.
    EXPECT_EQ(plan_for(disk.read(), erase(PART_SCHEME_GPT, LAYOUT_FAT16, 50 * MiB / 512 + 1)).system.sectors,
              51 * MiB / 512);
    plan_for(disk.read(), erase(PART_SCHEME_GPT, LAYOUT_FAT16, 4 * MiB / 512), LAYOUT_TOO_SMALL);
    plan_for(disk.read(), erase(PART_SCHEME_GPT, LAYOUT_FAT16, 200 * MiB / 512), LAYOUT_NO_SPACE);
    // FAT32 needs 65525 clusters.
    plan_for(disk.read(), erase(PART_SCHEME_GPT, LAYOUT_FAT32, 20 * MiB / 512), LAYOUT_TOO_SMALL);

    Disk small(30);

    plan_for(small.read(), erase(PART_SCHEME_GPT, LAYOUT_FAT32), LAYOUT_TOO_SMALL);
}

TEST(SetupLayout, FileSystemLimitsFormat)
{
    // The smallest and largest sizes each file system takes are ones lib/fs formats, with the type asked.
    struct Case
    {
        layout_fs   fs;
        uint32_t    sector_size;
        bool        largest;
        const char *type;
    } cases[] = {
        {LAYOUT_FAT16,  512, false, "FAT16"},
        {LAYOUT_FAT16,  512,  true, "FAT16"},
        {LAYOUT_FAT16, 4096, false, "FAT16"},
        {LAYOUT_FAT32,  512, false, "FAT32"},
        {LAYOUT_FAT32, 4096, false, "FAT32"},
        {LAYOUT_EXFAT,  512, false, "exFAT"},
    };

    for(const Case &c : cases)
    {
        uint64_t min, max;

        layout_fs_limits(c.fs, c.sector_size, &min, &max);

        uint64_t sectors = c.largest ? max : min;
        Image    image;

        image.sector_size = c.sector_size;
        image.bytes.assign(sectors * c.sector_size, 0);

        fs_device  device = image.device();
        fs_volume *volume;

        ASSERT_EQ(install_format(&device, c.fs, "DOS64", 2048), FS_OK) << c.type << " " << c.sector_size;
        ASSERT_EQ(fs_mount(&device, (const fs_driver *const[]){&fs_fat_driver, &fs_exfat_driver, nullptr}, &volume),
                  FS_OK);

        fs_volume_info info;

        ASSERT_EQ(volume->driver->info(volume, &info), FS_OK);
        EXPECT_STREQ(info.type, c.type) << c.sector_size << (c.largest ? " largest" : " smallest");
        EXPECT_EQ(info.cluster_size, install_cluster_size(c.fs, c.sector_size, sectors)) << c.type;
        fs_unmount(volume);
    }
}

TEST(SetupLayout, ClusterSizes)
{
    // As lib/fs chooses them, for the room the components take.
    for(uint64_t mib : {40, 300, 1000, 9000})
        for(layout_fs fs : {LAYOUT_FAT16, LAYOUT_FAT32, LAYOUT_EXFAT})
        {
            uint64_t min, max, sectors = mib * MiB / 512;

            layout_fs_limits(fs, 512, &min, &max);

            if(sectors < min || sectors > max || mib > 1000) continue;

            Image image;

            image.bytes.assign(sectors * 512, 0);

            fs_device  device = image.device();
            fs_volume *volume;

            ASSERT_EQ(install_format(&device, fs, nullptr, 0), FS_OK);
            ASSERT_EQ(fs_mount(&device, (const fs_driver *const[]){&fs_fat_driver, &fs_exfat_driver, nullptr}, &volume),
                      FS_OK);

            fs_volume_info info;

            volume->driver->info(volume, &info);
            EXPECT_EQ(info.cluster_size, install_cluster_size(fs, 512, sectors)) << mib << " MiB " << info.type;
            fs_unmount(volume);
        }
}

TEST(SetupLayout, FreeSpaceOnMbr)
{
    Disk disk(512);

    add_mbr(disk,
            {
                {  1 * MiB / 512,  99 * MiB / 512, 0x0C,  true, 0},
                {200 * MiB / 512, 100 * MiB / 512, 0x83, false, 0}
    });

    layout_disk  *read = disk.read();
    layout_region regions[8];

    ASSERT_EQ(layout_free(read, regions, 8), 2u);
    EXPECT_EQ(regions[0].first, 100 * MiB / 512);
    EXPECT_EQ(regions[0].sectors, 100 * MiB / 512);
    EXPECT_EQ(regions[1].first, 300 * MiB / 512);
    EXPECT_EQ(regions[1].sectors, 212 * MiB / 512);

    layout_plan plan = plan_for(read, layout_choice{LAYOUT_FREE, PART_SCHEME_NONE, 1, 0, LAYOUT_FAT32, 0});

    EXPECT_EQ(plan.system.first, 300 * MiB / 512);
    EXPECT_EQ(plan.system.number, 3u);
    EXPECT_EQ(plan.esp.number, 4u);
    EXPECT_TRUE(plan.new_esp);
    // The disk keeps its signature, and the old partitions their places.
    EXPECT_EQ(std::memcmp(plan.system.signature, "\x78\x56\x34\x12", 4), 0);

    disk.write(plan);
    read = disk.read();

    ASSERT_EQ(read->count, 4u);
    EXPECT_EQ(read->entries[0].first, 1 * MiB / 512);
    EXPECT_EQ(read->entries[1].type, 0x83);
    EXPECT_EQ(read->entries[2].type, 0x0C);
    EXPECT_EQ(read->entries[3].type, 0xEF);

    // No primary slot is left.
    plan_for(read, layout_choice{LAYOUT_FREE, PART_SCHEME_NONE, 0, 0, LAYOUT_FAT32, 0}, LAYOUT_NO_SLOT);
    plan_for(read, layout_choice{LAYOUT_FREE, PART_SCHEME_NONE, 5, 0, LAYOUT_FAT32, 0}, LAYOUT_NOT_FOUND);
}

TEST(SetupLayout, FreeSpaceKeepsTheEsp)
{
    Disk                    disk(256);
    uint8_t                 guid[16] = {1, 2, 3};
    uint64_t                esp      = 8 * MiB / 512;
    std::vector<part_entry> entries  = {gpt_entry(1, 2048, esp, part_guid_efi_system),
                                        gpt_entry(2, 2048 + esp, 50 * MiB / 512, linux_guid)};

    ASSERT_EQ(part_gpt_write(Image::write, &disk.image, 512, disk.sectors(), guid, entries.data(), 2, 0), PART_OK);

    layout_plan plan = plan_for(disk.read(), layout_choice{LAYOUT_FREE, PART_SCHEME_NONE, 0, 0, LAYOUT_EXFAT, 0});

    EXPECT_TRUE(plan.has_esp);
    EXPECT_FALSE(plan.new_esp);
    EXPECT_EQ(plan.esp.first, 2048u);
    EXPECT_EQ(plan.esp.number, 1u);
    EXPECT_EQ(plan.system.first, 2048 + esp + 50 * MiB / 512);
    EXPECT_EQ(plan.system.number, 3u);

    disk.write(plan);
    EXPECT_EQ(disk.read()->count, 3u);
}

TEST(SetupLayout, PartitionThereIs)
{
    Disk disk(512);

    add_mbr(disk,
            {
                {  1 * MiB / 512,  99 * MiB / 512, 0x06, false, 0},
                {100 * MiB / 512, 100 * MiB / 512, 0x0F, false, 0}
    });

    layout_disk *read = disk.read();

    // FAT16 again: its type, without LBA, stands for FAT16 as it is.
    EXPECT_FALSE(plan_for(read, layout_choice{LAYOUT_PARTITION, PART_SCHEME_NONE, 0, 1, LAYOUT_FAT16, 0}).write_table);

    // FAT32 on the FAT16 partition: its type changes. There is no EFI System partition: the loader goes on it.
    layout_plan plan = plan_for(read, layout_choice{LAYOUT_PARTITION, PART_SCHEME_NONE, 0, 1, LAYOUT_FAT32, 0});

    EXPECT_TRUE(plan.write_table);
    EXPECT_FALSE(plan.has_esp);
    EXPECT_EQ(plan.system.first, 2048u);
    EXPECT_EQ(plan.system.number, 1u);

    disk.write(plan);
    EXPECT_EQ(disk.read()->entries[0].type, 0x0C);

    // The same again changes nothing.
    EXPECT_FALSE(
        plan_for(disk.read(), layout_choice{LAYOUT_PARTITION, PART_SCHEME_NONE, 0, 1, LAYOUT_FAT32, 0}).write_table);

    // Not the extended partition, which part_scan does not list, nor exFAT keeping its files without an EFI System
    // partition.
    plan_for(read, layout_choice{LAYOUT_PARTITION, PART_SCHEME_NONE, 0, 2, LAYOUT_FAT32, 0}, LAYOUT_NOT_FOUND);
    plan_for(read, layout_choice{LAYOUT_PARTITION, PART_SCHEME_NONE, 0, 1, LAYOUT_EXFAT, 0, true}, LAYOUT_NO_ESP);
    plan_for(read, layout_choice{LAYOUT_PARTITION, PART_SCHEME_NONE, 0, 9, LAYOUT_FAT32, 0}, LAYOUT_NOT_FOUND);
}

TEST(SetupLayout, GptPartitionBecomesBasicData)
{
    Disk                    disk(256);
    uint8_t                 guid[16] = {9};
    uint64_t                esp      = 8 * MiB / 512;
    std::vector<part_entry> entries  = {gpt_entry(1, 2048, esp, part_guid_efi_system),
                                        gpt_entry(3, 2048 + esp, 100 * MiB / 512, linux_guid)};

    ASSERT_EQ(part_gpt_write(Image::write, &disk.image, 512, disk.sectors(), guid, entries.data(), 2, 0), PART_OK);

    layout_disk *read = disk.read();

    plan_for(read, layout_choice{LAYOUT_PARTITION, PART_SCHEME_NONE, 0, 1, LAYOUT_FAT32, 0}, LAYOUT_WRONG_KIND);

    layout_plan plan = plan_for(read, layout_choice{LAYOUT_PARTITION, PART_SCHEME_NONE, 0, 3, LAYOUT_EXFAT, 0});

    EXPECT_TRUE(plan.write_table);
    EXPECT_TRUE(plan.has_esp);
    EXPECT_FALSE(plan.new_esp);
    EXPECT_EQ(plan.system.number, 3u);
    EXPECT_EQ(plan.system.signature[0], 3);

    disk.write(plan);
    read = disk.read();
    EXPECT_EQ(std::memcmp(read->entries[1].type_guid, part_guid_basic_data, 16), 0);
    EXPECT_EQ(read->entries[1].number, 3u);
}

TEST(SetupLayout, LargeSectors)
{
    Disk        disk(512, 4096);
    layout_plan plan = plan_for(disk.read(), erase(PART_SCHEME_GPT, LAYOUT_FAT32));

    EXPECT_EQ(plan.system.first, 256u);
    EXPECT_EQ(plan.esp.sectors, 2048u);

    disk.write(plan);

    layout_disk *read = disk.read();

    ASSERT_EQ(read->count, 2u);
    EXPECT_EQ(read->entries[0].sectors, plan.system.sectors);
}

TEST(SetupLayout, NoTable)
{
    Disk          disk(64);
    layout_region regions[4];

    // A blank disk has no free space to use, only the whole disk.
    EXPECT_EQ(layout_free(disk.read(), regions, 4), 0u);
    plan_for(disk.read(), layout_choice{LAYOUT_FREE, PART_SCHEME_NONE, 0, 0, LAYOUT_FAT16, 0}, LAYOUT_NOT_FOUND);
    plan_for(disk.read(), erase(PART_SCHEME_GPT, LAYOUT_FAT16));
}

TEST(SetupLayout, ExfatPartitionMakesItsEsp)
{
    Disk disk(512);

    add_mbr(disk,
            {
                {  1 * MiB / 512,  99 * MiB / 512, 0x06, false, 0},
                {200 * MiB / 512, 100 * MiB / 512, 0x83, false, 0}
    });

    // Formatted as exFAT on a disk without an EFI System partition: its first 8 MiB become one.
    layout_plan plan = plan_for(disk.read(), layout_choice{LAYOUT_PARTITION, PART_SCHEME_NONE, 0, 1, LAYOUT_EXFAT, 0});

    EXPECT_TRUE(plan.write_table);
    EXPECT_TRUE(plan.has_esp);
    EXPECT_TRUE(plan.new_esp);
    EXPECT_EQ(plan.esp.first, 2048u);
    EXPECT_EQ(plan.esp.sectors, 8 * MiB / 512);
    EXPECT_EQ(plan.esp.number, 3u);
    EXPECT_EQ(plan.system.first, 9 * MiB / 512);
    EXPECT_EQ(plan.system.sectors, 91 * MiB / 512);
    EXPECT_EQ(plan.system.number, 1u);

    disk.write(plan);

    layout_disk *read = disk.read();

    ASSERT_EQ(read->count, 3u);
    EXPECT_EQ(read->entries[0].first, 9 * MiB / 512);
    EXPECT_EQ(read->entries[0].type, 0x07);
    EXPECT_EQ(read->entries[1].type, 0x83);
    EXPECT_EQ(read->entries[2].first, 2048u);
    EXPECT_TRUE(layout_is_esp(&read->entries[2]));

    // With it there, exFAT on the other partition takes it as it is.
    plan = plan_for(read, layout_choice{LAYOUT_PARTITION, PART_SCHEME_NONE, 0, 2, LAYOUT_EXFAT, 0});
    EXPECT_FALSE(plan.new_esp);
    EXPECT_EQ(plan.system.first, 200 * MiB / 512);
}

TEST(SetupLayout, ExfatPartitionWithoutRoomForAnEsp)
{
    // Every primary slot taken.
    Disk full(512);

    add_mbr(full, {
                      {  1 * MiB / 512, 99 * MiB / 512, 0x06, false, 0},
                      {100 * MiB / 512, 99 * MiB / 512, 0x06, false, 0},
                      {200 * MiB / 512, 99 * MiB / 512, 0x06, false, 0},
                      {300 * MiB / 512, 99 * MiB / 512, 0x06, false, 0}
    });
    plan_for(full.read(), layout_choice{LAYOUT_PARTITION, PART_SCHEME_NONE, 0, 2, LAYOUT_EXFAT, 0}, LAYOUT_NO_ESP);
    EXPECT_EQ(
        plan_for(full.read(), layout_choice{LAYOUT_PARTITION, PART_SCHEME_NONE, 0, 2, LAYOUT_FAT32, 0}).system.sectors,
        99 * MiB / 512);

    // A logical drive: the EFI System partition would have to be a primary one beside it.
    Disk     logical(512);
    part_mbr mbr{};

    mbr.signature     = 0x12345678;
    mbr.primary[0]    = {100 * MiB / 512, 200 * MiB / 512, PART_TYPE_EXTENDED_LBA, false, 0};
    mbr.logical_count = 1;
    mbr.logical[0]    = {101 * MiB / 512, 99 * MiB / 512, 0x06, false, 100 * MiB / 512};
    ASSERT_EQ(part_mbr_write(Image::read, Image::write, &logical.image, 512, logical.sectors(), &mbr), PART_OK);
    plan_for(logical.read(), layout_choice{LAYOUT_PARTITION, PART_SCHEME_NONE, 0, 5, LAYOUT_EXFAT, 0}, LAYOUT_NO_ESP);

    // Too small for exFAT and 8 MiB more.
    Disk small(64);

    add_mbr(small, {
                       {1 * MiB / 512, 12 * MiB / 512, 0x06, false, 0}
    });
    plan_for(small.read(), layout_choice{LAYOUT_PARTITION, PART_SCHEME_NONE, 0, 1, LAYOUT_EXFAT, 0}, LAYOUT_TOO_SMALL);
}

TEST(SetupLayout, ExfatGptPartitionMakesItsEsp)
{
    Disk                    disk(256);
    uint8_t                 guid[16] = {9};
    std::vector<part_entry> entries  = {gpt_entry(3, 2048, 100 * MiB / 512, linux_guid)};

    ASSERT_EQ(part_gpt_write(Image::write, &disk.image, 512, disk.sectors(), guid, entries.data(), 1, 0), PART_OK);

    layout_plan plan = plan_for(disk.read(), layout_choice{LAYOUT_PARTITION, PART_SCHEME_NONE, 0, 3, LAYOUT_EXFAT, 0});

    EXPECT_EQ(plan.esp.first, 2048u);
    EXPECT_EQ(plan.esp.number, 1u);
    EXPECT_EQ(plan.system.first, 2048 + 8 * MiB / 512);
    // The partition keeps its GUID, which its boot entry does not use: that goes to the EFI System partition.
    EXPECT_EQ(plan.system.signature[0], 3);

    disk.write(plan);

    layout_disk *read = disk.read();

    ASSERT_EQ(read->count, 2u);
    EXPECT_TRUE(layout_is_esp(&read->entries[0]));
    EXPECT_EQ(read->entries[1].number, 3u);
    EXPECT_EQ(read->entries[1].first, 2048 + 8 * MiB / 512);
    EXPECT_EQ(read->entries[1].sectors, 92 * MiB / 512);
    EXPECT_EQ(std::memcmp(read->entries[1].type_guid, part_guid_basic_data, 16), 0);
}