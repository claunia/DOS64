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
 * @file band_tests.cpp
 * @brief Tests of the 802.11 layer's bands (D305): channels and their frequencies in each band, 6 GHz's preferred
 * scanning channels and channel layout, the regulatory country from DOS's country codes, and its channels.
 */

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "wifi_frames.h"

namespace
{

TEST(WifiBand, ChannelsAndFrequencies)
{
    EXPECT_EQ(wifi_mhz(WIFI_BAND_2GHZ, 1), 2412u);
    EXPECT_EQ(wifi_mhz(WIFI_BAND_2GHZ, 13), 2472u);
    EXPECT_EQ(wifi_mhz(WIFI_BAND_2GHZ, 14), 2484u);
    EXPECT_EQ(wifi_mhz(WIFI_BAND_2GHZ, 15), 0u);
    EXPECT_EQ(wifi_mhz(WIFI_BAND_5GHZ, 36), 5180u);
    EXPECT_EQ(wifi_mhz(WIFI_BAND_5GHZ, 177), 5885u);

    // 6 GHz: channel n at 5950 + 5n MHz, of every fourth number from 1, and channel 2 at 5935 MHz.
    EXPECT_EQ(wifi_mhz(WIFI_BAND_6GHZ, 1), 5955u);
    EXPECT_EQ(wifi_mhz(WIFI_BAND_6GHZ, 2), 5935u);
    EXPECT_EQ(wifi_mhz(WIFI_BAND_6GHZ, 5), 5975u);
    EXPECT_EQ(wifi_mhz(WIFI_BAND_6GHZ, 37), 6135u);
    EXPECT_EQ(wifi_mhz(WIFI_BAND_6GHZ, 233), 7115u);
    EXPECT_EQ(wifi_mhz(WIFI_BAND_6GHZ, 3), 0u);
    EXPECT_EQ(wifi_mhz(WIFI_BAND_6GHZ, 237), 0u);

    // The same numbers, told apart by their frequencies.
    EXPECT_EQ(wifi_band(2437), unsigned(WIFI_BAND_2GHZ));
    EXPECT_EQ(wifi_band(5885), unsigned(WIFI_BAND_5GHZ));
    EXPECT_EQ(wifi_band(5935), unsigned(WIFI_BAND_6GHZ));
    EXPECT_EQ(wifi_band(7115), unsigned(WIFI_BAND_6GHZ));
    EXPECT_EQ(wifi_band(900), unsigned(WIFI_BAND_NONE));
    EXPECT_EQ(wifi_channel_of(2484), 14u);
    EXPECT_EQ(wifi_channel_of(2437), 6u);
    EXPECT_EQ(wifi_channel_of(5180), 36u);
    EXPECT_EQ(wifi_channel_of(5935), 2u);
    EXPECT_EQ(wifi_channel_of(5955), 1u);
    EXPECT_EQ(wifi_channel_of(6135), 37u);
    EXPECT_EQ(std::string(wifi_band_name(5955)), "6 GHz");
    EXPECT_EQ(std::string(wifi_band_name(5180)), "5 GHz");
    EXPECT_EQ(std::string(wifi_band_name(2412)), "2.4 GHz");

    // Every channel's frequency gives it back.
    for(unsigned band = WIFI_BAND_2GHZ; band <= WIFI_BAND_6GHZ; band++)
        for(unsigned n = 1; n <= 233; n++)
            if(unsigned mhz = wifi_mhz(band, n); mhz)
            {
                EXPECT_EQ(wifi_band(mhz), band) << n;
                EXPECT_EQ(wifi_channel_of(mhz), n) << n;
            }
}

TEST(WifiBand, PreferredScanningChannels)
{
    std::vector<unsigned> psc;

    for(unsigned n = 1; n <= 233; n += 4)
        if(wifi_psc(wifi_mhz(WIFI_BAND_6GHZ, n))) psc.push_back(n);

    EXPECT_EQ(psc, (std::vector<unsigned>{5, 21, 37, 53, 69, 85, 101, 117, 133, 149, 165, 181, 197, 213, 229}));
    EXPECT_FALSE(wifi_psc(5935));
    EXPECT_FALSE(wifi_psc(wifi_mhz(WIFI_BAND_5GHZ, 149)));
    EXPECT_FALSE(wifi_psc(wifi_mhz(WIFI_BAND_2GHZ, 5)));

    // At 6 GHz every channel but those is scanned passively; elsewhere the device's flag tells.
    wifi_channel psc5 = {5975, 5, 0}, ch9 = {5995, 9, 0}, ch6 = {2437, 6, 0}, ch12 = {2467, 12, WIFI_CHANNEL_PASSIVE};
    wifi_channel psc_passive = {5975, 5, WIFI_CHANNEL_PASSIVE};

    EXPECT_FALSE(wifi_scan_passive(&psc5));
    EXPECT_TRUE(wifi_scan_passive(&ch9));
    EXPECT_FALSE(wifi_scan_passive(&ch6));
    EXPECT_TRUE(wifi_scan_passive(&ch12));
    EXPECT_TRUE(wifi_scan_passive(&psc_passive));
}

TEST(WifiBand, SixGhzChannelLayout)
{
    EXPECT_EQ(wifi_6ghz_center(33, 20), 33u);
    EXPECT_EQ(wifi_6ghz_center(33, 40), 35u);
    EXPECT_EQ(wifi_6ghz_center(37, 40), 35u);
    EXPECT_EQ(wifi_6ghz_center(33, 80), 39u);
    EXPECT_EQ(wifi_6ghz_center(45, 80), 39u);
    EXPECT_EQ(wifi_6ghz_center(33, 160), 47u);
    EXPECT_EQ(wifi_6ghz_center(61, 160), 47u);
    EXPECT_EQ(wifi_6ghz_center(1, 160), 15u);
    EXPECT_EQ(wifi_6ghz_center(229, 80), 231u);
    EXPECT_EQ(wifi_class_band(131), unsigned(WIFI_BAND_6GHZ));
    EXPECT_EQ(wifi_class_band(134), unsigned(WIFI_BAND_6GHZ));
    EXPECT_EQ(wifi_class_band(81), unsigned(WIFI_BAND_2GHZ));
    EXPECT_EQ(wifi_class_band(115), unsigned(WIFI_BAND_5GHZ));
    EXPECT_EQ(wifi_class_band(180), unsigned(WIFI_BAND_NONE));
}

std::string country(uint16_t code)
{
    char alpha2[2];

    wifi_country(code, alpha2);
    return std::string(alpha2, 2);
}

TEST(WifiBand, CountryFromDosCodes)
{
    EXPECT_EQ(country(34), "ES");
    EXPECT_EQ(country(1), "US");
    EXPECT_EQ(country(2), "CA");
    EXPECT_EQ(country(44), "GB");
    EXPECT_EQ(country(49), "DE");
    EXPECT_EQ(country(351), "PT");
    EXPECT_EQ(country(420), "CZ");
    EXPECT_EQ(country(81), "JP");

    // Codes of no one country, and unknown ones: the world's.
    EXPECT_EQ(country(3), "00");
    EXPECT_EQ(country(61), "00");
    EXPECT_EQ(country(785), "00");
    EXPECT_EQ(country(999), "00");
    EXPECT_EQ(country(0), "00");

    EXPECT_EQ(std::string(wifi_regulatory_name("ES")), "ETSI's (Europe)");
    EXPECT_EQ(std::string(wifi_regulatory_name("GB")), "ETSI's (Europe)");
    EXPECT_EQ(std::string(wifi_regulatory_name("US")), "the FCC's (United States)");
    EXPECT_EQ(std::string(wifi_regulatory_name("JP")), "the world's");
    EXPECT_EQ(std::string(wifi_regulatory_name("00")), "the world's");
}

/** Channels of every band: 2.4 GHz's 1 to 14, some of 5 GHz's, 6 GHz's 2, 1, 93, 97 and 233. */
std::vector<wifi_channel> every_band()
{
    std::vector<wifi_channel> c;

    for(uint8_t n = 1; n <= 14; n++) c.push_back({uint16_t(wifi_mhz(WIFI_BAND_2GHZ, n)), n, 0});

    for(uint8_t n : {36, 48, 52, 100, 144, 149, 165})
        c.push_back({uint16_t(wifi_mhz(WIFI_BAND_5GHZ, n)), n, uint8_t(n == 36 ? WIFI_CHANNEL_PASSIVE : 0)});

    for(uint8_t n : {2, 1, 93, 97, 233}) c.push_back({uint16_t(wifi_mhz(WIFI_BAND_6GHZ, n)), n, 0});

    return c;
}

/** What a country leaves of every_band(): each channel's band letter, number, and "p" when passive. */
std::string allowed(const char *alpha2)
{
    auto         in = every_band();
    wifi_channel out[64];
    unsigned     n = wifi_regulatory_apply(alpha2, in.data(), unsigned(in.size()), out);
    std::string  s;

    for(unsigned i = 0; i < n; i++)
        s += std::string(i ? " " : "") + "abc"[wifi_band(out[i].mhz)] + std::to_string(out[i].number) +
             (out[i].flags & WIFI_CHANNEL_PASSIVE ? "p" : "");

    return s;
}

TEST(WifiBand, RegulatoryChannels)
{
    // Spain, ETSI's: 2.4 GHz to 13; 5 GHz's radar channels passive, 144 not allowed, 5.8 GHz only heard; 6 GHz from
    // 5945 to 6425 MHz alone. Channel 36 stays passive, as the device marks it.
    EXPECT_EQ(allowed("ES"), "a1 a2 a3 a4 a5 a6 a7 a8 a9 a10 a11 a12 a13 b36p b48 b52p b100p b149p b165p c1 c93");

    // The United States, the FCC's: 12 and 13 heard, 14 not allowed; 5 GHz's U-NII-3 active, 165 too; 6 GHz whole.
    EXPECT_EQ(allowed("US"),
              "a1 a2 a3 a4 a5 a6 a7 a8 a9 a10 a11 a12p a13p b36p b48 b52p b100p b144p b149 b165 c2 c1 c93 c97 c233");

    // The world's: 1 to 11 active, every other channel heard only.
    EXPECT_EQ(allowed("00"), "a1 a2 a3 a4 a5 a6 a7 a8 a9 a10 a11 a12p a13p a14p b36p b48p b52p b100p b144p b149p b165p "
                             "c2p c1p c93p c97p c233p");
    EXPECT_EQ(allowed("JP"), allowed("00"));
}

}  // namespace