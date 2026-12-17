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
 * @file foreign_tests.cpp
 * @brief Tests for part_foreign_filesystem.
 */

#include <cstring>
#include <vector>

#include <gtest/gtest.h>

#include <part/part.h>

namespace
{

std::vector<uint8_t> Blank() { return std::vector<uint8_t>(PART_PROBE_SIZE, 0); }

void BootName(std::vector<uint8_t> &start, const char *name) { std::memcpy(&start[3], name, std::strlen(name)); }

}  // namespace

TEST(Foreign, NtfsBitLockerAndRefs)
{
    auto ntfs = Blank(), bitlocker = Blank(), refs = Blank();

    BootName(ntfs, "NTFS    ");
    BootName(bitlocker, "-FVE-FS-");
    BootName(refs, "ReFS");

    EXPECT_STREQ(part_foreign_filesystem(ntfs.data(), PART_PROBE_SIZE), "NTFS");
    EXPECT_STREQ(part_foreign_filesystem(bitlocker.data(), PART_PROBE_SIZE), "BitLocker");
    EXPECT_STREQ(part_foreign_filesystem(refs.data(), PART_PROBE_SIZE), "ReFS");
}

TEST(Foreign, Ext)
{
    auto ext = Blank();

    ext[1024 + 56] = 0x53;
    ext[1024 + 57] = 0xEF;

    EXPECT_STREQ(part_foreign_filesystem(ext.data(), PART_PROBE_SIZE), "ext2/3/4");

    // Only the first sector read: the superblock is not there.
    EXPECT_EQ(part_foreign_filesystem(ext.data(), 512), nullptr);
}

TEST(Foreign, FatExfatAndBlankAreNot)
{
    auto fat = Blank(), exfat = Blank(), blank = Blank();

    BootName(fat, "MSWIN4.1");
    BootName(exfat, "EXFAT   ");

    EXPECT_EQ(part_foreign_filesystem(fat.data(), PART_PROBE_SIZE), nullptr);
    EXPECT_EQ(part_foreign_filesystem(exfat.data(), PART_PROBE_SIZE), nullptr);
    EXPECT_EQ(part_foreign_filesystem(blank.data(), PART_PROBE_SIZE), nullptr);
}