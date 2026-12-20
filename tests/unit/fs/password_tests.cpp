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
 * @file password_tests.cpp
 * @brief Unit tests for DR-DOS's password hash, against the hashes DR DOS 6 wrote in the entries of its files.
 */

#include <cstdint>
#include <cstring>

#include <gtest/gtest.h>

extern "C"
{
#include <fs/password.h>
}

namespace
{
uint16_t hash(const char *password)
{
    uint8_t field[FS_DRDOS_PASSWORD_LENGTH];

    fs_drdos_password_field(password, field);
    return fs_drdos_password_hash(field);
}

/// Passwords set with DR DOS 6's PASSWORD on C:\PW and C:\T, and the word it wrote at offset 0x0E of each entry.
const struct
{
    const char *password;
    uint16_t    hash;
} drdos[] = {
    {       "A", 0xdc1e},
    {       "B", 0xf83c},
    {       "C", 0xe422},
    {       "D", 0xb078},
    {       "H", 0x20f0},
    {       "P", 0x01e1},
    {       "Z", 0xd92d},
    {       "@", 0xc000},
    {       "0", 0x0222},
    {       "1", 0x1e3c},
    {       "2", 0x3a1e},
    {      "AA", 0xbaba},
    {     "AAA", 0xe366},
    {    "AAAA", 0xf3f3},
    {   "AAAAA", 0x262d},
    {  "AAAAAA", 0x4343},
    { "AAAAAAA", 0x8e98},
    {"AAAAAAAA", 0x6969},
    {"BAAAAAAA", 0x7177},
    {"ABAAAAAA", 0x7771},
    {"AABAAAAA", 0x7b77},
    {"AAABAAAA", 0x777b},
    {"AAAABAAA", 0x6f77},
    {"AAAAABAA", 0x776f},
    {"AAAAAABA", 0x4777},
    {"AAAAAAAB", 0x7747},
    {"@AAAAAAA", 0xc1c3},
    {"CAAAAAAA", 0x5155},
    {"DAAAAAAA", 0x414b},
    {"EAAAAAAA", 0x1911},
    {"FAAAAAAA", 0x010f},
    {"HAAAAAAA", 0x2133},
    {"IAAAAAAA", 0x6878},
    {"PAAAAAAA", 0x0022},
    {"QAAAAAAA", 0xa888},
    {"XAAAAAAA", 0xe0d2},
    {"YAAAAAAA", 0x6a5a},
    {"0AAAAAAA", 0x8b69},
    {"1AAAAAAA", 0x23c3},
    {"2AAAAAAA", 0x3bdd},
    {"ABCDEFGH", 0x6a98},
    {"HGFEDCBA", 0x342e},
    {"PASSWORD", 0xf477},
    {"12345678", 0xc032},
    {      "AB", 0xa4a2},
    {      "BA", 0xa2a4},
    {      "@A", 0x9a98},
    {      "A@", 0x989a},
    {     "FPW", 0x4abb},
};
}  // namespace

TEST(DrdosPassword, HashesAsDrdos6)
{
    for(const auto &entry : drdos) EXPECT_EQ(hash(entry.password), entry.hash) << entry.password;
}

TEST(DrdosPassword, FieldIsEightCapitalsAndBlanks)
{
    uint8_t field[FS_DRDOS_PASSWORD_LENGTH];

    EXPECT_TRUE(fs_drdos_password_field("secret", field));
    EXPECT_EQ(0, memcmp(field, "SECRET  ", 8));

    EXPECT_TRUE(fs_drdos_password_field("longerthan8", field));
    EXPECT_EQ(0, memcmp(field, "LONGERTH", 8));

    EXPECT_FALSE(fs_drdos_password_field("", field));
    EXPECT_FALSE(fs_drdos_password_field("   ", field));
}

TEST(DrdosPassword, CaseAndTailDoNotCount)
{
    EXPECT_EQ(hash("password"), hash("PASSWORD"));
    EXPECT_EQ(hash("PassWord"), 0xf477);
    EXPECT_EQ(hash("ABCDEFGHIJ"), hash("ABCDEFGH"));
}

TEST(DrdosPassword, BlankIsNoPassword)
{
    EXPECT_EQ(hash(""), 0);

    for(const auto &entry : drdos) EXPECT_NE(entry.hash, 0);
}

TEST(DrdosPassword, LevelsAsPasswordSetsThem)
{
    // The words DR DOS 6's PASSWORD wrote at offset 0x14 for /R, /W and /D on a file, and /P on a directory.
    EXPECT_EQ(FS_DRDOS_LEVEL_READ, 0x0DDD);
    EXPECT_EQ(FS_DRDOS_LEVEL_WRITE, 0x0555);
    EXPECT_EQ(FS_DRDOS_LEVEL_DELETE, 0x0111);

    EXPECT_TRUE(fs_drdos_needs(FS_DRDOS_LEVEL_READ, FS_DRDOS_NEEDS_READ));
    EXPECT_TRUE(fs_drdos_needs(FS_DRDOS_LEVEL_READ, FS_DRDOS_NEEDS_WRITE));
    EXPECT_TRUE(fs_drdos_needs(FS_DRDOS_LEVEL_READ, FS_DRDOS_NEEDS_DELETE));

    EXPECT_FALSE(fs_drdos_needs(FS_DRDOS_LEVEL_WRITE, FS_DRDOS_NEEDS_READ));
    EXPECT_TRUE(fs_drdos_needs(FS_DRDOS_LEVEL_WRITE, FS_DRDOS_NEEDS_WRITE));
    EXPECT_TRUE(fs_drdos_needs(FS_DRDOS_LEVEL_WRITE, FS_DRDOS_NEEDS_DELETE));

    EXPECT_FALSE(fs_drdos_needs(FS_DRDOS_LEVEL_DELETE, FS_DRDOS_NEEDS_READ));
    EXPECT_FALSE(fs_drdos_needs(FS_DRDOS_LEVEL_DELETE, FS_DRDOS_NEEDS_WRITE));
    EXPECT_TRUE(fs_drdos_needs(FS_DRDOS_LEVEL_DELETE, FS_DRDOS_NEEDS_DELETE));

    EXPECT_FALSE(fs_drdos_needs(0, FS_DRDOS_NEEDS_DELETE));
}