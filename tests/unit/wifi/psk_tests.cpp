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
 * @file psk_tests.cpp
 * @brief Tests of WIFITEST's PSK of a passphrase (D355), which JOIN /PSK gives the 802.11 layer: SHA-1's and IEEE
 * 802.11's test vectors, and the layer's own PMK of the same passphrase.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include <net/wpa.h>

#include "psk.h"
#include "wifi_test.h"

namespace
{

TEST(WifitestPsk, Sha1OfFips180)
{
    uint8_t d[20];

    wifitest_sha1(reinterpret_cast<const uint8_t *>("abc"), 3, d);
    EXPECT_EQ(hex(d, 20), "a9993e364706816aba3e25717850c26c9cd0d89d");

    const char *two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";

    wifitest_sha1(reinterpret_cast<const uint8_t *>(two), std::strlen(two), d);
    EXPECT_EQ(hex(d, 20), "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
}

TEST(WifitestPsk, PskOfIeee80211sTestVector)
{
    // IEEE 802.11-2020 J.4.2: "password" on the network "IEEE".
    uint8_t psk[WIFITEST_PSK_LENGTH];
    char    text[2 * WIFITEST_PSK_LENGTH + 1];

    ASSERT_TRUE(wifitest_psk("password", 8, reinterpret_cast<const uint8_t *>("IEEE"), 4, psk));
    EXPECT_EQ(hex(psk, sizeof(psk)), "f42c6fc52df0ebef9ebb4b90b38a5f902e83fe1b135a70e23aed762e9710a12e");
    wifitest_psk_hex(psk, text);
    EXPECT_STREQ(text, "F42C6FC52DF0EBEF9EBB4B90B38A5F902E83FE1B135A70E23AED762E9710A12E");
}

TEST(WifitestPsk, TheLayerTakesItAsTheSamePmk)
{
    const char    *phrase = "ThisIsAPassword";
    const uint8_t *ssid   = reinterpret_cast<const uint8_t *>("ThisIsASSID");
    uint8_t        psk[WIFITEST_PSK_LENGTH], pmk[WIFI_PMK_LENGTH], from_hex[WIFI_PMK_LENGTH];
    char           text[2 * WIFITEST_PSK_LENGTH + 1];

    ASSERT_TRUE(wifitest_psk(phrase, std::strlen(phrase), ssid, 11, psk));
    ASSERT_TRUE(wifi_pmk(phrase, std::strlen(phrase), ssid, 11, pmk));
    EXPECT_EQ(hex(psk, sizeof(psk)), hex(pmk, sizeof(pmk)));

    wifitest_psk_hex(psk, text);
    ASSERT_TRUE(wifi_pmk(text, 64, ssid, 11, from_hex));
    EXPECT_EQ(hex(from_hex, sizeof(from_hex)), hex(pmk, sizeof(pmk)));
}

TEST(WifitestPsk, PassphrasesPskDoesNotTake)
{
    uint8_t psk[WIFITEST_PSK_LENGTH];
    auto    ssid = reinterpret_cast<const uint8_t *>("IEEE");

    EXPECT_FALSE(wifitest_psk("short", 5, ssid, 4, psk));
    EXPECT_FALSE(wifitest_psk(std::string(64, 'a').c_str(), 64, ssid, 4, psk));
    EXPECT_FALSE(wifitest_psk("password", 8, ssid, 0, psk));
}

}  // namespace