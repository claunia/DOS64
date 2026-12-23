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
 * @file smpcrypto_tests.cpp
 * @brief Unit tests for Bluetooth's pairing cryptography (drivers/bluetooth/smpcrypto.c), against the sample data of
 * the Bluetooth Core Specification 5.4.
 *
 * Volume 3, part H: 2.2.3 and 2.2.4 (c1 and s1) and appendix D (AES-CMAC, f4, f5, f6, g2, h6, ah, h7 and the key
 * conversions); volume 2, part G, 7.1.2 (P-256) and 7.2 (f1, g, f2 and f3 with P-256). The specification writes every
 * value most significant byte first; the functions keep them least significant byte first, so le() turns them round.
 */

#include <gtest/gtest.h>

#include <cstdlib>
#include <string>
#include <vector>

#include "smpcrypto.h"

namespace
{
/** Bytes written as hexadecimal digits, spaces allowed, in their own order. */
std::vector<uint8_t> bytes(const std::string &hex)
{
    std::vector<uint8_t> out;
    std::string          digits;

    for(char c : hex)
        if(c != ' ') digits += c;

    for(size_t i = 0; i + 1 < digits.size(); i += 2)
        out.push_back((uint8_t)std::stoul(digits.substr(i, 2), nullptr, 16));

    return out;
}

/** A number written most significant byte first, kept least significant byte first. */
std::vector<uint8_t> le(const std::string &hex)
{
    std::vector<uint8_t> out = bytes(hex);

    return {out.rbegin(), out.rend()};
}

std::vector<uint8_t> v(const uint8_t *data, size_t length) { return {data, data + length}; }

/** A random source for mbedTLS's blinding: rand(), which the results do not depend on. */
void random_bytes(void *, uint8_t *out, size_t length)
{
    for(size_t i = 0; i < length; i++) out[i] = (uint8_t)std::rand();
}

const char *const u_hex  = "20b003d2 f297be2c 5e2c83a7 e9f9a5b9 eff49111 acf4fddb cc030148 0e359de6";
const char *const v_hex  = "55188b3d 32f6bb9a 900afcfb eed4e72a 59cb9ac2 f19d7cfb 6b4fdd49 f47fc5fd";
const char *const w_hex  = "ec0234a3 57c8ad05 341010a6 0a397d9b 99796b13 b4f866f1 868d34f3 73bfa698";
const char *const n1_hex = "d5cb8454 d177733e ffffb2ec 712baeab";
const char *const n2_hex = "a6e8e7cc 25a75f6e 216583f7 ff3dc4cf";
const char *const a1_hex = "56123737bfce";
const char *const a2_hex = "a713702dcfc1";
}  // namespace

TEST(SmpCrypto, AesCmacRfc4493)
{
    const std::vector<uint8_t> key = bytes("2b7e1516 28aed2a6 abf71588 09cf4f3c");
    const std::vector<uint8_t> m   = bytes("6bc1bee2 2e409f96 e93d7e11 7393172a ae2d8a57 1e03ac9c 9eb76fac 45af8e51"
                                           "30c81c46 a35ce411 e5fbc119 1a0a52ef f69f2445 df4f9b17 ad2b417b e66c3710");
    uint8_t                    mac[16];

    ASSERT_TRUE(smp_aes_cmac(key.data(), m.data(), 0, mac));
    EXPECT_EQ(v(mac, 16), bytes("bb1d6929 e9593728 7fa37d12 9b756746"));
    ASSERT_TRUE(smp_aes_cmac(key.data(), m.data(), 16, mac));
    EXPECT_EQ(v(mac, 16), bytes("070a16b4 6b4d4144 f79bdd9d d04a287c"));
    ASSERT_TRUE(smp_aes_cmac(key.data(), m.data(), 40, mac));
    EXPECT_EQ(v(mac, 16), bytes("dfa66747 de9ae630 30ca3261 1497c827"));
    ASSERT_TRUE(smp_aes_cmac(key.data(), m.data(), 64, mac));
    EXPECT_EQ(v(mac, 16), bytes("51f0bebf 7e3b9d92 fc497417 79363cfe"));
}

TEST(SmpCrypto, E)
{
    // AES_128(key, 0) of RFC 4493's subkey generation, D.1.
    const std::vector<uint8_t> key      = le("2b7e1516 28aed2a6 abf71588 09cf4f3c");
    const uint8_t              zero[16] = {};
    uint8_t                    out[16];

    ASSERT_TRUE(smp_e(key.data(), zero, out));
    EXPECT_EQ(v(out, 16), le("7df76b0c 1ab899b3 3e42f047 b91b546f"));
}

