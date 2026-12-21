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
 * @file ccmp_tests.cpp
 * @brief Tests of the 802.11 layer's CCMP: IEEE 802.11's test vector, both ways, QoS frames against the AAD and nonce
 * of 12.5.3.3.3 and 12.5.3.3.4 reckoned here with mbedTLS's CCM, and wrong MICs.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include <mbedtls/ccm.h>

#include "wifi_test.h"

namespace
{

// IEEE 802.11-2020 J.6.4: CCMP's test MPDU, a data frame with Retry set, sequence 0x3380, PN 0xB5039776E70C, key 0.
const char *const tk_hex       = "c97c1f67ce371185514a8a19f2bdd52f";
const char *const header_hex   = "0848c32c0fd2e128a57c5030f1844408abaea5b8fcba8033";
const char *const plain_hex    = "f8ba1a55d02f85ae967bb62fb6cda8eb7e78a050";
const char *const expected_hex = "0848c32c0fd2e128a57c5030f1844408abaea5b8fcba80330ce7002076970"
                                 "3b5f3d0a2fe9a3dbf2342a643e43246e80c3c04d019"
                                 "7845ce0b16f97623";

TEST(WifiCcmp, IeeeVector)
{
    auto                 tk     = bytes(tk_hex);
    auto                 header = bytes(header_hex);
    auto                 plain  = bytes(plain_hex);
    std::vector<uint8_t> frame  = header;

    frame.resize(header.size() + WIFI_CCMP_HEADER);
    frame.insert(frame.end(), plain.begin(), plain.end());
    frame.resize(frame.size() + WIFI_CCMP_MIC);

    size_t length = wifi_ccmp_encrypt(tk.data(), 0xB5039776E70Cull, 0, frame.data(), header.size(), plain.size());

    ASSERT_EQ(length, frame.size());
    EXPECT_EQ(hex(frame.data(), length), expected_hex);

    size_t   plaintext = 0;
    uint64_t pn;
    unsigned index;

    ASSERT_TRUE(wifi_ccmp_read_header(frame.data() + header.size(), &pn, &index));
    EXPECT_EQ(pn, 0xB5039776E70Cull);
    EXPECT_EQ(index, 0u);
    ASSERT_TRUE(wifi_ccmp_decrypt(tk.data(), frame.data(), length, header.size(), &plaintext));
    ASSERT_EQ(plaintext, plain.size());
    EXPECT_EQ(std::memcmp(frame.data() + header.size() + WIFI_CCMP_HEADER, plain.data(), plain.size()), 0);
}

TEST(WifiCcmp, WrongMicOrKey)
{
    auto                 tk = bytes(tk_hex);
    std::vector<uint8_t> frame(bytes(expected_hex));
    size_t               plaintext;

    frame[40] ^= 0x01;
    EXPECT_FALSE(wifi_ccmp_decrypt(tk.data(), frame.data(), frame.size(), 24, &plaintext));

    frame = bytes(expected_hex);
    tk[0] ^= 1;
    EXPECT_FALSE(wifi_ccmp_decrypt(tk.data(), frame.data(), frame.size(), 24, &plaintext));
}

TEST(WifiCcmp, QosFramesRoundTrip)
{
    // A QoS data frame from an access point, TID 5, with Retry and More Data, which the AAD masks.
    auto                 tk     = bytes(tk_hex);
    std::vector<uint8_t> frame  = {0x88, 0x2A, 0, 0, 2, 0, 0, 0, 0, 1,    2,    0,    0,
                                   0,    0,    2, 2, 0, 0, 0, 0, 3, 0x40, 0x12, 0x05, 0x00};
    const char           text[] = "a QoS frame's payload";

    frame.resize(frame.size() + WIFI_CCMP_HEADER);
    frame.insert(frame.end(), text, text + sizeof(text));
    frame.resize(frame.size() + WIFI_CCMP_MIC);

    size_t length = wifi_ccmp_encrypt(tk.data(), 77, 1, frame.data(), 26, sizeof(text));

    ASSERT_EQ(length, frame.size());
    EXPECT_EQ(frame[1] & 0x40, 0x40);

    // Retry and More Data change on the way: they are not authenticated; the TID is.
    std::vector<uint8_t> retried = frame;
    size_t               plaintext;

    retried[1] &= ~0x28;
    ASSERT_TRUE(wifi_ccmp_decrypt(tk.data(), retried.data(), length, 26, &plaintext));
    EXPECT_EQ(std::memcmp(retried.data() + 34, text, sizeof(text)), 0);

    frame[24] = 0x06;
    EXPECT_FALSE(wifi_ccmp_decrypt(tk.data(), frame.data(), length, 26, &plaintext));
}

TEST(WifiCcmp, QosFrameOfTheStandardsAadAndNonce)
{
    // A QoS data frame to the access point, TID 6, with Retry, Power Management and More Data, its QoS Control with
    // EOSP and the A-MSDU Present bit, which a station without SPP A-MSDUs masks, and an HT Control field (Order).
    auto    tk     = bytes(tk_hex);
    auto    header = bytes("88b9000002112233445502000000000100112233445630d2"
                           "9600"
                           "01020304");
    auto    plain  = bytes("aaaa0300000008004500001c");
    uint8_t pn[6]  = {0x00, 0x00, 0x01, 0x02, 0x03, 0x04};

    std::vector<uint8_t> frame = header;

    frame.resize(header.size() + WIFI_CCMP_HEADER);
    frame.insert(frame.end(), plain.begin(), plain.end());
    frame.resize(frame.size() + WIFI_CCMP_MIC);

    size_t length = wifi_ccmp_encrypt(tk.data(), 0x01020304ull, 2, frame.data(), header.size(), plain.size());

    ASSERT_EQ(length, frame.size());

    // The AAD: FC with its subtype's bits 4 to 6, Retry, Power Management and More Data masked, Protected set and
    // Order masked for a QoS frame; A1, A2, A3; the sequence control's fragment number; QoS Control's TID alone. The
    // nonce: the TID as priority, A2, the PN from its high byte.
    auto    aad = bytes("884102112233445502000000000100112233445600000600");
    uint8_t nonce[13];

    nonce[0] = 6;
    std::memcpy(nonce + 1, header.data() + 10, 6);
    std::memcpy(nonce + 7, pn, 6);

    std::vector<uint8_t> cipher(plain.size());
    uint8_t              tag[8];
    mbedtls_ccm_context  ccm;

    mbedtls_ccm_init(&ccm);
    ASSERT_EQ(mbedtls_ccm_setkey(&ccm, MBEDTLS_CIPHER_ID_AES, tk.data(), 128), 0);
    ASSERT_EQ(mbedtls_ccm_encrypt_and_tag(&ccm, plain.size(), nonce, sizeof(nonce), aad.data(), aad.size(),
                                          plain.data(), cipher.data(), tag, sizeof(tag)),
              0);
    mbedtls_ccm_free(&ccm);

    EXPECT_EQ(hex(frame.data(), header.size()), hex(header.data(), header.size() - 4).replace(2, 2, "f9") + "01020304");
    EXPECT_EQ(hex(frame.data() + header.size(), 8), "040300a002010000");
    EXPECT_EQ(hex(frame.data() + header.size() + 8, plain.size()), hex(cipher.data(), cipher.size()));
    EXPECT_EQ(hex(frame.data() + length - 8, 8), hex(tag, 8));

    // EOSP and the A-MSDU bit are not authenticated: changed, the frame still decrypts; the TID is.
    size_t out;

    frame[24] &= 0x0F;
    ASSERT_TRUE(wifi_ccmp_decrypt(tk.data(), frame.data(), length, header.size(), &out));
    EXPECT_EQ(hex(frame.data() + header.size() + 8, out), hex(plain.data(), plain.size()));
}

}  // namespace