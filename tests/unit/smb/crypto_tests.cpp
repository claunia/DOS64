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
 * @file crypto_tests.cpp
 * @brief Tests of lib/smb's hashes against the test suites of their RFCs.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "smb/crypto.h"

namespace
{
std::string Hex(const uint8_t *digest, size_t length = 16)
{
    static const char digits[] = "0123456789abcdef";
    std::string       text;

    for(size_t i = 0; i < length; i++)
    {
        text += digits[digest[i] >> 4];
        text += digits[digest[i] & 15];
    }

    return text;
}

std::string Md4(const std::string &text)
{
    uint8_t digest[16];

    smb_md4(text.data(), text.size(), digest);
    return Hex(digest);
}

std::string Md5(const std::string &text)
{
    uint8_t digest[16];

    smb_md5(text.data(), text.size(), digest);
    return Hex(digest);
}
}  // namespace

TEST(SmbCrypto, Md4MatchesRfc1320)
{
    EXPECT_EQ("31d6cfe0d16ae931b73c59d7e0c089c0", Md4(""));
    EXPECT_EQ("bde52cb31de33e46245e05fbdbd6fb24", Md4("a"));
    EXPECT_EQ("a448017aaf21d8525fc10ae87aa6729d", Md4("abc"));
    EXPECT_EQ("d9130a8164549fe818874806e1c7014b", Md4("message digest"));
    EXPECT_EQ("d79e1c308aa5bbcdeea8ed63df412da9", Md4("abcdefghijklmnopqrstuvwxyz"));
    EXPECT_EQ("043f8582f241db351ce627e153e7f0e4",
              Md4("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"));
    EXPECT_EQ("e33b4ddc9c38f2199c3e7b164fcc0536",
              Md4("12345678901234567890123456789012345678901234567890123456789012345678901234567890"));
}

TEST(SmbCrypto, Md5MatchesRfc1321)
{
    EXPECT_EQ("d41d8cd98f00b204e9800998ecf8427e", Md5(""));
    EXPECT_EQ("0cc175b9c0f1b6a831c399e269772661", Md5("a"));
    EXPECT_EQ("900150983cd24fb0d6963f7d28e17f72", Md5("abc"));
    EXPECT_EQ("f96b697d7cb7938d525a2f31aaf161d0", Md5("message digest"));
    EXPECT_EQ("57edf4a22be3c955ac49da2e2107b67a",
              Md5("12345678901234567890123456789012345678901234567890123456789012345678901234567890"));
}

TEST(SmbCrypto, Md5InPieces)
{
    std::string text(1000, 'q');
    smb_md      md;
    uint8_t     digest[16];

    smb_md5_init(&md);

    for(size_t at = 0; at < text.size(); at += 37)
        smb_md_update(&md, text.data() + at, std::min<size_t>(37, text.size() - at));

    smb_md_final(&md, digest);
    EXPECT_EQ(Md5(text), Hex(digest));
}

TEST(SmbCrypto, HmacMd5MatchesRfc2104)
{
    uint8_t digest[16];
    uint8_t key[16];

    std::memset(key, 0x0b, 16);
    smb_hmac_md5(key, 16, "Hi There", 8, digest);
    EXPECT_EQ("9294727a3638bb1c13f48ef8158bfc9d", Hex(digest));

    smb_hmac_md5("Jefe", 4, "what do ya want for nothing?", 28, digest);
    EXPECT_EQ("750c783e6ab0b503eaa86e310a5db738", Hex(digest));

    uint8_t data[50];

    std::memset(key, 0xAA, 16);
    std::memset(data, 0xDD, 50);
    smb_hmac_md5(key, 16, data, 50, digest);
    EXPECT_EQ("56be34521d144c88dbb8c733f0e8b3f6", Hex(digest));

    // RFC 2202's key longer than a block.
    uint8_t long_key[80];

    std::memset(long_key, 0xAA, 80);
    smb_hmac_md5(long_key, 80, "Test Using Larger Than Block-Size Key - Hash Key First", 54, digest);
    EXPECT_EQ("6b1ab7fe4bd7bf8f0b62e6ce61b9d0cd", Hex(digest));
}

TEST(SmbCrypto, Rc4MatchesKnownStreams)
{
    uint8_t data[16];

    std::memcpy(data, "Plaintext", 9);
    smb_rc4((const uint8_t *)"Key", 3, data, 9);
    EXPECT_EQ("bbf316e8d940af0ad3", Hex(data, 9));

    std::memcpy(data, "pedia", 5);
    smb_rc4((const uint8_t *)"Wiki", 4, data, 5);
    EXPECT_EQ("1021bf0420", Hex(data, 5));

    // It is its own inverse.
    smb_rc4((const uint8_t *)"Wiki", 4, data, 5);
    EXPECT_EQ(0, std::memcmp(data, "pedia", 5));
}

