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
 * @file index_tests.cpp
 * @brief Tests of repositories' indexes, FreeDOS's LSM files, and the indexes' signatures.
 */

#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>

#include <pkg/index.h>

namespace
{
const char sample[] = "[Repository]\r\n"
                      "Title=DOS64 0.1.0\r\n"
                      "\r\n"
                      "[Package]\r\n"
                      "Name=SDK\r\n"
                      "Kind=DOS64\r\n"
                      "Version=0.1.0\r\n"
                      "File=SDK.PKG\r\n"
                      "Size=92105164\r\n"
                      "SHA256=ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\r\n"
                      "Title=DOS64 SDK\r\n"
                      "Description=clang and the libraries\r\n"
                      "Group=Development\r\n"
                      "Licenses=Apache-2.0 WITH LLVM-exception\r\n"
                      "Depends=DOS64 >= 0.1\r\n"
                      "\r\n"
                      "[Package]\r\n"
                      "Name=EDLIN\r\n"
                      "Kind=FreeDOS\r\n"
                      "Version=2.24\r\n"
                      "File=base/edlin.zip\r\n"
                      "Size=5000\r\n"
                      "SHA256=e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\r\n"
                      "\r\n"
                      "[Package]\r\n"
                      "Name=EDLIN\r\n"
                      "Kind=FreeDOS\r\n"
                      "Version=2.3\r\n"
                      "File=base/edlin23.zip\r\n"
                      "Size=5100\r\n"
                      "SHA256=e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\r\n";

/** Randomness for keys and signatures, from mbedTLS's DRBG seeded by the host. */
struct Random
{
    mbedtls_entropy_context  entropy;
    mbedtls_ctr_drbg_context drbg;

    Random()
    {
        mbedtls_entropy_init(&entropy);
        mbedtls_ctr_drbg_init(&drbg);
        EXPECT_EQ(mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy, nullptr, 0), 0);
    }

    ~Random()
    {
        mbedtls_ctr_drbg_free(&drbg);
        mbedtls_entropy_free(&entropy);
    }
};

const uint8_t *bytes(const char *text) { return reinterpret_cast<const uint8_t *>(text); }
}  // namespace

TEST(PkgIndex, Parse)
{
    pkg_index index;
    char      error[128];

    ASSERT_TRUE(pkg_index_parse(sample, &index, error, sizeof(error))) << error;
    EXPECT_STREQ(index.title, "DOS64 0.1.0");
    ASSERT_EQ(index.count, 3u);

    const pkg_index_entry &sdk = index.entries[0];

    EXPECT_STREQ(sdk.name, "SDK");
    EXPECT_EQ(sdk.kind, PKG_KIND_DOS64);
    EXPECT_EQ(sdk.size, 92105164u);
    EXPECT_EQ(sdk.sha256[0], 0xBA);
    ASSERT_EQ(sdk.depend_count, 1u);
    EXPECT_EQ(sdk.depends[0].relation, PKG_GREATER_EQUAL);
    EXPECT_EQ(index.entries[1].kind, PKG_KIND_FREEDOS);

    // Two versions of a package: the newest is found.
    EXPECT_STREQ(pkg_index_find(&index, "edlin")->version, "2.24");
    EXPECT_EQ(pkg_index_find(&index, "NONE"), nullptr);
    pkg_index_free(&index);
}

TEST(PkgIndex, FormatReadsBack)
{
    pkg_index index, again;

    ASSERT_TRUE(pkg_index_parse(sample, &index, nullptr, 0));

    char *text = pkg_index_format(&index);

    ASSERT_NE(text, nullptr);
    ASSERT_TRUE(pkg_index_parse(text, &again, nullptr, 0)) << text;
    ASSERT_EQ(again.count, index.count);

    for(uint32_t i = 0; i < index.count; i++)
    {
        EXPECT_STREQ(again.entries[i].name, index.entries[i].name);
        EXPECT_STREQ(again.entries[i].file, index.entries[i].file);
        EXPECT_EQ(again.entries[i].kind, index.entries[i].kind);
        EXPECT_EQ(again.entries[i].size, index.entries[i].size);
        EXPECT_EQ(std::memcmp(again.entries[i].sha256, index.entries[i].sha256, 32), 0);
        EXPECT_EQ(again.entries[i].depend_count, index.entries[i].depend_count);
    }

    std::free(text);
    pkg_index_free(&index);
    pkg_index_free(&again);
}

