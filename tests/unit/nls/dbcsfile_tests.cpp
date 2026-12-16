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
 * @file dbcsfile_tests.cpp
 * @brief Unit tests for reading DBCS.SYS from a file and registering a code page's pairs.
 */

#include <string>

#include <gtest/gtest.h>

#include <nls/codepage.h>
#include <nls/dbcsfile.h>

namespace
{

uint32_t decode(uint16_t number, const char *pair)
{
    uint32_t character = 0;

    nls_codepage_decode(nls_codepage_find(number), nullptr, pair, 2, &character);

    return character;
}

}  // namespace

TEST(DbcsFile, RegistersTheCodePagesPairs)
{
    ASSERT_EQ(nls_dbcs_registered(936), nullptr);
    EXPECT_EQ(decode(936, "\xD6\xD0"), (uint32_t)NLS_REPLACEMENT_CHARACTER);

    ASSERT_TRUE(nls_dbcs_load(DOS64_DBCS_SYS, 936));
    EXPECT_NE(nls_dbcs_registered(936), nullptr);
    EXPECT_EQ(decode(936, "\xD6\xD0"), 0x4E2Du);  // 中

    // Once registered, they are not read again.
    EXPECT_TRUE(nls_dbcs_load("NOWHERE.SYS", 936));

    nls_dbcs_register(936, nullptr);
}

TEST(DbcsFile, FailsWithoutTheFileOrForSingleByteCodePages)
{
    EXPECT_FALSE(nls_dbcs_load(DOS64_DBCS_SYS, 850));
    EXPECT_FALSE(nls_dbcs_load("NOWHERE.SYS", 949));
    EXPECT_EQ(nls_dbcs_registered(949), nullptr);
}

TEST(DbcsFile, FindsTheFileBesideTheProgram)
{
    std::string path      = DOS64_DBCS_SYS;
    std::string directory = path.substr(0, path.find_last_of('/') + 1);

    ASSERT_TRUE(nls_dbcs_load_beside((directory + "CHKDSK.EXE").c_str(), 949));
    EXPECT_EQ(decode(949, "\xC7\xD1"), 0xD55Cu);  // 한

    nls_dbcs_register(949, nullptr);
}