TEST(SmpCrypto, C1)
{
    // 2.2.3: preq 0x07071000000101 and pres 0x05000800000302, the commands as they went, code first.
    const uint8_t              k[16] = {};
    const std::vector<uint8_t> r     = le("5783D52156AD6F0E6388274EC6702EE0");
    const std::vector<uint8_t> preq = le("07071000000101"), pres = le("05000800000302");
    const std::vector<uint8_t> ia = le("A1A2A3A4A5A6"), ra = le("B1B2B3B4B5B6");
    uint8_t                    out[16];

    EXPECT_EQ(preq[0], 0x01);
    ASSERT_TRUE(smp_c1(k, r.data(), preq.data(), pres.data(), true, ia.data(), false, ra.data(), out));
    EXPECT_EQ(v(out, 16), le("1E1E3FEF878988EAD2A74DC5BEF13B86"));
}

TEST(SmpCrypto, S1)
{
    const uint8_t              k[16] = {};
    const std::vector<uint8_t> r1    = le("000F0E0D0C0B0A091122334455667788");
    const std::vector<uint8_t> r2    = le("010203040506070899AABBCCDDEEFF00");
    uint8_t                    out[16];

    ASSERT_TRUE(smp_s1(k, r1.data(), r2.data(), out));
    EXPECT_EQ(v(out, 16), le("9a1fe1f0e8b0f49b5b4216ae796da062"));
}

TEST(SmpCrypto, F4)
{
    const std::vector<uint8_t> u = le(u_hex), vv = le(v_hex), x = le(n1_hex);
    uint8_t                    out[16];

    ASSERT_TRUE(smp_f4(u.data(), vv.data(), x.data(), 0, out));
    EXPECT_EQ(v(out, 16), le("f2c916f1 07a9bd1c f1eda1be a974872d"));
}

TEST(SmpCrypto, F5)
{
    const std::vector<uint8_t> w = le(w_hex), n1 = le(n1_hex), n2 = le(n2_hex);
    const std::vector<uint8_t> a1 = le(a1_hex), a2 = le(a2_hex);
    uint8_t                    mac_key[16], ltk[16];

    // A1 00561237 37bfce and A2 00a71370 2dcfc1: public addresses.
    ASSERT_TRUE(smp_f5(w.data(), n1.data(), n2.data(), false, a1.data(), false, a2.data(), mac_key, ltk));
    EXPECT_EQ(v(mac_key, 16), le("2965f176 a1084a02 fd3f6a20 ce636e20"));
    EXPECT_EQ(v(ltk, 16), le("69867911 69d7cd23 980522b5 94750a38"));
}

TEST(SmpCrypto, F6)
{
    const std::vector<uint8_t> mac_key = le("2965f176 a1084a02 fd3f6a20 ce636e20"), n1 = le(n1_hex), n2 = le(n2_hex);
    const std::vector<uint8_t> r = le("12a3343b b453bb54 08da42d2 0c2d0fc8"), iocap = le("010102");
    const std::vector<uint8_t> a1 = le(a1_hex), a2 = le(a2_hex);
    uint8_t                    out[16];

    ASSERT_TRUE(
        smp_f6(mac_key.data(), n1.data(), n2.data(), r.data(), iocap.data(), false, a1.data(), false, a2.data(), out));
    EXPECT_EQ(v(out, 16), le("e3c47398 9cd0e8c5 d26c0b09 da958f61"));
}

TEST(SmpCrypto, G2)
{
    const std::vector<uint8_t> u = le(u_hex), vv = le(v_hex), x = le(n1_hex), y = le(n2_hex);
    uint32_t                   value = 0;

    ASSERT_TRUE(smp_g2(u.data(), vv.data(), x.data(), y.data(), &value));
    EXPECT_EQ(value, 0x2f9ed5bau);
    EXPECT_EQ(value % 1000000, 938554u);
}

TEST(SmpCrypto, H6H7)
{
    const std::vector<uint8_t> key = le("ec0234a3 57c8ad05 341010a6 0a397d9b");
    uint8_t                    out[16];

    ASSERT_TRUE(smp_h6(key.data(), SMP_KEYID_LEBR, out));
    EXPECT_EQ(v(out, 16), le("2d9ae102 e76dc91c e8d3a9e2 80b16399"));
    ASSERT_TRUE(smp_h7(SMP_KEYID_TMP1, key.data(), out));
    EXPECT_EQ(v(out, 16), le("fb173597 c6a3c0ec d2998c2a 75a57011"));
}

TEST(SmpCrypto, Ah)
{
    const std::vector<uint8_t> irk = le("ec0234a3 57c8ad05 341010a6 0a397d9b"), prand = le("708194");
    uint8_t                    hash[3];

    ASSERT_TRUE(smp_ah(irk.data(), prand.data(), hash));
    EXPECT_EQ(v(hash, 3), le("0dfbaa"));
}

