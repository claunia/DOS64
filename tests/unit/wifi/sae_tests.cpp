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
 * @file sae_tests.cpp
 * @brief Tests of the 802.11 layer's SAE: IEEE 802.11-2020 Annex J.10's test vectors of group 19, hunting and pecking
 * to the commit, the KCK, the PMK and the PMKID, and hash-to-element's PT and password element; then two peers'
 * exchange, their confirms, and the checks of a peer's commit.
 *
 * The vectors are J.10's, as hostap's common_module_tests.c gives them, taken as data.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "wifi_test.h"

namespace
{

/** A random source for the tests, xorshift64: the same bytes on every run. */
struct Random
{
    uint64_t state = 0x9E3779B97F4A7C15ull;

    static void bytes(void *context, uint8_t *buffer, size_t length)
    {
        auto *r = static_cast<Random *>(context);

        for(size_t i = 0; i < length; i++)
        {
            r->state ^= r->state << 13;
            r->state ^= r->state >> 7;
            r->state ^= r->state << 17;
            buffer[i] = uint8_t(r->state >> 24);
        }
    }
};

// J.10: the stations, the password, and what the local one picks.
const uint8_t local[6]   = {0x4d, 0x3f, 0x2f, 0xff, 0xe3, 0x87};
const uint8_t peer[6]    = {0xa5, 0xd8, 0xaa, 0x95, 0x8e, 0x3c};
const char    password[] = "mekmitasdigoat";

const char local_rand[] = "992465fd3daa3c60aa6565b7f62a2a7f2e12dd12f198faf4fbed89d7ff1ace94";
const char local_mask[] = "9507a90f777a044d6a0830b91ea3d5dd70bece44e1acffb86983b5e1bf9fb322";
const char local_commit[] =
    "13002e2c0f0db52440ad146d967114ce005ce1eab0aa2c2e5c2871b774f6c2575c65d5ad9e00829707aa36ba8b8"
    "59738fc961d08243505f47c035376d7ac4bc8d7b95083bf43827d0fc31ed778dd3671fd21a46d1091d64b6f9a1e1"
    "272621325dbe1";
const char peer_commit[] =
    "1300591b96f3397fb945100848e7b550543b6720d88337ee93fc49fd6df7e08b5223e71b9bb048d3873f2055695"
    "3a96c91536fd8ee6ca9b4a68a148b056a909be03e83ae208f60f8ef5537858074db06687032399862999b511e0a1"
    "552a5fea317c2";

TEST(WifiSae, HuntingAndPeckingVector)
{
    Random   r;
    wifi_sae sae = {};

    ASSERT_TRUE(wifi_sae_pwe_hnp(reinterpret_cast<const uint8_t *>(password), sizeof(password) - 1, local, peer,
                                 Random::bytes, &r, sae.pwe));

    // The password element is the same with the addresses the other way round: MAX || MIN.
    uint8_t other[WIFI_SAE_ELEMENT];

    ASSERT_TRUE(wifi_sae_pwe_hnp(reinterpret_cast<const uint8_t *>(password), sizeof(password) - 1, peer, local,
                                 Random::bytes, &r, other));
    EXPECT_EQ(hex(other, sizeof(other)), hex(sae.pwe, sizeof(sae.pwe)));

    // The commit, after the group: its scalar and element.
    auto rand = bytes(local_rand), mask = bytes(local_mask), commit = bytes(local_commit);

    ASSERT_TRUE(wifi_sae_commit_of(&sae, rand.data(), mask.data(), Random::bytes, &r));
    EXPECT_EQ(hex(sae.scalar, 32), hex(commit.data() + 2, 32));
    EXPECT_EQ(hex(sae.element, 64), hex(commit.data() + 34, 64));

    // The peer's commit: the KCK, the PMK and the PMKID.
    auto theirs = bytes(peer_commit);

    ASSERT_EQ(wifi_sae_process(&sae, theirs.data() + 2, theirs.data() + 34, Random::bytes, &r), WIFI_SAE_OK);
    EXPECT_EQ(hex(sae.kck, 32), "1e733f6d9bd53256287304338831b09a39406d121017073a5c30db36f36cb81a");
    EXPECT_EQ(hex(sae.pmk, 32), "4e4dfab1a2dd8ac1a91790f953faaa452ae5c6873ab75b63605ba663f8a7fe59");
    EXPECT_EQ(hex(sae.pmkid, 16), "8747a600eea3f9f22475df58ca1e5498");
}

TEST(WifiSae, HashToElementVector)
{
    // J.10's hash-to-element: the SSID, the password with its identifier, and two other stations.
    const uint8_t a[6] = {0x00, 0x09, 0x5b, 0x66, 0xec, 0x1e};
    const uint8_t b[6] = {0x00, 0x0b, 0x6b, 0xd9, 0x02, 0x46};
    Random        r;
    uint8_t       pt[WIFI_SAE_ELEMENT], pwe[WIFI_SAE_ELEMENT];

    ASSERT_TRUE(wifi_sae_pt(reinterpret_cast<const uint8_t *>("byteme"), 6, reinterpret_cast<const uint8_t *>(password),
                            sizeof(password) - 1, reinterpret_cast<const uint8_t *>("psk4internet"), 12, pt));
    ASSERT_TRUE(wifi_sae_pwe_h2e(pt, a, b, Random::bytes, &r, pwe));
    EXPECT_EQ(hex(pwe, 32), "c93049b9e64000f848201649e999f2b5c22dea69b5632c9df4d633b8aa1f6c1e");
    EXPECT_EQ(hex(pwe + 32, 32), "73634e94b53d82e7383a8d258199d9dc1a5ee8269d060382ccbf33e614ff59a0");

    // Without the identifier, another PT; the same for the same input.
    uint8_t plain1[WIFI_SAE_ELEMENT], plain2[WIFI_SAE_ELEMENT];

    ASSERT_TRUE(wifi_sae_pt(reinterpret_cast<const uint8_t *>("byteme"), 6, reinterpret_cast<const uint8_t *>(password),
                            sizeof(password) - 1, nullptr, 0, plain1));
    ASSERT_TRUE(wifi_sae_pt(reinterpret_cast<const uint8_t *>("byteme"), 6, reinterpret_cast<const uint8_t *>(password),
                            sizeof(password) - 1, nullptr, 0, plain2));
    EXPECT_NE(hex(plain1, 64), hex(pt, 64));
    EXPECT_EQ(hex(plain1, 64), hex(plain2, 64));
}

/** Two peers' exchange, each with its own random commit: the same keys, and confirms each takes. */
void exchange(bool h2e)
{
    Random   r;
    wifi_sae a = {}, b = {};
    auto     pw = reinterpret_cast<const uint8_t *>("a short one");

    if(h2e)
    {
        uint8_t pt[WIFI_SAE_ELEMENT];

        ASSERT_TRUE(wifi_sae_pt(reinterpret_cast<const uint8_t *>("HomeNet"), 7, pw, 11, nullptr, 0, pt));
        ASSERT_TRUE(wifi_sae_pwe_h2e(pt, local, peer, Random::bytes, &r, a.pwe));
        ASSERT_TRUE(wifi_sae_pwe_h2e(pt, peer, local, Random::bytes, &r, b.pwe));
    }
    else
    {
        ASSERT_TRUE(wifi_sae_pwe_hnp(pw, 11, local, peer, Random::bytes, &r, a.pwe));
        ASSERT_TRUE(wifi_sae_pwe_hnp(pw, 11, peer, local, Random::bytes, &r, b.pwe));
    }

    EXPECT_EQ(hex(a.pwe, 64), hex(b.pwe, 64));
    ASSERT_TRUE(wifi_sae_commit(&a, Random::bytes, &r));
    ASSERT_TRUE(wifi_sae_commit(&b, Random::bytes, &r));
    EXPECT_NE(hex(a.scalar, 32), hex(b.scalar, 32));

    // Each takes the other's commit: the same PMK and PMKID.
    ASSERT_EQ(wifi_sae_process(&a, b.scalar, b.element, Random::bytes, &r), WIFI_SAE_OK);
    ASSERT_EQ(wifi_sae_process(&b, a.scalar, a.element, Random::bytes, &r), WIFI_SAE_OK);
    EXPECT_EQ(hex(a.pmk, 32), hex(b.pmk, 32));
    EXPECT_EQ(hex(a.kck, 32), hex(b.kck, 32));
    EXPECT_EQ(hex(a.pmkid, 16), hex(b.pmkid, 16));

    // Each confirm checks on the other side, of its own send-confirm only.
    uint8_t confirm[32];

    ASSERT_TRUE(wifi_sae_confirm(&a, 1, confirm));
    EXPECT_TRUE(wifi_sae_confirm_ok(&b, 1, confirm));
    EXPECT_FALSE(wifi_sae_confirm_ok(&b, 2, confirm));
    EXPECT_FALSE(wifi_sae_confirm_ok(&a, 1, confirm));
    confirm[5] ^= 1;
    EXPECT_FALSE(wifi_sae_confirm_ok(&b, 1, confirm));
}

TEST(WifiSae, ExchangeHuntingAndPecking) { exchange(false); }

TEST(WifiSae, ExchangeHashToElement) { exchange(true); }

TEST(WifiSae, AnotherPasswordConfirmsNot)
{
    Random   r;
    wifi_sae a = {}, b = {};

    ASSERT_TRUE(wifi_sae_pwe_hnp(reinterpret_cast<const uint8_t *>("right"), 5, local, peer, Random::bytes, &r, a.pwe));
    ASSERT_TRUE(wifi_sae_pwe_hnp(reinterpret_cast<const uint8_t *>("wrong"), 5, peer, local, Random::bytes, &r, b.pwe));
    ASSERT_TRUE(wifi_sae_commit(&a, Random::bytes, &r));
    ASSERT_TRUE(wifi_sae_commit(&b, Random::bytes, &r));
    ASSERT_EQ(wifi_sae_process(&a, b.scalar, b.element, Random::bytes, &r), WIFI_SAE_OK);
    ASSERT_EQ(wifi_sae_process(&b, a.scalar, a.element, Random::bytes, &r), WIFI_SAE_OK);
    EXPECT_NE(hex(a.pmk, 32), hex(b.pmk, 32));

    uint8_t confirm[32];

    ASSERT_TRUE(wifi_sae_confirm(&a, 1, confirm));
    EXPECT_FALSE(wifi_sae_confirm_ok(&b, 1, confirm));
}

TEST(WifiSae, PeerCommitsChecked)
{
    Random   r;
    wifi_sae sae = {};
    auto     pw  = reinterpret_cast<const uint8_t *>(password);

    ASSERT_TRUE(wifi_sae_pwe_hnp(pw, sizeof(password) - 1, local, peer, Random::bytes, &r, sae.pwe));
    ASSERT_TRUE(wifi_sae_commit(&sae, Random::bytes, &r));

    auto theirs = bytes(peer_commit);

    // Its own commit reflected.
    EXPECT_EQ(wifi_sae_process(&sae, sae.scalar, sae.element, Random::bytes, &r), WIFI_SAE_REFLECTION);

    // A scalar of 0, 1, or the order r.
    uint8_t scalar[32] = {};

    EXPECT_EQ(wifi_sae_process(&sae, scalar, theirs.data() + 34, Random::bytes, &r), WIFI_SAE_INVALID);
    scalar[31] = 1;
    EXPECT_EQ(wifi_sae_process(&sae, scalar, theirs.data() + 34, Random::bytes, &r), WIFI_SAE_INVALID);

    auto order = bytes("ffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551");

    EXPECT_EQ(wifi_sae_process(&sae, order.data(), theirs.data() + 34, Random::bytes, &r), WIFI_SAE_INVALID);

    // An element off the curve.
    std::vector<uint8_t> element(theirs.begin() + 34, theirs.begin() + 98);

    element[63] ^= 1;
    EXPECT_EQ(wifi_sae_process(&sae, theirs.data() + 2, element.data(), Random::bytes, &r), WIFI_SAE_INVALID);

    // The right one.
    EXPECT_EQ(wifi_sae_process(&sae, theirs.data() + 2, theirs.data() + 34, Random::bytes, &r), WIFI_SAE_OK);
}

TEST(WifiSae, KdfSha256)
{
    // The KDF's construction, against HMAC-SHA256 reckoned for it: i = 1 and 2, the label, the context, 512 bits.
    uint8_t key[32], out[64], expected[32];

    for(int i = 0; i < 32; i++) key[i] = uint8_t(i);

    ASSERT_EQ(wifi_kdf_sha256(key, 32, "label", reinterpret_cast<const uint8_t *>("ctx"), 3, out, 512), 0);

    for(uint8_t i = 1; i <= 2; i++)
    {
        std::vector<uint8_t> input = {i, 0, 'l', 'a', 'b', 'e', 'l', 'c', 't', 'x', 0x00, 0x02};

        ASSERT_EQ(wifi_hmac_sha256(key, 32, input.data(), input.size(), expected), 0);
        EXPECT_EQ(hex(out + 32 * (i - 1), 32), hex(expected, 32));
    }
}

}  // namespace