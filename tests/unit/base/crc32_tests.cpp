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
 * @file crc32_tests.cpp
 * @brief Unit tests for the CRC-32.
 */

#include <cstring>
#include <string>

#include <gtest/gtest.h>

#include <base/crc32.h>

TEST(Crc32, KnownValues)
{
    EXPECT_EQ(base_crc32(0, "", 0), 0x00000000u);
    EXPECT_EQ(base_crc32(0, "123456789", 9), 0xCBF43926u);
    EXPECT_EQ(base_crc32(0, "The quick brown fox jumps over the lazy dog", 43), 0x414FA339u);
}

TEST(Crc32, CanBeComputedInPieces)
{
    const char *text = "The quick brown fox jumps over the lazy dog";
    uint32_t    crc  = base_crc32(0, text, 10);

    crc = base_crc32(crc, text + 10, 33);
    EXPECT_EQ(crc, 0x414FA339u);
}