TEST(SmpCrypto, KeyConversions)
{
    const std::vector<uint8_t> ltk      = le("368df9bc e3264b58 bd066c33 334fbf64");
    const std::vector<uint8_t> link_key = le("05040302 01000908 07060504 03020100");
    uint8_t                    out[16];

    ASSERT_TRUE(smp_ltk_to_link_key(ltk.data(), true, out));
    EXPECT_EQ(v(out, 16), le("287ad379 dca40253 0a39f1f4 3047b835"));
    ASSERT_TRUE(smp_ltk_to_link_key(ltk.data(), false, out));
    EXPECT_EQ(v(out, 16), le("bc1ca4ef 633fc1bd 0d8230af ee388fb0"));
    ASSERT_TRUE(smp_link_key_to_ltk(link_key.data(), true, out));
    EXPECT_EQ(v(out, 16), le("e85e09eb 5eccb3e2 69418a13 3211bc79"));
    ASSERT_TRUE(smp_link_key_to_ltk(link_key.data(), false, out));
    EXPECT_EQ(v(out, 16), le("a813fb72 f1a3dfa1 8a2c9a43 f10d0a30"));
}

TEST(SmpCrypto, SspF1)
{
    const std::vector<uint8_t> u = le(u_hex), vv = le(v_hex), x = le(n1_hex);
    uint8_t                    out[16];

    ASSERT_TRUE(ssp_f1(u.data(), vv.data(), x.data(), 0x00, out));
    EXPECT_EQ(v(out, 16), le("D301CE92CC7B9E3F51D2924B8B33FACA"));
    ASSERT_TRUE(ssp_f1(u.data(), vv.data(), x.data(), 0x80, out));
    EXPECT_EQ(v(out, 16), le("7E431112C10DE8A3984C8AC8149FF6EC"));
}

TEST(SmpCrypto, SspG)
{
    const std::vector<uint8_t> u = le(u_hex), vv = le(v_hex), x = le(n1_hex), y = le(n2_hex);
    uint32_t                   value = 0;

    // The sample's "output", 000240E0, is already the six digits, 147680, in hexadecimal: g's 32 bits are 5FDA62E0h
    // (1608147680), whose six least significant digits they are.
    ASSERT_TRUE(ssp_g(u.data(), vv.data(), x.data(), y.data(), &value));
    EXPECT_EQ(value % 1000000, 0x000240E0u);
    EXPECT_EQ(value, 1608147680u);
}

TEST(SmpCrypto, SspF2F3)
{
    const std::vector<uint8_t> w = le(w_hex), n1 = le(n1_hex), n2 = le(n2_hex), a1 = le(a1_hex), a2 = le(a2_hex);
    const std::vector<uint8_t> r = le("12a3343bb453bb5408da42d20c2d0fc8"), iocap = le("000000");
    uint8_t                    out[16];

    ASSERT_TRUE(ssp_f2(w.data(), n1.data(), n2.data(), SMP_KEYID_BTLK, a1.data(), a2.data(), out));
    EXPECT_EQ(v(out, 16), le("47300bb95c7404129450674b1741104d"));
    ASSERT_TRUE(ssp_f3(w.data(), n1.data(), n2.data(), r.data(), iocap.data(), a1.data(), a2.data(), out));
    EXPECT_EQ(v(out, 16), le("5634c83c9996a86b53473fe25979ec90"));
}