TEST(PkgIndex, Errors)
{
    struct Case
    { const char *text, *error; };

    std::vector<Case> cases;
    const char        outside[] = "line 4: a package's File is missing or not in the repository";

    cases.push_back({"[Package]\nName=A\nFile=A.PKG\n", "line 3: a package has no Version"});
    cases.push_back({"[Package]\nName=A\nVersion=1\nFile=..\\X.PKG\n", outside});
    cases.push_back({"[Package]\nName=A\nVersion=1\nFile=C:X.PKG\n", outside});
    cases.push_back(
        {"[Package]\nName=A\nVersion=1\nFile=A.PKG\nKind=RPM\n", "line 5: a package's Kind is not DOS64 or FreeDOS"});
    cases.push_back({"[Package]\nName=A\nSize=many\n", "line 3: a package's Size is not a number"});
    cases.push_back({"[Package]\nName=A\nSHA256=abc\n", "line 3: a package's SHA256 is not 64 hexadecimal digits"});
    cases.push_back({"Name=A\n", "line 1: a line is not a key and its value"});

    for(auto &c : cases)
    {
        pkg_index index;
        char      error[128];

        EXPECT_FALSE(pkg_index_parse(c.text, &index, error, sizeof(error))) << c.text;
        EXPECT_STREQ(error, c.error) << c.text;
    }
}

TEST(PkgIndex, Lsm)
{
    // As FreeDOS's packages have them, with a description going on in the next lines and a date after the version.
    const char text[] = "Begin3\r\n"
                        "Title:          EDLIN\r\n"
                        "Version:        2.24 (2023-01-02)\r\n"
                        "Entered-date:   2023-01-02\r\n"
                        "Description:    A line editor,\r\n"
                        "                as MS-DOS had\r\n"
                        "Keywords:       edlin, editor\r\n"
                        "Copying-policy: GNU General Public License, Version 2\r\n"
                        "Primary-site:   https://example.org/edlin\r\n"
                        "End\r\n"
                        "Title: after the end\r\n";
    pkg_lsm    lsm;

    ASSERT_TRUE(pkg_lsm_parse(text, &lsm));
    EXPECT_STREQ(lsm.title, "EDLIN");
    EXPECT_STREQ(lsm.version, "2.24");
    EXPECT_STREQ(lsm.description, "A line editor, as MS-DOS had");
    EXPECT_STREQ(lsm.copying, "GNU General Public License, Version 2");
    EXPECT_STREQ(lsm.site, "https://example.org/edlin");

    EXPECT_FALSE(pkg_lsm_parse("Title: no begin\nVersion: 1\n", &lsm));
    EXPECT_FALSE(pkg_lsm_parse("Begin3\nTitle: no version\nEnd\n", &lsm));
}

