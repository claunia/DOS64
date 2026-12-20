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
#include <string>

#include <gtest/gtest.h>

#include "image.h"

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

namespace
{
std::string hex(const uint8_t *bytes, size_t length)
{
    std::string text;
    char        digits[3];

    for(size_t i = 0; i < length; i++)
    {
        std::snprintf(digits, sizeof(digits), "%02x", bytes[i]);
        text += digits;
    }

    return text;
}
}  // namespace

TEST(DrdosPassword, Sha256AndPbkdf2AsTheirStandards)
{
    uint8_t digest[32];

    fs_sha256("abc", 3, digest);
    EXPECT_EQ(hex(digest, 32), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    const char *two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";

    fs_sha256(two, std::strlen(two), digest);
    EXPECT_EQ(hex(digest, 32), "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

    // RFC 7914's PBKDF2-HMAC-SHA256 vector, and the common one with 4096 rounds.
    fs_pbkdf2_sha256("passwd", 6, "salt", 4, 1, digest);
    EXPECT_EQ(hex(digest, 32), "55ac046e56e3089fec1691c22544b605f94185216dde0465e68b9d57c20dacbc");

    fs_pbkdf2_sha256("password", 8, "salt", 4, 4096, digest);
    EXPECT_EQ(hex(digest, 32), "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a");
}

namespace
{
/** Passwords kept on each kind of volume: DR-DOS's fields on FAT16, DOS64's file on FAT32 and exFAT. */
class Passwords : public ::testing::TestWithParam<const char *>
{
protected:
    Image      image;
    fs_volume *volume = nullptr;
    fs_entry   root{};
    uint8_t    salt[FS_PASSWORD_SALT];

    bool exfat() { return std::string(GetParam()) == "exfat.img"; }

    void SetUp() override
    {
        std::string path = image_path(GetParam());

        if(path.empty()) GTEST_SKIP() << "test images were not built";

        ASSERT_TRUE(image.load(path));

        for(int i = 0; i < FS_PASSWORD_SALT; i++) salt[i] = (uint8_t)(i * 7 + 1);

        mount();
    }

    void TearDown() override
    {
        if(volume) fs_unmount(volume);
    }

    void mount()
    {
        if(volume) fs_unmount(volume);

        fs_device device = image.device();

        ASSERT_EQ((exfat() ? fs_exfat_driver : fs_fat_driver).mount(&device, &volume), FS_OK);
        ASSERT_EQ(volume->driver->root(volume, &root), FS_OK);
    }

    fs_entry make(const fs_entry &directory, const char *name, uint8_t attributes = 0)
    {
        fs_entry made{};

        EXPECT_EQ(volume->driver->create(volume, &directory, name, attributes, &made), FS_OK) << name;
        return made;
    }

    fs_password get(const fs_entry &directory, const char *name)
    {
        fs_entry    entry;
        fs_password kept{};

        EXPECT_EQ(fs_lookup(volume, &directory, name, &entry), FS_OK) << name;
        EXPECT_EQ(fs_password_get(volume, &directory, &entry, &kept), FS_OK) << name;
        return kept;
    }

    bool has_file(const fs_entry &directory)
    {
        fs_entry entry;

        return fs_lookup(volume, &directory, FS_PASSWORD_FILE, &entry) == FS_OK;
    }
};
}  // namespace

INSTANTIATE_TEST_SUITE_P(Images, Passwords, ::testing::Values("fat16.img", "fat32.img", "exfat.img"));

TEST_P(Passwords, SetCheckAndRemove)
{
    bool     drdos = std::string(GetParam()) == "fat16.img";
    fs_entry file = make(root, "Secret file.txt"), plain = make(root, "PLAIN.TXT");

    EXPECT_EQ(fs_password_drdos_volume(volume), drdos);
    ASSERT_EQ(fs_password_set(volume, &root, &file, FS_DRDOS_LEVEL_WRITE, "fpw", salt), FS_OK);

    mount();

    fs_password kept = get(root, "SECRET~1.TXT");

    EXPECT_EQ(kept.rights, FS_DRDOS_LEVEL_WRITE);
    EXPECT_EQ(kept.drdos, drdos);
    EXPECT_TRUE(fs_password_matches(&kept, "fpw"));
    EXPECT_TRUE(fs_password_matches(&kept, "FPW"));
    EXPECT_FALSE(fs_password_matches(&kept, "fpx"));
    EXPECT_FALSE(fs_password_matches(&kept, ""));
    EXPECT_EQ(get(root, "PLAIN.TXT").rights, 0);

    if(drdos) EXPECT_EQ(kept.drdos_hash, 0x4abb) << "as DR DOS 6 hashed FPW";

    // DOS64's file is hidden and system; DR-DOS's fields need none.
    EXPECT_EQ(has_file(root), !drdos);

    if(!drdos)
    {
        fs_entry pwd;

        ASSERT_EQ(fs_lookup(volume, &root, FS_PASSWORD_FILE, &pwd), FS_OK);
        EXPECT_EQ(pwd.attributes & (FS_ATTR_HIDDEN | FS_ATTR_SYSTEM), FS_ATTR_HIDDEN | FS_ATTR_SYSTEM);
    }

    // A new password replaces the old one; a blank one is no password.
    fs_entry entry;

    ASSERT_EQ(fs_lookup(volume, &root, "Secret file.txt", &entry), FS_OK);
    EXPECT_EQ(fs_password_set(volume, &root, &entry, FS_DRDOS_LEVEL_READ, "  ", salt), FS_NAME_INVALID);
    ASSERT_EQ(fs_password_set(volume, &root, &entry, FS_DRDOS_LEVEL_READ, "other", salt), FS_OK);
    kept = get(root, "Secret file.txt");
    EXPECT_EQ(kept.rights, FS_DRDOS_LEVEL_READ);
    EXPECT_TRUE(fs_password_matches(&kept, "OTHER"));
    EXPECT_FALSE(fs_password_matches(&kept, "fpw"));

    // The level changes, the password stays.
    ASSERT_EQ(fs_lookup(volume, &root, "Secret file.txt", &entry), FS_OK);
    ASSERT_EQ(fs_password_set_level(volume, &root, &entry, FS_DRDOS_LEVEL_DELETE), FS_OK);
    kept = get(root, "Secret file.txt");
    EXPECT_EQ(kept.rights, FS_DRDOS_LEVEL_DELETE);
    EXPECT_TRUE(fs_password_matches(&kept, "other"));

    fs_entry unprotected;

    ASSERT_EQ(fs_lookup(volume, &root, "PLAIN.TXT", &unprotected), FS_OK);
    EXPECT_EQ(fs_password_set_level(volume, &root, &unprotected, FS_DRDOS_LEVEL_READ), FS_NOT_FOUND);

    // Removing the last password removes the file.
    ASSERT_EQ(fs_lookup(volume, &root, "Secret file.txt", &entry), FS_OK);
    ASSERT_EQ(fs_password_set(volume, &root, &entry, 0, nullptr, salt), FS_OK);
    EXPECT_EQ(get(root, "Secret file.txt").rights, 0);
    EXPECT_FALSE(has_file(root));

    // The root and the password file have none.
    EXPECT_EQ(fs_password_set(volume, &root, &root, FS_DRDOS_LEVEL_READ, "x", salt), FS_NAME_INVALID);
    (void)plain;
}

TEST_P(Passwords, DirectoriesRenamesMovesAndDeletes)
{
    fs_entry dir = make(root, "PRIVATE", FS_ATTR_DIRECTORY), other = make(root, "OTHER", FS_ATTR_DIRECTORY);
    fs_entry a = make(dir, "A.TXT"), b = make(dir, "B.TXT");

    ASSERT_EQ(fs_password_set(volume, &root, &dir, FS_DRDOS_LEVEL_READ, "dpw", salt), FS_OK);
    ASSERT_EQ(fs_password_set(volume, &dir, &a, FS_DRDOS_LEVEL_DELETE, "apw", salt), FS_OK);
    ASSERT_EQ(fs_password_set(volume, &dir, &b, FS_DRDOS_LEVEL_WRITE, "bpw", salt), FS_OK);

    fs_password kept = get(root, "private");

    EXPECT_EQ(kept.rights, FS_DRDOS_LEVEL_READ);
    EXPECT_TRUE(fs_password_matches(&kept, "DPW"));
    EXPECT_TRUE(fs_password_matches(&(kept = get(dir, "A.TXT")), "apw"));
    EXPECT_TRUE(fs_password_matches(&(kept = get(dir, "B.TXT")), "bpw"));

    // Renamed in its directory, and moved to another one, the file keeps its password.
    fs_entry entry, renamed;

    ASSERT_EQ(fs_lookup(volume, &dir, "A.TXT", &entry), FS_OK);
    ASSERT_EQ(volume->driver->rename(volume, &entry, &dir, "C.TXT", &renamed), FS_OK);
    ASSERT_EQ(fs_password_move(volume, &dir, "A.TXT", &dir, renamed.name), FS_OK);
    kept = get(dir, "C.TXT");
    EXPECT_EQ(kept.rights, FS_DRDOS_LEVEL_DELETE);
    EXPECT_TRUE(fs_password_matches(&kept, "apw"));

    ASSERT_EQ(fs_lookup(volume, &dir, "B.TXT", &entry), FS_OK);
    ASSERT_EQ(volume->driver->rename(volume, &entry, &other, "Moved B.TXT", &renamed), FS_OK);
    ASSERT_EQ(fs_password_move(volume, &dir, "B.TXT", &other, renamed.name), FS_OK);
    kept = get(other, "Moved B.TXT");
    EXPECT_EQ(kept.rights, FS_DRDOS_LEVEL_WRITE);
    EXPECT_TRUE(fs_password_matches(&kept, "bpw"));

    // A file made with a protected file's old name has none.
    make(dir, "A.TXT");
    EXPECT_EQ(get(dir, "A.TXT").rights, 0);

    // Deleted, it is forgotten.
    ASSERT_EQ(fs_lookup(volume, &dir, "C.TXT", &entry), FS_OK);
    ASSERT_EQ(volume->driver->remove(volume, &entry), FS_OK);
    ASSERT_EQ(fs_password_forget(volume, &dir, "C.TXT"), FS_OK);
    EXPECT_EQ(has_file(dir), false);
    make(dir, "C.TXT");
    EXPECT_EQ(get(dir, "C.TXT").rights, 0);

    mount();
    EXPECT_EQ(get(root, "PRIVATE").rights, FS_DRDOS_LEVEL_READ);
    EXPECT_TRUE(exfat() ? fsck_exfat_clean(image) : fsck_fat_clean(image));
}