TEST(SmpCrypto, P256SampleData)
{
    // Volume 2, part G, 7.1.2: both data sets, each side's public key from its private one and the same DHKey.
    struct Set
    { const char *private_a, *private_b, *ax, *ay, *bx, *by, *dhkey; };

    // clang-format off
    const Set sets[] = {
        {"3f49f6d4 a3c55f38 74c9b3e3 d2103f50 4aff607b eb40b799 5899b8a6 cd3c1abd",
         v_hex,
         u_hex,
         "dc809c49 652aeb6d 63329abf 5a52155c 766345c2 8fed3024 741c8ed0 1589d28b",
         "1ea1f0f0 1faf1d96 09592284 f19e4c00 47b58afd 8615a69f 559077b2 2faaa190",
         "4c55f33e 429dad37 7356703a 9ab85160 472d1130 e28e3676 5f89aff9 15b1214a",
         w_hex},
        {"06a51669 3c9aa31a 6084545d 0c5db641 b48572b9 7203ddff b7ac73f7 d0457663",
         "529aa067 0d72cd64 97502ed4 73502b03 7e8803b5 c60829a5 a3caa219 505530ba",
         "2c31a47b 5779809e f44cb5ea af5c3e43 d5f8faad 4a8794cb 987e9b03 745c78dd",
         "91951218 3898dfbe cd52e240 8e43871f d0211091 17bd3ed4 eaf84377 43715d4f",
         "f465e43f f23d3f1b 9dc7dfc0 4da87581 84dbc966 204796ec cf0d6cf5 e16500cc",
         "0201d048 bcbbd899 eeefc424 164e33c2 01c2b010 ca6b4d43 a8a155ca d8ecb279",
         "ab85843a 2f6d883f 62e5684b 38e30733 5fe6e194 5ecd1960 4105c6f2 3221eb69"},
    };
    // clang-format on

    for(const Set &s : sets)
    {
        std::vector<uint8_t> a = le(s.private_a), b = le(s.private_b);
        std::vector<uint8_t> public_a = le(s.ax), public_b = le(s.bx);
        std::vector<uint8_t> ay = le(s.ay), by = le(s.by);
        uint8_t              key[64], dhkey[32];

        public_a.insert(public_a.end(), ay.begin(), ay.end());
        public_b.insert(public_b.end(), by.begin(), by.end());

        ASSERT_TRUE(smp_p256_public_key(a.data(), random_bytes, nullptr, key));
        EXPECT_EQ(v(key, 64), public_a);
        ASSERT_TRUE(smp_p256_public_key(b.data(), random_bytes, nullptr, key));
        EXPECT_EQ(v(key, 64), public_b);
        EXPECT_TRUE(smp_p256_valid(public_a.data()));
        EXPECT_TRUE(smp_p256_valid(public_b.data()));

        ASSERT_TRUE(smp_p256_dhkey(a.data(), public_b.data(), random_bytes, nullptr, dhkey));
        EXPECT_EQ(v(dhkey, 32), le(s.dhkey));
        ASSERT_TRUE(smp_p256_dhkey(b.data(), public_a.data(), random_bytes, nullptr, dhkey));
        EXPECT_EQ(v(dhkey, 32), le(s.dhkey));
    }
}

TEST(SmpCrypto, DebugKey)
{
    uint8_t key[64];

    // The debug public key is the debug private key's, and the first P-256 sample set's A.
    ASSERT_TRUE(smp_p256_public_key(smp_debug_private_key, random_bytes, nullptr, key));
    EXPECT_EQ(v(key, 64), v(smp_debug_public_key, 64));
    EXPECT_EQ(v(smp_debug_public_key, 32), le(u_hex));
    EXPECT_TRUE(smp_p256_is_debug(key));

    key[0] ^= 1;
    EXPECT_FALSE(smp_p256_is_debug(key));
}

TEST(SmpCrypto, InvalidPublicKeys)
{
    uint8_t private_key[32], key[64], bad[64], dhkey[32];

    ASSERT_TRUE(smp_p256_generate(random_bytes, nullptr, private_key, key));
    EXPECT_TRUE(smp_p256_valid(key));

    // Off the curve: the "Invalid Curve" attack's key, Y changed so that it is a point of another curve.
    std::copy(key, key + 64, bad);
    bad[32] ^= 0x01;
    EXPECT_FALSE(smp_p256_valid(bad));
    EXPECT_FALSE(smp_p256_dhkey(private_key, bad, random_bytes, nullptr, dhkey));

    // (0, 0), which some stacks took as the point at infinity.
    std::fill(bad, bad + 64, 0);
    EXPECT_FALSE(smp_p256_valid(bad));
    EXPECT_FALSE(smp_p256_dhkey(private_key, bad, random_bytes, nullptr, dhkey));

    // X of the valid key with Y = 0: the attack's "small subgroup" point of the erratum, not on P-256.
    std::copy(key, key + 32, bad);
    EXPECT_FALSE(smp_p256_valid(bad));

    // Coordinates beyond p.
    std::fill(bad, bad + 64, 0xFF);
    EXPECT_FALSE(smp_p256_valid(bad));
}

TEST(SmpCrypto, GeneratedPairsAgree)
{
    uint8_t a[32], b[32], public_a[64], public_b[64], dhkey_a[32], dhkey_b[32];

    ASSERT_TRUE(smp_p256_generate(random_bytes, nullptr, a, public_a));
    ASSERT_TRUE(smp_p256_generate(random_bytes, nullptr, b, public_b));
    ASSERT_TRUE(smp_p256_dhkey(a, public_b, random_bytes, nullptr, dhkey_a));
    ASSERT_TRUE(smp_p256_dhkey(b, public_a, random_bytes, nullptr, dhkey_b));
    EXPECT_EQ(v(dhkey_a, 32), v(dhkey_b, 32));

    EXPECT_FALSE(smp_p256_reflected(public_a, public_b));
    EXPECT_TRUE(smp_p256_reflected(public_a, public_a));
    EXPECT_FALSE(smp_p256_reflected(smp_debug_public_key, smp_debug_public_key));
}