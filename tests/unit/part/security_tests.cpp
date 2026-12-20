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
 * @file security_tests.cpp
 * @brief Unit tests for DR-DOS 6's system security on disk, against what DR DOS 6's SETUP wrote.
 */

#include <cstring>
#include <vector>

#include <gtest/gtest.h>

#include <part/part.h>
#include <part/security.h>

namespace
{
/// The MBR bytes 0x1B6 to 0x1BD DR DOS 6's SETUP wrote for the Master Key MASTERKEY1.
const uint8_t drdos_keys[8] = {0x14, 0x97, 0x7A, 0xEA, 0x6A, 0x41, 0xD0, 0x94};

/// The USER.SYS it wrote for the User Key USERKEY, and DRNET's user without a key.
const uint8_t drdos_users[] = {'U',  'S',  '0',  '\r', '\n', 0x00, 0x00, 0x70, 0x91,
                               0x43, 0x8C, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00};
}  // namespace

TEST(PartSecurity, HashesAsDrdos6)
{
    EXPECT_EQ(part_security_hash("MASTERKEY1", 0), 0x94D0416Au);
    EXPECT_EQ(part_security_hash("masterkey1", 0), 0x94D0416Au) << "case does not count";
    EXPECT_EQ(part_security_hash("USERKEY", 0), 0x8C439170u);
    EXPECT_EQ(part_security_hash("userkey", 0), 0x8C439170u);
    EXPECT_EQ(part_security_hash("", 0), 0u);
    EXPECT_NE(part_security_hash("USERKEY", 1), 0x8C439170u) << "the user's number is the seed";
    EXPECT_NE(part_security_hash("USERKEZ", 0), 0x8C439170u);
}

TEST(PartSecurity, KeysAreTwelveOfDrdos6sCharacters)
{
    EXPECT_TRUE(part_security_valid_key("MASTERKEY1"));
    EXPECT_TRUE(part_security_valid_key("o'neil_key-1"));
    EXPECT_FALSE(part_security_valid_key(""));
    EXPECT_FALSE(part_security_valid_key("thirteenchars"));
    EXPECT_FALSE(part_security_valid_key("two words"));
    EXPECT_FALSE(part_security_valid_key("dot.key"));
}

TEST(PartSecurity, MasterKeyInTheMbr)
{
    uint8_t  mbr[512] = {};
    uint32_t hash     = 0;

    EXPECT_FALSE(part_security_master(mbr, &hash)) << "no security";

    std::memcpy(mbr + PART_SECURITY_MBR, drdos_keys, 8);
    ASSERT_TRUE(part_security_master(mbr, &hash));
    EXPECT_EQ(hash, part_security_hash("MASTERKEY1", 0));

    uint8_t written[512] = {};

    part_security_set_master(written, part_security_hash("MASTERKEY1", 0));
    EXPECT_EQ(0, std::memcmp(written + PART_SECURITY_MBR, drdos_keys, 8));

    // A disk signature is no key: its check does not hold.
    mbr[PART_SECURITY_MBR + 1] ^= 1;
    EXPECT_FALSE(part_security_master(mbr, &hash));

    part_security_set_master(written, 0);
    EXPECT_FALSE(part_security_master(written, &hash));
}

TEST(PartSecurity, SecuredTypes)
{
    EXPECT_TRUE(part_type_secured(0xC6));
    EXPECT_TRUE(part_type_secured(0xC1));
    EXPECT_TRUE(part_type_secured(0xD4));
    EXPECT_FALSE(part_type_secured(0x06));
    EXPECT_FALSE(part_type_secured(0xC7));
    EXPECT_EQ(part_type_unsecured(0xC6), 0x06);
    EXPECT_EQ(part_type_unsecured(0xD1), 0x01);
    EXPECT_EQ(part_type_unsecured(0x0C), 0x0C);
    EXPECT_EQ(part_type_secure(0x06), 0xC6);
    EXPECT_EQ(part_type_secure(0x05), 0xC5);
    EXPECT_TRUE(part_type_secured(0xCC)) << "DR-DOS 7's FAT32";
    EXPECT_EQ(part_type_unsecured(0xCE), 0x0E);
    EXPECT_EQ(part_type_secure(0x0C), 0xCC);
    EXPECT_FALSE(part_type_secured(0xDC)) << "Multiuser DOS's are FAT12 and FAT16's";
    EXPECT_EQ(part_type_secure(0x07), 0) << "exFAT and NTFS are not secured";
}

TEST(PartSecurity, UsersFile)
{
    part_security_user users[4];

    ASSERT_EQ(part_security_read_users(drdos_users, sizeof(drdos_users), users, 4), 2u);
    EXPECT_EQ(users[0].user, 0);
    EXPECT_EQ(users[0].hash, part_security_hash("USERKEY", 0));
    EXPECT_EQ(users[1].user, 1);
    EXPECT_EQ(users[1].hash, 0u);

    uint8_t out[64];

    ASSERT_EQ(part_security_write_users(users, 2, out, sizeof(out)), sizeof(drdos_users));
    EXPECT_EQ(0, std::memcmp(out, drdos_users, sizeof(drdos_users)));

    EXPECT_EQ(part_security_read_users((const uint8_t *)"MZ", 2, users, 4), 0u);
    EXPECT_EQ(part_security_write_users(users, 2, out, 8), 0u);
}

