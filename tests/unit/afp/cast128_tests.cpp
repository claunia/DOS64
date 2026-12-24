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
 * @file cast128_tests.cpp
 * @brief Tests of AFP.IFS's CAST-128 against RFC 2144's vectors, its full maintenance test among them, and of CBC.
 */

#include <gtest/gtest.h>

#include <cstring>

#include "cast128.h"

namespace
{
const uint8_t key128[16] = {0x01, 0x23, 0x45, 0x67, 0x12, 0x34, 0x56, 0x78,
                            0x23, 0x45, 0x67, 0x89, 0x34, 0x56, 0x78, 0x9A};
const uint8_t plain[8]   = {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF};

void Check(size_t key_length, const uint8_t (&expected)[8])
{
    cast128_key schedule;
    uint8_t     out[8];

    cast128_set_key(&schedule, key128, key_length);
    cast128_encrypt(&schedule, plain, out);
    EXPECT_EQ(0, std::memcmp(out, expected, 8)) << key_length << "-byte key";

    cast128_decrypt(&schedule, out, out);
    EXPECT_EQ(0, std::memcmp(out, plain, 8)) << key_length << "-byte key";
}
}  // namespace

// RFC 2144, B.1: the 128-bit, 80-bit and 40-bit keys.
TEST(Cast128, SinglePlaintextKeyCiphertextSets)
{
    Check(16, {0x23, 0x8B, 0x4F, 0xE5, 0x84, 0x7E, 0x44, 0xB2});
    Check(10, {0xEB, 0x6A, 0x71, 0x1A, 0x2C, 0x02, 0x27, 0x1B});
    Check(5, {0x7A, 0xC8, 0x16, 0xD1, 0x6E, 0x9B, 0x30, 0x2E});
}

// RFC 2144, B.2: a million rounds of each half encrypting the other.
TEST(Cast128, FullMaintenanceTest)
{
    uint8_t a[16], b[16];

    std::memcpy(a, key128, 16);
    std::memcpy(b, key128, 16);

    for(int i = 0; i < 1000000; i++)
    {
        cast128_key by_a, by_b;

        cast128_set_key(&by_b, b, 16);
        cast128_encrypt(&by_b, a, a);
        cast128_encrypt(&by_b, a + 8, a + 8);
        cast128_set_key(&by_a, a, 16);
        cast128_encrypt(&by_a, b, b);
        cast128_encrypt(&by_a, b + 8, b + 8);
    }

    const uint8_t expected_a[16] = {0xEE, 0xA9, 0xD0, 0xA2, 0x49, 0xFD, 0x3B, 0xA6,
                                    0xB3, 0x43, 0x6F, 0xB8, 0x9D, 0x6D, 0xCA, 0x92};
    const uint8_t expected_b[16] = {0xB2, 0xC9, 0x5E, 0xB0, 0x0C, 0x31, 0xAD, 0x71,
                                    0x80, 0xAC, 0x05, 0xB8, 0xE8, 0x3D, 0x69, 0x6E};

    EXPECT_EQ(0, std::memcmp(a, expected_a, 16));
    EXPECT_EQ(0, std::memcmp(b, expected_b, 16));
}

// CBC chains each block to the last ciphertext, and its IV ends as that ciphertext.
TEST(Cast128, CbcChainsBlocks)
{
    cast128_key schedule;
    uint8_t     iv[8] = {1, 2, 3, 4, 5, 6, 7, 8}, data[24], first[8];

    cast128_set_key(&schedule, key128, 16);

    for(int i = 0; i < 24; i++) data[i] = (uint8_t)i;

    uint8_t block[8];

    for(int i = 0; i < 8; i++) block[i] = data[i] ^ iv[i];

    cast128_encrypt(&schedule, block, first);
    cast128_cbc_encrypt(&schedule, iv, data, data, sizeof(data));

    EXPECT_EQ(0, std::memcmp(data, first, 8));
    EXPECT_EQ(0, std::memcmp(iv, data + 16, 8));

    uint8_t start[8] = {1, 2, 3, 4, 5, 6, 7, 8};

    cast128_cbc_decrypt(&schedule, start, data, data, sizeof(data));

    for(int i = 0; i < 24; i++) EXPECT_EQ(i, data[i]);
}