TEST(PkgIndex, Signatures)
{
    Random random;
    char  *secret, *public_key, *other_secret, *other_public, *signature;

    ASSERT_TRUE(pkg_make_key(mbedtls_ctr_drbg_random, &random.drbg, &secret, &public_key));
    ASSERT_TRUE(pkg_make_key(mbedtls_ctr_drbg_random, &random.drbg, &other_secret, &other_public));
    EXPECT_NE(std::strstr(secret, "-----BEGIN EC PRIVATE KEY-----"), nullptr);
    EXPECT_NE(std::strstr(public_key, "-----BEGIN PUBLIC KEY-----"), nullptr);

    char id[33], other_id[33];

    ASSERT_TRUE(pkg_key_id(bytes(public_key), std::strlen(public_key), id));
    ASSERT_TRUE(pkg_key_id(bytes(other_public), std::strlen(other_public), other_id));
    EXPECT_EQ(std::strlen(id), 32u);
    EXPECT_STRNE(id, other_id);

    // As packages/KEYS keeps them, without the newline at the end.
    std::string trimmed = public_key;
    char        same[33];

    while(trimmed.back() == '\n') trimmed.pop_back();

    ASSERT_TRUE(pkg_key_id(bytes(trimmed.c_str()), trimmed.size(), same));
    EXPECT_STREQ(same, id);

    std::string data = sample;

    ASSERT_TRUE(pkg_sign(bytes(data.c_str()), data.size(), bytes(secret), std::strlen(secret), mbedtls_ctr_drbg_random,
                         &random.drbg, &signature));
    EXPECT_EQ(std::strncmp(signature, (std::string("Key=") + id).c_str(), 36), 0) << signature;

    // The key that signed verifies it; another key, other data, or a changed signature do not.
    EXPECT_TRUE(pkg_verify(bytes(data.c_str()), data.size(), signature, bytes(public_key), std::strlen(public_key)));
    EXPECT_TRUE(pkg_verify(bytes(data.c_str()), data.size(), signature, bytes(trimmed.c_str()), trimmed.size()));
    EXPECT_FALSE(
        pkg_verify(bytes(data.c_str()), data.size(), signature, bytes(other_public), std::strlen(other_public)));

    std::string changed = data;

    changed[changed.find("2.24")] = '3';
    EXPECT_FALSE(
        pkg_verify(bytes(changed.c_str()), changed.size(), signature, bytes(public_key), std::strlen(public_key)));

    std::string bad = signature;

    bad[bad.find("Signature=") + 20] ^= 1;
    EXPECT_FALSE(pkg_verify(bytes(data.c_str()), data.size(), bad.c_str(), bytes(public_key), std::strlen(public_key)));
    EXPECT_FALSE(pkg_verify(bytes(data.c_str()), data.size(), "Key=x\r\nSignature=zz\r\n", bytes(public_key),
                            std::strlen(public_key)));

    // A private key is not taken for a public one, nor text for a key.
    EXPECT_FALSE(pkg_key_id(bytes("not a key"), 9, id));
    // A package file's signature, made from its SHA-256, verifies as the data's, and the other way round.
    uint8_t digest[32];
    char   *by_digest;

    pkg_sha256(data.data(), data.size(), digest);
    ASSERT_TRUE(
        pkg_sign_digest(digest, bytes(secret), std::strlen(secret), mbedtls_ctr_drbg_random, &random.drbg, &by_digest));
    EXPECT_TRUE(pkg_verify(bytes(data.c_str()), data.size(), by_digest, bytes(public_key), std::strlen(public_key)));
    EXPECT_TRUE(pkg_verify_digest(digest, signature, bytes(public_key), std::strlen(public_key)));
    digest[0] ^= 1;
    EXPECT_FALSE(pkg_verify_digest(digest, by_digest, bytes(public_key), std::strlen(public_key)));
    std::free(by_digest);

    char *none = nullptr;

    EXPECT_FALSE(pkg_sign(bytes("x"), 1, bytes(public_key), std::strlen(public_key), mbedtls_ctr_drbg_random,
                          &random.drbg, &none));
    EXPECT_EQ(none, nullptr);

    for(char *p : {secret, public_key, other_secret, other_public, signature}) std::free(p);
}

TEST(PkgIndex, FreeDos)
{
    // As FreeDOS 1.3's base/index.gz has it, decompressed.
    const char text[] = "FD-REPOv1\tBuild time: 1750610532\tbase\t3\r\n"
                        "debug\t2.50\tProgram testing and editing tool\tCCAC2A34\r\n"
                        "chkdsk\tbeta 0.9.2 (rev A)\tCheck the disk for errors\t534172e7\r\n"
                        "bad.name\t1\tA name DOS64 cannot hold\t00000000\r\n";
    pkg_index  index;
    char       error[200];

    pkg_index_init(&index);
    ASSERT_TRUE(pkg_freedos_index_parse(text, &index, error, sizeof(error))) << error;
    ASSERT_EQ(index.count, 2u);

    const pkg_index_entry &debug = index.entries[0];

    EXPECT_STREQ(debug.name, "DEBUG");
    EXPECT_EQ(debug.kind, PKG_KIND_FREEDOS);
    EXPECT_STREQ(debug.version, "2.50");
    EXPECT_STREQ(debug.file, "debug.zip");
    EXPECT_STREQ(debug.description, "Program testing and editing tool");
    EXPECT_STREQ(debug.group, "base");
    EXPECT_TRUE(debug.crc_only);
    EXPECT_EQ(debug.crc32, 0xCCAC2A34u);
    EXPECT_EQ(debug.size, 0u);
    EXPECT_STREQ(index.entries[1].version, "beta 0.9.2 (rev A)");
    EXPECT_EQ(index.entries[1].crc32, 0x534172E7u);
    pkg_index_free(&index);

    pkg_index_init(&index);
    EXPECT_FALSE(pkg_freedos_index_parse("[Repository]\r\nTitle=DOS64\r\n", &index, error, sizeof(error)));
    EXPECT_FALSE(pkg_freedos_index_parse("FD-REPOv1\tx\tbase\t1\ndebug\t2.50\n", &index, error, sizeof(error)));
    EXPECT_STREQ(error, "line 2: a package's line is its name, version, description and CRC-32");
    EXPECT_FALSE(
        pkg_freedos_index_parse("FD-REPOv1\tx\tbase\t1\ndebug\t2.50\td\tnothex\n", &index, error, sizeof(error)));
    pkg_index_free(&index);
}