TEST(PartSecurity, WritingTheTableKeepsTheKeys)
{
    std::vector<uint8_t> disk(20000 * 512, 0);
    part_mbr             mbr = {};

    auto read = [](void *context, uint64_t sector, uint32_t count, void *buffer)
    {
        std::memcpy(buffer, static_cast<std::vector<uint8_t> *>(context)->data() + sector * 512, count * 512);
        return true;
    };
    auto write = [](void *context, uint64_t sector, uint32_t count, const void *buffer)
    {
        std::memcpy(static_cast<std::vector<uint8_t> *>(context)->data() + sector * 512, buffer, count * 512);
        return true;
    };

    mbr.signature  = 0x12345678;
    mbr.primary[0] = {63, 10000, 0xC6, true, 0};
    ASSERT_EQ(part_mbr_write(read, write, &disk, 512, 20000, &mbr), PART_OK);

    // DR DOS 6 secures it: the keys go where the signature was.
    std::memcpy(disk.data() + PART_SECURITY_MBR, drdos_keys, 8);

    // FDISK writes the table again.
    mbr.primary[1] = {10063, 5000, 0x06, false, 0};
    ASSERT_EQ(part_mbr_write(read, write, &disk, 512, 20000, &mbr), PART_OK);

    uint32_t hash = 0;

    ASSERT_TRUE(part_security_master(disk.data(), &hash));
    EXPECT_EQ(hash, part_security_hash("MASTERKEY1", 0));
    EXPECT_EQ(disk[0x1BE + 16 + 4], 0x06) << "the new partition is there";
}

TEST(PartSecurity, SecuredExtendedPartitionsHoldLogicalOnes)
{
    std::vector<uint8_t> disk(40000 * 512, 0);
    part_mbr             mbr = {};

    auto read = [](void *context, uint64_t sector, uint32_t count, void *buffer)
    {
        std::memcpy(buffer, static_cast<std::vector<uint8_t> *>(context)->data() + sector * 512, count * 512);
        return true;
    };
    auto write = [](void *context, uint64_t sector, uint32_t count, const void *buffer)
    {
        std::memcpy(static_cast<std::vector<uint8_t> *>(context)->data() + sector * 512, buffer, count * 512);
        return true;
    };

    mbr.primary[0]    = {63, 10000, 0x06, true, 0};
    mbr.primary[1]    = {10063, 20000, 0x05, false, 0};
    mbr.logical_count = 1;
    mbr.logical[0]    = {10126, 19937, 0x06, false, 10063};
    ASSERT_EQ(part_mbr_write(read, write, &disk, 512, 40000, &mbr), PART_OK);

    // DR DOS 6's SETUP secures them all.
    disk[0x1BE + 4]               = 0xC6;
    disk[0x1BE + 16 + 4]          = 0xC5;
    disk[10063 * 512 + 0x1BE + 4] = 0xC6;

    part_table table;
    part_entry entries[8];

    ASSERT_EQ(part_scan(read, &disk, 512, 40000, &table, entries, 8), PART_OK);
    ASSERT_EQ(table.count, 2u);
    EXPECT_EQ(entries[1].type, 0xC6);
    EXPECT_TRUE(entries[1].logical);
}

TEST(PartSecurity, GptDisksKeepTheirMasterKey)
{
    std::vector<uint8_t> disk(20000 * 512, 0);
    part_entry           entries[1] = {};
    uint8_t              guid[16]   = {1, 2, 3};

    auto write = [](void *context, uint64_t sector, uint32_t count, const void *buffer)
    {
        std::memcpy(static_cast<std::vector<uint8_t> *>(context)->data() + sector * 512, buffer, count * 512);
        return true;
    };

    entries[0].number  = 1;
    entries[0].first   = 2048;
    entries[0].sectors = 10000;
    std::memcpy(entries[0].type_guid, part_guid_secured_data, 16);

    uint32_t hash = part_security_hash("MASTERKEY1", 0), kept = 0;

    ASSERT_EQ(part_gpt_write(write, &disk, 512, 20000, guid, entries, 1, hash), PART_OK);
    ASSERT_TRUE(part_security_master(disk.data(), &kept));
    EXPECT_EQ(kept, hash);
    EXPECT_EQ(disk[0x1BE + 4], PART_TYPE_GPT) << "still a protective MBR";

    ASSERT_EQ(part_gpt_write(write, &disk, 512, 20000, guid, entries, 1, 0), PART_OK);
    EXPECT_FALSE(part_security_master(disk.data(), &kept));
}