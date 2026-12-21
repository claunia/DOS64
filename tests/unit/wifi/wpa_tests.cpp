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
 * @file wpa_tests.cpp
 * @brief Tests of the 802.11 layer's WPA2-Personal keys: the PSK, the PRF and the PTK, EAPOL-Key frames and their MIC,
 * AES's key unwrap and the key data's KDEs.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "wifi_test.h"

namespace
{

TEST(WifiPsk, IeeeVectors)
{
    // IEEE 802.11-2020 J.4.2.
    uint8_t pmk[WIFI_PMK_LENGTH];

    ASSERT_TRUE(wifi_pmk("password", 8, reinterpret_cast<const uint8_t *>("IEEE"), 4, pmk));
    EXPECT_EQ(hex(pmk, sizeof(pmk)), "f42c6fc52df0ebef9ebb4b90b38a5f902e83fe1b135a70e23aed762e9710a12e");

    ASSERT_TRUE(wifi_pmk("ThisIsAPassword", 15, reinterpret_cast<const uint8_t *>("ThisIsASSID"), 11, pmk));
    EXPECT_EQ(hex(pmk, sizeof(pmk)), "0dc0d6eb90555ed6419756b9a15ec3e3209b63df707dd508d14581f8982721af");
}

TEST(WifiPsk, HexadecimalIsThePskItself)
{
    std::string psk = "f42c6fc52df0ebef9ebb4b90b38a5f902e83fe1b135a70e23aed762e9710A12E";
    uint8_t     pmk[WIFI_PMK_LENGTH];

    ASSERT_TRUE(wifi_pmk(psk.data(), psk.size(), reinterpret_cast<const uint8_t *>("x"), 1, pmk));
    EXPECT_EQ(hex(pmk, sizeof(pmk)), "f42c6fc52df0ebef9ebb4b90b38a5f902e83fe1b135a70e23aed762e9710a12e");
}

TEST(WifiPsk, PassphraseForms)
{
    EXPECT_FALSE(wifi_passphrase_valid("short", 5));
    EXPECT_TRUE(wifi_passphrase_valid("8 chars!", 8));
    EXPECT_FALSE(wifi_passphrase_valid("tab\tinside", 10));
    EXPECT_TRUE(wifi_passphrase_valid(std::string(63, 'a').data(), 63));
    EXPECT_FALSE(wifi_passphrase_valid(std::string(64, 'g').data(), 64));
    EXPECT_TRUE(wifi_passphrase_valid(std::string(64, 'F').data(), 64));
    EXPECT_FALSE(wifi_passphrase_valid(std::string(65, 'a').data(), 65));
}

TEST(WifiPrf, Rfc2104Vector)
{
    // The PRF test vector of IEEE 802.11's Annex J.3: key 0x0b x 20, "prefix", "Hi There", 512 bits.
    uint8_t key[20], out[64];

    std::memset(key, 0x0B, sizeof(key));
    ASSERT_EQ(wifi_prf(key, sizeof(key), "prefix", reinterpret_cast<const uint8_t *>("Hi There"), 8, out, sizeof(out)),
              0);
    EXPECT_EQ(hex(out, sizeof(out)),
              "bcd4c650b30b9684951829e0d75f9d54b862175ed9f00606e17d8da35402ffee75df78c3d31e0f889f"
              "012120c0862beb67753e7439ae242edb8373698356cf5a");
}

TEST(WifiPtk, Derivation)
{
    // PRF-384 of the PMK of "ThisIsAPassword", the addresses and nonces in their order, whatever order given.
    uint8_t pmk[WIFI_PMK_LENGTH], aa[6], spa[6], anonce[32], snonce[32];

    ASSERT_TRUE(wifi_pmk("ThisIsAPassword", 15, reinterpret_cast<const uint8_t *>("ThisIsASSID"), 11, pmk));

    for(int i = 0; i < 6; i++)
    {
        aa[i]  = uint8_t(0xA0 + i);
        spa[i] = uint8_t(0xB0 + i);
    }

    for(int i = 0; i < 32; i++)
    {
        anonce[i] = uint8_t(0xE0 + i);
        snonce[i] = uint8_t(0xC0 + i);
    }

    wifi_ptk ptk, swapped;

    ASSERT_TRUE(wifi_derive_ptk(pmk, aa, spa, anonce, snonce, &ptk));
    EXPECT_EQ(hex(ptk.kck, 16), "e677aae82af1fb9a25e93e22ad77022e");
    EXPECT_EQ(hex(ptk.kek, 16), "d90489e672adcc6ae148d0afafb92b69");
    EXPECT_EQ(hex(ptk.tk, 16), "36606222ae74d4d2d1db3ac91f6c2809");

    ASSERT_TRUE(wifi_derive_ptk(pmk, spa, aa, snonce, anonce, &swapped));
    EXPECT_EQ(std::memcmp(&ptk, &swapped, sizeof(ptk)), 0);
}

TEST(WifiEapol, BuildsWithItsMic)
{
    uint8_t kck[16], nonce[32], rsn[WIFI_RSN_PSK_CCMP], frame[200];

    for(int i = 0; i < 16; i++) kck[i] = uint8_t(i);
    for(int i = 0; i < 32; i++) nonce[i] = uint8_t(0x20 + i);

    wifi_rsn_psk_ccmp(rsn);

    size_t length = wifi_eapol_key_build(frame, sizeof(frame), 1,
                                         WIFI_KEY_INFO_VERSION_2 | WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_MIC, 1, nonce,
                                         rsn, sizeof(rsn), kck);

    ASSERT_EQ(length, 121u);
    EXPECT_EQ(hex(frame, 9), "0103007502010a0000");
    EXPECT_EQ(hex(frame + WIFI_EAPOL_MIC_AT, 16), "c39a08603f474dd93ad36adbbc843544");
    EXPECT_TRUE(wifi_eapol_key_mic_ok(kck, frame, length));

    wifi_eapol_key key;

    ASSERT_TRUE(wifi_eapol_key_parse(frame, length, &key));
    EXPECT_EQ(key.version, 1);
    EXPECT_EQ(key.info, 0x010A);
    EXPECT_EQ(key.replay, 1u);
    EXPECT_EQ(std::memcmp(key.nonce, nonce, 32), 0);
    ASSERT_EQ(key.data_length, sizeof(rsn));
    EXPECT_EQ(std::memcmp(key.data, rsn, sizeof(rsn)), 0);

    // One bit changed, and the MIC is wrong; the frame is as it was after the check.
    frame[40] ^= 1;
    EXPECT_FALSE(wifi_eapol_key_mic_ok(kck, frame, length));
    EXPECT_EQ(hex(frame + WIFI_EAPOL_MIC_AT, 16), "c39a08603f474dd93ad36adbbc843544");
}

TEST(WifiEapol, RefusesWhatIsNotAKeyFrame)
{
    uint8_t        frame[120] = {1, 0, 0, 0};
    wifi_eapol_key key;

    EXPECT_FALSE(wifi_eapol_key_parse(frame, sizeof(frame), &key));  // EAP, not EAPOL-Key.

    frame[1] = 3;
    frame[3] = 95;
    frame[4] = 254;  // WPA's descriptor, not RSN's.
    EXPECT_FALSE(wifi_eapol_key_parse(frame, sizeof(frame), &key));

    frame[4]  = 2;
    frame[98] = 30;  // More key data than the frame has.
    EXPECT_FALSE(wifi_eapol_key_parse(frame, sizeof(frame), &key));
}

TEST(WifiKeyWrap, Rfc3394Vector)
{
    // RFC 3394 4.1: 128 bits of key data with a 128-bit KEK.
    auto    kek = bytes("000102030405060708090A0B0C0D0E0F");
    auto    in  = bytes("1FA68B0A8112B447AEF34BD8FB5A7B829D3E862371D2CFE5");
    uint8_t out[16];

    ASSERT_EQ(wifi_aes_unwrap(kek.data(), in.data(), in.size(), out), 0);
    EXPECT_EQ(hex(out, 16), "00112233445566778899aabbccddeeff");

    in[5] ^= 1;
    EXPECT_NE(wifi_aes_unwrap(kek.data(), in.data(), in.size(), out), 0);
}

TEST(WifiKeyData, RsnElementAndGtk)
{
    std::vector<uint8_t> data = {48, 2, 1, 0};

    data.insert(data.end(), {0xDD, 22, 0x00, 0x0F, 0xAC, 1, 0x02, 0x00});
    for(int i = 0; i < 16; i++) data.push_back(uint8_t(0x50 + i));
    data.insert(data.end(), {0xDD, 0, 0, 0});

    wifi_key_data out;

    ASSERT_TRUE(wifi_key_data_parse(data.data(), data.size(), &out));
    ASSERT_NE(out.rsn, nullptr);
    EXPECT_EQ(out.rsn_length, 4u);
    EXPECT_EQ(out.gtk_length, 16);
    EXPECT_EQ(out.gtk_index, 2);
    EXPECT_EQ(out.gtk[0], 0x50);
    EXPECT_EQ(out.gtk[15], 0x5F);

    data[1] = 200;  // Past the end.
    EXPECT_FALSE(wifi_key_data_parse(data.data(), data.size(), &out));
}

}  // namespace