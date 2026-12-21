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
 * @file pmf_tests.cpp
 * @brief Tests of the 802.11 layer's protected management frames and WPA3's frames: AES-CMAC against RFC 4493's
 * vectors, BIP-CMAC-128's MMIE on Annex J's broadcast deauthentication, CCMP of a management frame against mbedTLS's
 * CCM, the RSN elements the station sends byte for byte, the RSN element's group management cipher, and the SAE and
 * SA Query frames.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include <mbedtls/ccm.h>
#include <mbedtls/cmac.h>

#include "wifi_frames.h"
#include "wifi_test.h"

namespace
{

using bytes_t = std::vector<uint8_t>;

const uint8_t station[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};

TEST(WifiPmf, AesCmacRfc4493)
{
    auto key = bytes("2b7e151628aed2a6abf7158809cf4f3c");
    auto msg = bytes("6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e5130c81c46a35ce411e5fbc1191a0a52e"
                     "ff69f2445df4f9b17ad2b417be66c3710");
    uint8_t mac[16];

    ASSERT_EQ(wifi_aes_cmac(key.data(), msg.data(), 0, mac), 0);
    EXPECT_EQ(hex(mac, 16), "bb1d6929e95937287fa37d129b756746");
    ASSERT_EQ(wifi_aes_cmac(key.data(), msg.data(), 16, mac), 0);
    EXPECT_EQ(hex(mac, 16), "070a16b46b4d4144f79bdd9dd04a287c");
    ASSERT_EQ(wifi_aes_cmac(key.data(), msg.data(), 40, mac), 0);
    EXPECT_EQ(hex(mac, 16), "dfa66747de9ae63030ca32611497c827");
    ASSERT_EQ(wifi_aes_cmac(key.data(), msg.data(), 64, mac), 0);
    EXPECT_EQ(hex(mac, 16), "51f0bebf7e3b9d92fc49741779363cfe");
}

TEST(WifiPmf, BipBroadcastDeauthentication)
{
    // IEEE 802.11-2012 M.9.1 (2020's J.9.1): BIP with a broadcast deauthentication, IGTK 4, IPN 4.
    auto    igtk  = bytes("4ea9543e09cf2b1eca66ffc58bdecbcf");
    auto    plain = bytes("c0000000ffffffffffff020000000000020000000000090002"
                          "00");
    uint8_t frame[64];

    std::memcpy(frame, plain.data(), plain.size());

    size_t n = wifi_bip_protect(igtk.data(), 4, 4, frame, plain.size());

    ASSERT_EQ(n, plain.size() + WIFI_MMIE);
    EXPECT_EQ(hex(frame + plain.size(), 10), "4c10040004000000"
                                             "0000");

    // The MIC: AES-128-CMAC over FC (masked), the three addresses and the body with the MIC as zeros, its first 8
    // bytes, reckoned here with mbedTLS.
    std::vector<uint8_t> aad = {frame[0], uint8_t(frame[1] & ~0x38)};

    aad.insert(aad.end(), frame + 4, frame + 22);
    aad.insert(aad.end(), frame + 24, frame + n - 8);
    aad.insert(aad.end(), 8, 0);

    uint8_t mic[16];

    ASSERT_EQ(mbedtls_cipher_cmac(mbedtls_cipher_info_from_type(MBEDTLS_CIPHER_AES_128_ECB), igtk.data(), 128,
                                  aad.data(), aad.size(), mic),
              0);
    EXPECT_EQ(hex(frame + n - 8, 8), hex(mic, 8));

    unsigned id;
    uint64_t ipn;

    ASSERT_TRUE(wifi_bip_read(frame, n, &id, &ipn));
    EXPECT_EQ(id, 4u);
    EXPECT_EQ(ipn, 4u);
    EXPECT_TRUE(wifi_bip_verify(igtk.data(), frame, n));

    // A retry, as the air retransmits it, has the same MIC; a changed reason does not.
    frame[1] |= 0x08;
    EXPECT_TRUE(wifi_bip_verify(igtk.data(), frame, n));
    frame[24] ^= 1;
    EXPECT_FALSE(wifi_bip_verify(igtk.data(), frame, n));
    EXPECT_FALSE(wifi_bip_read(frame, 26, &id, &ipn));
}

TEST(WifiPmf, CcmpOfAManagementFrame)
{
    // A deauthentication protected with CCMP: the nonce's Management flag set, its subtype in the AAD.
    uint8_t tk[16], frame[64];

    for(int i = 0; i < 16; i++) tk[i] = uint8_t(0x10 + i);

    bytes_t plain = {0xC0, 0x00, 0x3A, 0x01};

    plain.insert(plain.end(), home, home + 6);
    plain.insert(plain.end(), station, station + 6);
    plain.insert(plain.end(), home, home + 6);
    plain.insert(plain.end(), {0x30, 0x00, 0x03, 0x00});
    std::memcpy(frame, plain.data(), 24);
    std::memcpy(frame + 32, plain.data() + 24, 2);

    size_t n = wifi_ccmp_encrypt(tk, 7, 0, frame, 24, 2);

    ASSERT_EQ(n, 24u + 8 + 2 + 8);
    EXPECT_EQ(frame[1], 0x40);

    // The same with mbedTLS's CCM: AAD of FC with Protected, A1 to A3, the sequence number masked.
    uint8_t aad[22] = {0xC0, 0x40}, nonce[13] = {0x10}, out[2], tag[8];

    std::memcpy(aad + 2, frame + 4, 18);
    aad[20] = 0;
    aad[21] = 0;
    std::memcpy(nonce + 1, station, 6);
    nonce[12] = 7;

    mbedtls_ccm_context ccm;

    mbedtls_ccm_init(&ccm);
    ASSERT_EQ(mbedtls_ccm_setkey(&ccm, MBEDTLS_CIPHER_ID_AES, tk, 128), 0);
    ASSERT_EQ(mbedtls_ccm_encrypt_and_tag(&ccm, 2, nonce, 13, aad, 22, plain.data() + 24, out, tag, 8), 0);
    mbedtls_ccm_free(&ccm);
    EXPECT_EQ(hex(frame + 32, 2), hex(out, 2));
    EXPECT_EQ(hex(frame + 34, 8), hex(tag, 8));

    size_t body = 0;

    ASSERT_TRUE(wifi_ccmp_decrypt(tk, frame, n, 24, &body));
    EXPECT_EQ(hex(frame + 32, body), "0300");
}

TEST(WifiPmf, StationRsnElements)
{
    uint8_t e[WIFI_RSN_STA_MAX];

    // WPA2-Personal without and with management frame protection.
    ASSERT_EQ(wifi_rsn_build(e, WIFI_AKM_PSK, 0, false), 22u);
    EXPECT_EQ(hex(e, 22), "30140100000fac040100000fac040100000fac020000");
    ASSERT_EQ(wifi_rsn_build(e, WIFI_AKM_PSK, WIFI_RSN_CAPABILITY_MFPC, false), 22u);
    EXPECT_EQ(hex(e, 22), "30140100000fac040100000fac040100000fac028000");

    // PSK-SHA256 with protection required.
    ASSERT_EQ(wifi_rsn_build(e, WIFI_AKM_PSK_SHA256, WIFI_RSN_CAPABILITY_MFPC | WIFI_RSN_CAPABILITY_MFPR, false), 22u);
    EXPECT_EQ(hex(e, 22), "30140100000fac040100000fac040100000fac06c000");

    // SAE of a WPA2/WPA3 network, and of a WPA3 one, naming BIP-CMAC-128.
    ASSERT_EQ(wifi_rsn_build(e, WIFI_AKM_SAE, WIFI_RSN_CAPABILITY_MFPC, false), 22u);
    EXPECT_EQ(hex(e, 22), "30140100000fac040100000fac040100000fac088000");
    ASSERT_EQ(wifi_rsn_build(e, WIFI_AKM_SAE, WIFI_RSN_CAPABILITY_MFPC | WIFI_RSN_CAPABILITY_MFPR, true), 28u);
    EXPECT_EQ(hex(e, 28), "301a0100000fac040100000fac040100000fac08c0000000000fac06");

    wifi_rsn rsn;

    ASSERT_TRUE(wifi_rsn_parse(e, 28, &rsn));
    EXPECT_EQ(rsn.akms, WIFI_AKM_SAE);
    EXPECT_EQ(rsn.capabilities, 0x00C0);
    EXPECT_TRUE(rsn.group_mgmt_named);
    EXPECT_EQ(rsn.group_mgmt, WIFI_CIPHER_BIP_CMAC);

    // A PMKID, then the group management cipher.
    auto with_pmkid = bytes("302a0100000fac040100000fac040100000fac08c0000100" + std::string(32, 'a') + "000fac06");

    ASSERT_TRUE(wifi_rsn_parse(with_pmkid.data(), with_pmkid.size(), &rsn));
    EXPECT_EQ(rsn.group_mgmt, WIFI_CIPHER_BIP_CMAC);

    // The test network's: no group management cipher named.
    auto transition = bytes("30180100000fac040100000fac040200000fac02000fac088c00");

    ASSERT_TRUE(wifi_rsn_parse(transition.data(), transition.size(), &rsn));
    EXPECT_EQ(rsn.akms, WIFI_AKM_PSK | WIFI_AKM_SAE);
    EXPECT_FALSE(rsn.group_mgmt_named);
}

TEST(WifiPmf, SaeAndSaQueryFrames)
{
    uint8_t scalar[32], element[64], frame[300];

    for(int i = 0; i < 32; i++) scalar[i] = uint8_t(i);
    for(int i = 0; i < 64; i++) element[i] = uint8_t(0x80 + i);

    // Hunting and pecking: algorithm 3, transaction 1, status 0, group 19, the token before the scalar.
    const uint8_t token[3] = {0xAA, 0xBB, 0xCC};
    size_t        n = wifi_sae_commit_frame(frame, sizeof(frame), station, home, 5, 0, token, 3, scalar, element);

    ASSERT_EQ(n, 24u + 8 + 3 + 96);
    EXPECT_EQ(hex(frame, 2), "b000");
    EXPECT_EQ(hex(frame + 24, 11), "030001000000"
                                   "1300aabbcc");
    EXPECT_EQ(hex(frame + 35, 32), hex(scalar, 32));

    // Hash-to-element: status 126, the token in its container after the element.
    n = wifi_sae_commit_frame(frame, sizeof(frame), station, home, 5, WIFI_STATUS_SAE_H2E, token, 3, scalar, element);
    ASSERT_EQ(n, 24u + 8 + 96 + 3 + 3);
    EXPECT_EQ(hex(frame + 24, 8), "030001007e001300");
    EXPECT_EQ(hex(frame + n - 6, 6), "ff045daabbcc");

    // The confirm.
    uint8_t confirm[32] = {0x55};

    n = wifi_sae_confirm_frame(frame, sizeof(frame), station, home, 6, 1, confirm);
    ASSERT_EQ(n, 64u);
    EXPECT_EQ(hex(frame + 24, 10), "03000200000001005500");

    // An SA Query response, and its parse.
    const uint8_t id[2] = {0x12, 0x34};

    n = wifi_sa_query(frame, sizeof(frame), station, home, 7, WIFI_SA_QUERY_RESPONSE, id);
    ASSERT_EQ(n, 28u);
    EXPECT_EQ(hex(frame, 1), "d0");
    EXPECT_EQ(hex(frame + 24, 4), "08011234");

    wifi_mgmt m;

    ASSERT_TRUE(wifi_parse_mgmt(frame, n, &m));
    EXPECT_EQ(m.subtype, WIFI_SUBTYPE_ACTION);
    ASSERT_EQ(m.body_length, 4u);
    EXPECT_EQ(m.body[0], WIFI_ACTION_SA_QUERY);
}

TEST(WifiPmf, KeyDataKdes)
{
    // An RSN element, an RSN Extension, the GTK, the IGTK and a PMKID KDE.
    auto          data = bytes("30140100000fac040100000fac040100000fac088000"
                               "f40120"
                               "dd16000fac010100"
                               "000102030405060708090a0b0c0d0e0f"
                               "dd1c000fac090400"
                               "070000000000"
                               "101112131415161718191a1b1c1d1e1f"
                               "dd14000fac04"
                               "202122232425262728292a2b2c2d2e2f"
                               "dd00");
    wifi_key_data k;

    ASSERT_TRUE(wifi_key_data_parse(data.data(), data.size(), &k));
    ASSERT_NE(k.rsn, nullptr);
    ASSERT_NE(k.rsnx, nullptr);
    EXPECT_EQ(k.rsnx_length, 3u);
    EXPECT_EQ(k.gtk_index, 1);
    ASSERT_TRUE(k.igtk_valid);
    EXPECT_EQ(k.igtk_index, 4);
    EXPECT_EQ(k.igtk_ipn, 7u);
    EXPECT_EQ(hex(k.igtk, 16), "101112131415161718191a1b1c1d1e1f");
    ASSERT_NE(k.pmkid, nullptr);
    EXPECT_EQ(hex(k.pmkid, 16), "202122232425262728292a2b2c2d2e2f");

    // An IGTK KDE too short for its fields.
    auto short_igtk = bytes("dd0a000fac09040007000000");

    EXPECT_FALSE(wifi_key_data_parse(short_igtk.data(), short_igtk.size(), &k));
}

TEST(WifiPmf, BeaconRsnExtension)
{
    auto f = beacon(home, 0x0411, ssid("HomeNet") + ds(6) + rsn({2, 8}) + bytes_t{244, 1, 0x20});

    wifi_beacon b;

    ASSERT_TRUE(wifi_parse_beacon(f.data(), f.size(), &b));
    ASSERT_NE(b.rsnx, nullptr);
    EXPECT_EQ(b.rsnx_length, 3);
    EXPECT_EQ(b.rsnx[2], WIFI_RSNX_H2E);

    wifi_bss_table table = {};

    ASSERT_EQ(wifi_bss_add(&table, &b, 2437, -40, 0), 0);
    EXPECT_EQ(table.entries[0].rsnx_length, 3);
}

}  // namespace