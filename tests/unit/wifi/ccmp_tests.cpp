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
 * @brief Tests of the 802.11 layer's CCMP: IEEE 802.11's test vector, both ways, QoS frames, and wrong MICs.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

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

}  // namespace