TEST(SmbCrypto, DesMatchesKnownBlocks)
{
    const uint8_t key[8]   = {0x13, 0x34, 0x57, 0x79, 0x9B, 0xBC, 0xDF, 0xF1};
    const uint8_t plain[8] = {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF};
    uint8_t       out[8];

    smb_des_encrypt(key, plain, out);
    EXPECT_EQ("85e813540f0ab405", Hex(out, 8));

    const uint8_t key2[8]   = {0x0E, 0x32, 0x92, 0x32, 0xEA, 0x6D, 0x0D, 0x73};
    const uint8_t plain2[8] = {0x87, 0x87, 0x87, 0x87, 0x87, 0x87, 0x87, 0x87};

    smb_des_encrypt(key2, plain2, out);
    EXPECT_EQ("0000000000000000", Hex(out, 8));

    // The parity bits do not count.
    const uint8_t key3[8] = {0x12, 0x35, 0x56, 0x78, 0x9A, 0xBD, 0xDE, 0xF0};

    smb_des_encrypt(key3, plain, out);
    EXPECT_EQ("85e813540f0ab405", Hex(out, 8));
}

TEST(SmbCrypto, HmacSha256MatchesRfc4231)
{
    // Test case 2: key "Jefe".
    const char text[] = "what do ya want for nothing?";
    uint8_t    digest[32];

    smb_hmac_sha256("Jefe", 4, text, sizeof(text) - 1, digest);
    EXPECT_EQ("5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843", Hex(digest, 32));
}

TEST(SmbCrypto, AesCmacMatchesRfc4493)
{
    const uint8_t key[16]     = {0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6,
                                 0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c};
    const uint8_t message[16] = {0x6b, 0xc1, 0xbe, 0xe2, 0x2e, 0x40, 0x9f, 0x96,
                                 0xe9, 0x3d, 0x7e, 0x11, 0x73, 0x93, 0x17, 0x2a};
    uint8_t       mac[16];

    smb_aes_cmac(key, message, 0, mac);
    EXPECT_EQ("bb1d6929e95937287fa37d129b756746", Hex(mac));
    smb_aes_cmac(key, message, sizeof(message), mac);
    EXPECT_EQ("070a16b46b4d4144f79bdd9dd04a287c", Hex(mac));
}

TEST(SmbCrypto, DerivesSmb30SigningKey)
{
    // Microsoft's SMB 3.0 test vectors: the signing key from a session key.
    const uint8_t session[16] = {0x7c, 0xd4, 0x51, 0x82, 0x5d, 0x04, 0x50, 0xd2,
                                 0x35, 0x42, 0x4e, 0x44, 0xba, 0x6e, 0x78, 0xcc};
    uint8_t       key[16];

    smb_kdf(session, "SMB2AESCMAC", 12, "SmbSign", 8, key);
    EXPECT_EQ("0b7e9c5cac36c0f6ea9ab275298cedce", Hex(key));
}

TEST(SmbCrypto, AesCcmRoundTripsAndRefusesTampering)
{
    const uint8_t key[16]   = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    const uint8_t nonce[11] = {0x42};
    uint8_t       aad[32]   = {7};
    uint8_t       data[100], tag[16];

    for(int i = 0; i < 100; i++) data[i] = (uint8_t)i;

    smb_aes_ccm_encrypt(key, nonce, aad, sizeof(aad), data, sizeof(data), tag);
    EXPECT_NE(5, data[5]);

    uint8_t copy[100];

    std::memcpy(copy, data, sizeof(copy));
    ASSERT_TRUE(smb_aes_ccm_decrypt(key, nonce, aad, sizeof(aad), copy, sizeof(copy), tag));

    for(int i = 0; i < 100; i++) EXPECT_EQ(i, copy[i]);

    std::memcpy(copy, data, sizeof(copy));
    copy[50] ^= 1;
    EXPECT_FALSE(smb_aes_ccm_decrypt(key, nonce, aad, sizeof(aad), copy, sizeof(copy), tag));

    std::memcpy(copy, data, sizeof(copy));
    aad[0] ^= 1;
    EXPECT_FALSE(smb_aes_ccm_decrypt(key, nonce, aad, sizeof(aad), copy, sizeof(copy), tag));
}