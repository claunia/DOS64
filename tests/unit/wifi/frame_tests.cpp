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
 * @file frame_tests.cpp
 * @brief Tests of the 802.11 layer's management frames: beacons and probe responses read, probe requests built.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "wifi_frames.h"
#include "wifi_test.h"

namespace
{

TEST(WifiBeacon, ReadsItsElements)
{
    auto f = beacon(home, 0x0411,
                    ssid("HomeNet") + std::vector<uint8_t>{1, 4, 0x82, 0x84, 0x8B, 0x96} +
                        std::vector<uint8_t>{50, 2, 0x0C, 0x6C} + ds(6) + rsn({2}) + std::vector<uint8_t>{45, 2, 0, 0});
    wifi_beacon b;

    ASSERT_TRUE(wifi_parse_beacon(f.data(), f.size(), &b));
    EXPECT_EQ(std::memcmp(b.bssid, home, 6), 0);
    EXPECT_EQ(std::string(reinterpret_cast<const char *>(b.ssid), b.ssid_length), "HomeNet");
    EXPECT_FALSE(b.hidden);
    EXPECT_EQ(b.channel, 6);
    EXPECT_EQ(b.interval, 100);
    EXPECT_EQ(b.capabilities, 0x0411);
    EXPECT_EQ(b.security, DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_PSK);
    EXPECT_TRUE(b.ht);
    EXPECT_FALSE(b.probe_response);
    ASSERT_EQ(b.rate_count, 6);
    EXPECT_EQ(b.rates[0], 0x82);
    EXPECT_EQ(b.rates[3], 0x96);
    EXPECT_EQ(b.rates[5], 0x6C);
}

TEST(WifiBeacon, ReadsItsHtAndWmmElements)
{
    auto f = beacon(home, 0x0411,
                    ssid("HomeNet") + std::vector<uint8_t>{1, 1, 0x82} + ds(6) + tim(3) +
                        std::vector<uint8_t>{42, 1, 0x06} + ht_capabilities() + ht_operation(6) + wmm_parameters());
    wifi_beacon b;

    ASSERT_TRUE(wifi_parse_beacon(f.data(), f.size(), &b));
    EXPECT_TRUE(b.ht);

    // The ERP element: protection asked for, long preambles alone.
    EXPECT_TRUE(b.erp_valid);
    EXPECT_EQ(b.erp, 0x06);
    ASSERT_NE(b.ht_cap, nullptr);
    EXPECT_EQ(hex(b.ht_cap, WIFI_HT_CAP), "ef1117ffff000000000000000000000100000000000000000000");
    ASSERT_NE(b.ht_op, nullptr);
    EXPECT_EQ(b.ht_op[0], 6);
    EXPECT_EQ(b.ht_op[1], 0x05);
    EXPECT_EQ(b.dtim_period, 3);
    EXPECT_TRUE(b.wmm);

    // By ACI, whatever the records' order.
    EXPECT_EQ(b.edca[0].aifsn, 3);
    EXPECT_EQ(b.edca[0].ecw_min, 4);
    EXPECT_EQ(b.edca[0].ecw_max, 6);
    EXPECT_EQ(b.edca[0].txop, 0);
    EXPECT_FALSE(b.edca[0].acm);
    EXPECT_EQ(b.edca[1].aifsn, 7);
    EXPECT_EQ(b.edca[1].ecw_max, 10);
    EXPECT_TRUE(b.edca[1].acm);
    EXPECT_EQ(b.edca[2].aifsn, 1);
    EXPECT_EQ(b.edca[2].ecw_min, 3);
    EXPECT_EQ(b.edca[2].ecw_max, 4);
    EXPECT_EQ(b.edca[2].txop, 94);
    EXPECT_EQ(b.edca[3].aifsn, 2);
    EXPECT_EQ(b.edca[3].ecw_min, 2);
    EXPECT_EQ(b.edca[3].ecw_max, 3);
    EXPECT_EQ(b.edca[3].txop, 47);

    // The table keeps them.
    bss_table table;

    ASSERT_EQ(wifi_bss_add(&table, &b, 2437, -50, 1), 0);
    const wifi_bss &n = table.entries[0];

    EXPECT_TRUE(n.ht);
    EXPECT_TRUE(n.ht_op_valid);
    EXPECT_TRUE(n.wmm);
    EXPECT_EQ(n.dtim_period, 3);
    EXPECT_TRUE(n.erp_valid);
    EXPECT_EQ(n.erp, 0x06);
    EXPECT_EQ(std::memcmp(n.ht_cap, b.ht_cap, WIFI_HT_CAP), 0);
    EXPECT_EQ(std::memcmp(n.ht_op, b.ht_op, WIFI_HT_OP), 0);
    EXPECT_EQ(n.edca[2].txop, 94);
}

TEST(WifiBeacon, WithoutHtOrWmm)
{
    // A WMM Information element alone gives the default parameters; a short HT element is not taken.
    auto        f = beacon(home, 0x0401,
                           ssid("a") + std::vector<uint8_t>{45, 2, 0, 0} +
                               std::vector<uint8_t>{221, 7, 0x00, 0x50, 0xF2, 0x02, 0x00, 0x01, 0x00});
    wifi_beacon b;

    ASSERT_TRUE(wifi_parse_beacon(f.data(), f.size(), &b));
    EXPECT_TRUE(b.ht);
    EXPECT_EQ(b.ht_cap, nullptr);
    EXPECT_EQ(b.ht_op, nullptr);
    EXPECT_TRUE(b.wmm);
    EXPECT_EQ(std::memcmp(b.edca, wifi_edca_default, sizeof(b.edca)), 0);
    EXPECT_EQ(b.dtim_period, 0);

    // A WMM element of another version, or WPA's, is no WMM.
    auto g = beacon(home, 0x0401, ssid("a") + std::vector<uint8_t>{221, 7, 0x00, 0x50, 0xF2, 0x02, 0x00, 0x02, 0x00});

    ASSERT_TRUE(wifi_parse_beacon(g.data(), g.size(), &b));
    EXPECT_FALSE(b.wmm);
    EXPECT_FALSE(b.ht);
}

TEST(WifiBeacon, Security)
{
    wifi_beacon b;

    auto open = beacon(home, 0x0401, ssid("a"));
    ASSERT_TRUE(wifi_parse_beacon(open.data(), open.size(), &b));
    EXPECT_EQ(b.security, 0);
    EXPECT_STREQ(wifi_security_name(b.security), "open");

    auto wep = beacon(home, 0x0411, ssid("a"));
    ASSERT_TRUE(wifi_parse_beacon(wep.data(), wep.size(), &b));
    EXPECT_EQ(b.security, DOS64_WIFI_SECURITY_WEP);
    EXPECT_STREQ(wifi_security_name(b.security), "WEP");

    // WPA's element: version 1, TKIP, one pairwise cipher, PSK.
    std::vector<uint8_t> wpa_element = {221, 22, 0x00, 0x50, 0xF2, 0x01, 1, 0, 0x00, 0x50, 0xF2, 2,
                                        1,   0,  0x00, 0x50, 0xF2, 2,    1, 0, 0x00, 0x50, 0xF2, 2};
    auto                 wpa         = beacon(home, 0x0411, ssid("a") + wpa_element);
    ASSERT_TRUE(wifi_parse_beacon(wpa.data(), wpa.size(), &b));
    EXPECT_EQ(b.security, DOS64_WIFI_SECURITY_WPA | DOS64_WIFI_SECURITY_PSK);
    EXPECT_STREQ(wifi_security_name(b.security), "WPA");

    auto wpa3 = beacon(home, 0x0411, ssid("a") + rsn({8}));
    ASSERT_TRUE(wifi_parse_beacon(wpa3.data(), wpa3.size(), &b));
    EXPECT_EQ(b.security, DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_SAE);
    EXPECT_STREQ(wifi_security_name(b.security), "WPA3");

    auto transition = beacon(home, 0x0411, ssid("a") + rsn({2, 8}));
    ASSERT_TRUE(wifi_parse_beacon(transition.data(), transition.size(), &b));
    EXPECT_EQ(b.security, DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_PSK | DOS64_WIFI_SECURITY_SAE);
    EXPECT_STREQ(wifi_security_name(b.security), "WPA2/WPA3");

    auto enterprise = beacon(home, 0x0411, ssid("a") + rsn({1, 5}));
    ASSERT_TRUE(wifi_parse_beacon(enterprise.data(), enterprise.size(), &b));
    EXPECT_EQ(b.security, DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_ENTERPRISE);
    EXPECT_STREQ(wifi_security_name(b.security), "WPA2-Enterprise");

    // Both elements: WPA and WPA2 mixed.
    auto mixed = beacon(home, 0x0411, ssid("a") + rsn({2}) + wpa_element);
    ASSERT_TRUE(wifi_parse_beacon(mixed.data(), mixed.size(), &b));
    EXPECT_EQ(b.security, DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_WPA | DOS64_WIFI_SECURITY_PSK);
    EXPECT_STREQ(wifi_security_name(b.security), "WPA2");

    // An RSN element without its key managements: 802.1X, the default.
    auto bare = beacon(home, 0x0411, ssid("a") + std::vector<uint8_t>{48, 6, 1, 0, 0x00, 0x0F, 0xAC, 4});
    ASSERT_TRUE(wifi_parse_beacon(bare.data(), bare.size(), &b));
    EXPECT_EQ(b.security, DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_ENTERPRISE);
}

TEST(WifiBeacon, ChannelFromHtOperation)
{
    wifi_beacon b;
    auto        f = beacon(home, 0x0401, ssid("a") + std::vector<uint8_t>{61, 22, 11, 0});

    f.resize(f.size() + 20, 0);
    ASSERT_TRUE(wifi_parse_beacon(f.data(), f.size(), &b));
    EXPECT_EQ(b.channel, 11);
}

TEST(WifiBeacon, HiddenNames)
{
    wifi_beacon b;

    auto empty = beacon(home, 0x0401, ssid("") + ds(1));
    ASSERT_TRUE(wifi_parse_beacon(empty.data(), empty.size(), &b));
    EXPECT_TRUE(b.hidden);

    auto zeros = beacon(home, 0x0401, ssid(std::string(7, '\0')) + ds(1));
    ASSERT_TRUE(wifi_parse_beacon(zeros.data(), zeros.size(), &b));
    EXPECT_TRUE(b.hidden);
    EXPECT_EQ(b.ssid_length, 7);

    auto none = beacon(home, 0x0401, ds(1));
    ASSERT_TRUE(wifi_parse_beacon(none.data(), none.size(), &b));
    EXPECT_TRUE(b.hidden);
}

TEST(WifiBeacon, OtherFramesAndMalformedOnes)
{
    wifi_beacon b;
    auto        f = beacon(home, 0x0401, ssid("HomeNet") + ds(1));

    // A data frame, and a probe request.
    auto data = f;
    data[0]   = 0x08;
    EXPECT_FALSE(wifi_parse_beacon(data.data(), data.size(), &b));

    auto request = f;
    request[0]   = 0x40;
    EXPECT_FALSE(wifi_parse_beacon(request.data(), request.size(), &b));

    // Too short for its fixed fields.
    EXPECT_FALSE(wifi_parse_beacon(f.data(), 30, &b));

    // An element running past the frame: what came before it is kept.
    auto cut = beacon(home, 0x0401, ds(9) + std::vector<uint8_t>{0, 40, 'x'});
    ASSERT_TRUE(wifi_parse_beacon(cut.data(), cut.size(), &b));
    EXPECT_EQ(b.channel, 9);
    EXPECT_EQ(b.ssid, nullptr);

    // An HT station's management frame, with its HT Control field after the header.
    auto htc = f;
    htc[1]   = 0x80;
    htc.insert(htc.begin() + 24, 4, 0x00);
    ASSERT_TRUE(wifi_parse_beacon(htc.data(), htc.size(), &b));
    EXPECT_EQ(std::string(reinterpret_cast<const char *>(b.ssid), b.ssid_length), "HomeNet");
}

TEST(WifiProbeRequest, ByteForByte)
{
    const uint8_t mac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
    uint8_t       frame[128];
    size_t        length = wifi_probe_request(frame, sizeof(frame), mac, 0x123, nullptr, 0, wifi_rates_bg,
                                              sizeof(wifi_rates_bg), 6, nullptr, 0);

    const std::vector<uint8_t> expected = {
        0x40, 0x00, 0x00, 0x00,                                      // A probe request, no duration.
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,                          // To everyone.
        0x02, 0x00, 0x00, 0x00, 0x00, 0x01,                          // From the device.
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,                          // Of any network.
        0x30, 0x12,                                                  // Sequence 0x123, fragment 0.
        0x00, 0x00,                                                  // The wildcard SSID.
        0x01, 0x08, 0x02, 0x04, 0x0B, 0x16, 0x0C, 0x12, 0x18, 0x24,  // Supported Rates.
        0x32, 0x04, 0x30, 0x48, 0x60, 0x6C,                          // Extended Supported Rates.
        0x03, 0x01, 0x06,                                            // DS Parameter Set: channel 6.
    };

    ASSERT_EQ(length, expected.size());
    EXPECT_EQ(std::vector<uint8_t>(frame, frame + length), expected);
}

TEST(WifiProbeRequest, DirectedFewRatesNoChannel)
{
    const uint8_t mac[6]   = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
    const uint8_t rates[4] = {2, 4, 11, 22};
    const char    name[]   = "Secret";
    uint8_t       frame[128];
    size_t length = wifi_probe_request(frame, sizeof(frame), mac, 0, reinterpret_cast<const uint8_t *>(name), 6, rates,
                                       4, 0, nullptr, 0);

    ASSERT_EQ(length, 24u + 2 + 6 + 2 + 4);
    EXPECT_EQ(frame[24], 0);
    EXPECT_EQ(frame[25], 6);
    EXPECT_EQ(std::memcmp(frame + 26, name, 6), 0);
    EXPECT_EQ(frame[32], 1);
    EXPECT_EQ(frame[33], 4);
    EXPECT_EQ(frame[37], 22);

    // Too small a buffer, and too long a name.
    EXPECT_EQ(wifi_probe_request(frame, 30, mac, 0, nullptr, 0, rates, 4, 0, nullptr, 0), 0u);
    EXPECT_EQ(wifi_probe_request(frame, sizeof(frame), mac, 0, frame, 33, rates, 4, 0, nullptr, 0), 0u);
}

TEST(WifiBandRates, NoCckAt5And6Ghz)
{
    uint8_t out[WIFI_RATES_MAX];

    // 2.4 GHz: the device's list as it is.
    ASSERT_EQ(wifi_band_rates(2412, wifi_rates_bg, sizeof(wifi_rates_bg), out), 12u);
    EXPECT_EQ(std::memcmp(out, wifi_rates_bg, 12), 0);
    ASSERT_EQ(wifi_band_rates(2484, wifi_rates_bg, sizeof(wifi_rates_bg), out), 12u);

    // 5 and 6 GHz: OFDM's eight, from 6 Mbit/s.
    const uint8_t ofdm[] = {12, 18, 24, 36, 48, 72, 96, 108};

    for(unsigned mhz : {5180u, 5220u, 5825u, 5955u, 7115u})
    {
        ASSERT_EQ(wifi_band_rates(mhz, wifi_rates_bg, sizeof(wifi_rates_bg), out), 8u) << mhz;
        EXPECT_EQ(std::memcmp(out, ofdm, 8), 0) << mhz;
    }

    // A device's own list, with basic bits: those of the band, as it gave them.
    const uint8_t some[] = {0x82, 0x84, 0x8B, 0x96, 0x8C, 0x18, 0x30};

    ASSERT_EQ(wifi_band_rates(5500, some, sizeof(some), out), 3u);
    EXPECT_EQ(out[0], 0x8C);
    EXPECT_EQ(out[1], 0x18);
    EXPECT_EQ(out[2], 0x30);

    // A list of CCK alone leaves none there: OFDM's eight, which a device with channels there has.
    ASSERT_EQ(wifi_band_rates(5180, some, 4, out), 8u);
    EXPECT_EQ(std::memcmp(out, ofdm, 8), 0);
    ASSERT_EQ(wifi_band_rates(2437, some, 4, out), 4u);
}

TEST(WifiProbeRequest, At5GhzByteForByte)
{
    const uint8_t mac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
    uint8_t       frame[128], rates[WIFI_RATES_MAX];
    unsigned      count = wifi_band_rates(5220, wifi_rates_bg, sizeof(wifi_rates_bg), rates);
    size_t length = wifi_probe_request(frame, sizeof(frame), mac, 0x124, nullptr, 0, rates, count, 44, nullptr, 0);

    const std::vector<uint8_t> expected = {
        0x40, 0x00, 0x00, 0x00,                                      // A probe request, no duration.
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,                          // To everyone.
        0x02, 0x00, 0x00, 0x00, 0x00, 0x01,                          // From the device.
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,                          // Of any network.
        0x40, 0x12,                                                  // Sequence 0x124, fragment 0.
        0x00, 0x00,                                                  // The wildcard SSID.
        0x01, 0x08, 0x0C, 0x12, 0x18, 0x24, 0x30, 0x48, 0x60, 0x6C,  // Supported Rates: 6 to 54 Mbit/s, no CCK.
        0x03, 0x01, 0x2C,                                            // DS Parameter Set: channel 44.
    };

    ASSERT_EQ(length, expected.size());
    EXPECT_EQ(std::vector<uint8_t>(frame, frame + length), expected);
}

TEST(WifiNames, ChannelsAndSsids)
{
    EXPECT_EQ(wifi_channel_mhz(1), 2412u);
    EXPECT_EQ(wifi_channel_mhz(6), 2437u);
    EXPECT_EQ(wifi_channel_mhz(13), 2472u);
    EXPECT_EQ(wifi_channel_mhz(14), 2484u);
    EXPECT_EQ(wifi_channel_mhz(0), 0u);
    EXPECT_EQ(wifi_channel_mhz(36), 0u);

    char shown[40];

    wifi_printable_ssid(reinterpret_cast<const uint8_t *>("Secret\x01"), 7, shown, sizeof(shown));
    EXPECT_STREQ(shown, "Secret?");
    wifi_printable_ssid(nullptr, 0, shown, sizeof(shown));
    EXPECT_STREQ(shown, "(hidden)");
    wifi_printable_ssid(reinterpret_cast<const uint8_t *>("HomeNet"), 7, shown, 5);
    EXPECT_STREQ(shown, "Home");
}

}  // namespace