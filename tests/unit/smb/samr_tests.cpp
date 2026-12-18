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
 * @file samr_tests.cpp
 * @brief Tests of lib/smb's SAMR password change stub.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "smb/crypto.h"
#include "smb/samr.h"

namespace
{
uint16_t Get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

uint32_t Get32(const uint8_t *p) { return (uint32_t)(Get16(p) | Get16(p + 2) << 16); }

/** The NT hash of an ASCII password. */
std::vector<uint8_t> NtHash(const char *password)
{
    std::vector<uint8_t> units;

    for(const char *p = password; *p; p++)
    {
        units.push_back((uint8_t)*p);
        units.push_back(0);
    }

    std::vector<uint8_t> hash(16);

    smb_md4(units.data(), units.size(), hash.data());
    return hash;
}
}  // namespace

TEST(Samr, ChangesPasswordsEncrypted)
{
    uint8_t random[512];

    std::memset(random, 0x5A, sizeof(random));

    uint8_t stub[1024];
    size_t  length = smb_samr_change_password_request("bob", "old", "newer", random, stub, sizeof(stub));

    // No server name; "bob" as an RPC_UNICODE_STRING with its 3 characters, padded; the two encrypted blocks; no LM.
    ASSERT_EQ(32u + 4 + 516 + 4 + 16 + 4 + 8, length);
    EXPECT_EQ(0u, Get32(stub));
    EXPECT_EQ(6, Get16(stub + 4));
    EXPECT_EQ(6, Get16(stub + 6));
    EXPECT_NE(0u, Get32(stub + 8));
    EXPECT_EQ(3u, Get32(stub + 12));
    EXPECT_EQ(0u, Get32(stub + 16));
    EXPECT_EQ(3u, Get32(stub + 20));
    EXPECT_EQ('b', stub[24]);
    EXPECT_EQ('o', stub[26]);
    EXPECT_NE(0u, Get32(stub + 32));

    // Decrypted with the old password's hash: random bytes, the new password at the end, then its length.
    auto    old_hash = NtHash("old");
    uint8_t block[516];

    std::memcpy(block, stub + 36, sizeof(block));
    smb_rc4(old_hash.data(), 16, block, sizeof(block));
    EXPECT_EQ(10u, Get32(block + 512));
    EXPECT_EQ(0, std::memcmp(block + 502, "n\0e\0w\0e\0r\0", 10));
    EXPECT_EQ(0x5A, block[0]);
    EXPECT_EQ(0x5A, block[501]);

    // The old hash under the new one's.
    uint8_t expected[16];

    smb_samr_encrypt_hash(old_hash.data(), NtHash("newer").data(), expected);
    EXPECT_NE(0u, Get32(stub + 552));
    EXPECT_EQ(0, std::memcmp(stub + 556, expected, 16));
    EXPECT_EQ(0, stub[572]);
    EXPECT_EQ(0u, Get32(stub + 576));
    EXPECT_EQ(0u, Get32(stub + 580));

    EXPECT_EQ(0u, smb_samr_change_password_request("bob", "old", "newer", random, stub, length - 1));
    EXPECT_EQ(0u, smb_samr_change_password_request("", "old", "newer", random, stub, sizeof(stub)));
}

TEST(Samr, EncryptsHashesWithTwoDesKeys)
{
    // Each half of the hash under its own 7 bytes of the key, spread over 8 with parity bits.
    uint8_t hash[16], key[16], out[16];

    for(int i = 0; i < 16; i++)
    {
        hash[i] = (uint8_t)i;
        key[i]  = (uint8_t)(0x11 * i);
    }

    smb_samr_encrypt_hash(hash, key, out);

    const uint8_t first[8] = {0x00, 0x08, 0x48, 0x46, 0x34, 0x22, 0x54, 0xCC};  // key[0..6] spread.
    uint8_t       block[8];

    smb_des_encrypt(first, hash, block);
    EXPECT_EQ(0, std::memcmp(out, block, 8));
    EXPECT_NE(0, std::memcmp(out, out + 8, 8));
}