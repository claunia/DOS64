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
 * @file he_tests.cpp
 * @brief Tests of the 802.11 layer's 802.11ax (D306): the HE elements read and built, HE's rates, 6 GHz beacons, the
 * Reduced Neighbor Report and the access points it names in the table, and FILS Discovery frames.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "wifi_frames.h"
#include "wifi_test.h"

namespace
{

using bytes_t = std::vector<uint8_t>;

TEST(WifiHe, CapabilitiesReadAndBuilt)
{
    auto    e = he_capabilities();
    wifi_he he;

    ASSERT_TRUE(wifi_he_parse(e.data() + 3, e.size() - 3, &he));
    EXPECT_EQ(he.mac[0], 0x01);
    EXPECT_EQ(he.phy[0], 0x0E);
    EXPECT_EQ(he.phy[1], WIFI_HE_PHY1_LDPC);
    EXPECT_EQ(he.mcs[0], 0xFFFA);
    EXPECT_EQ(he.mcs[3], 0xFFFA);
    EXPECT_EQ(he.mcs[4], 0xFFFF);  // No 80+80 MHz.
    EXPECT_EQ(wifi_he_max_mcs(he.mcs[0], 1), 11);
    EXPECT_EQ(wifi_he_max_mcs(he.mcs[0], 2), 11);
    EXPECT_EQ(wifi_he_max_mcs(he.mcs[0], 3), -1);
    EXPECT_EQ(wifi_he_max_mcs(0xFFFD, 1), 9);
    EXPECT_EQ(wifi_he_max_mcs(0xFFFC, 1), 7);

    // Built again, byte for byte.
    uint8_t out[64];

    ASSERT_EQ(wifi_he_element(out, sizeof(out), &he), e.size());
    EXPECT_EQ(hex(out, e.size()), hex(e.data(), e.size()));
    EXPECT_EQ(wifi_he_element(out, e.size() - 1, &he), 0u);

    // Without 160 MHz, the maps up to 80 MHz alone.
    he.phy[0] = WIFI_HE_PHY0_80MHZ;
    ASSERT_EQ(wifi_he_element(out, sizeof(out), &he), 2u + 1 + 6 + 11 + 4);
    EXPECT_EQ(hex(out, 3), "ff1623");

    // PPE thresholds are never said to follow.
    he.phy[6] = WIFI_HE_PHY6_PPE;
    wifi_he_element(out, sizeof(out), &he);
    EXPECT_EQ(out[3 + 6 + 6], 0);

    EXPECT_EQ(wifi_he_6ghz_element(out, sizeof(out), 0x061D), 5u);
    EXPECT_EQ(hex(out, 5), "ff033b1d06");

    // Too short for its maps.
    EXPECT_FALSE(wifi_he_parse(e.data() + 3, 6 + 11 + 4, &he));
}

TEST(WifiHe, OperationOf6Ghz)
{
    wifi_he_op op;
    auto       e = he_operation_6ghz(33, 3, 39, 47);

    ASSERT_TRUE(wifi_he_op_parse(e.data() + 3, e.size() - 3, &op));
    EXPECT_TRUE(op.six);
    EXPECT_EQ(op.bss_color, 5);
    EXPECT_EQ(op.basic_mcs, 0xFFFC);
    EXPECT_EQ(op.primary, 33);
    EXPECT_EQ(op.width, 160);
    EXPECT_EQ(op.ccfs0, 39);
    EXPECT_EQ(op.ccfs1, 47);
    EXPECT_EQ(op.min_rate, 6);

    // 80+80 MHz, its segments apart: the primary 80 MHz.
    e = he_operation_6ghz(33, 3, 39, 103);
    ASSERT_TRUE(wifi_he_op_parse(e.data() + 3, e.size() - 3, &op));
    EXPECT_EQ(op.width, 80);

    e = he_operation_6ghz(37, 2, 39, 0);
    ASSERT_TRUE(wifi_he_op_parse(e.data() + 3, e.size() - 3, &op));
    EXPECT_EQ(op.width, 80);

    // Without the 6 GHz information; with the VHT information and the co-hosted indicator before it.
    const uint8_t plain[] = {0x00, 0x00, 0x00, 0x01, 0xFC, 0xFF};

    ASSERT_TRUE(wifi_he_op_parse(plain, sizeof(plain), &op));
    EXPECT_FALSE(op.six);

    const uint8_t both[] = {0x00, 0xC0, 0x02, 0x01, 0xFC, 0xFF, 1, 42, 0, 3, 5, 2, 7, 0, 6};

    ASSERT_TRUE(wifi_he_op_parse(both, sizeof(both), &op));
    EXPECT_TRUE(op.six);
    EXPECT_EQ(op.primary, 5);
    EXPECT_EQ(op.width, 80);
    EXPECT_FALSE(wifi_he_op_parse(both, sizeof(both) - 1, &op));
}

TEST(WifiHe, Rates)
{
    // IEEE 802.11ax-2021's Tables 27-55 to 27-62: HE-MCS 11 of two streams at 20 MHz is 286.8 Mbit/s with 0.8 us.
    EXPECT_EQ(wifi_he_kbps(11, 2, 20, 0), 286765u);
    EXPECT_EQ(wifi_he_kbps(11, 1, 20, 0), 143382u);
    EXPECT_EQ(wifi_he_kbps(7, 1, 80, 0), 360294u);
    EXPECT_EQ(wifi_he_kbps(11, 2, 80, 0), 1200980u);
    EXPECT_EQ(wifi_he_kbps(11, 2, 160, 0), 2401961u);
    EXPECT_EQ(wifi_he_kbps(0, 1, 20, 2), 7313u);
    EXPECT_EQ(wifi_he_kbps(9, 2, 40, 1), 433333u);
    EXPECT_EQ(wifi_he_kbps(12, 1, 20, 0), 0u);
    EXPECT_EQ(wifi_he_kbps(0, 0, 20, 0), 0u);
    EXPECT_EQ(wifi_he_kbps(0, 1, 30, 0), 0u);
}

TEST(WifiHe, ShortSsid)
{
    // The CRC-32's check value, and an SSID's.
    EXPECT_EQ(wifi_short_ssid(reinterpret_cast<const uint8_t *>("123456789"), 9), 0xCBF43926u);
    EXPECT_EQ(wifi_short_ssid(nullptr, 0), 0u);
}

/** A Reduced Neighbor Report element: one 6 GHz access point of each TBTT Information length the test reads. */
bytes_t rnr_element()
{
    bytes_t b = {201, 0};

    // Operating class 131, channel 37: two fields of 12 bytes, BSSID, Short SSID and BSS Parameters.
    b = b + bytes_t{0x10, 12, 131, 37};
    b = b + bytes_t{0xFF, 0x02, 0x11, 0x22, 0x33, 0x44, 0x66, 0x26, 0x39, 0xF4, 0xCB, 0x02};
    b = b + bytes_t{0xFF, 0x02, 0x11, 0x22, 0x33, 0x44, 0x77, 0x00, 0x00, 0x00, 0x00, 0x00};

    // Operating class 134, 160 MHz, channel 33: BSSID alone.
    b = b + bytes_t{0x00, 7, 134, 33, 0x00, 0x02, 0x11, 0x22, 0x33, 0x44, 0x88};

    // A 2.4 GHz neighbour, operating class 81: read, not taken into the table.
    b = b + bytes_t{0x00, 8, 81, 6, 0x00, 0x02, 0x11, 0x22, 0x33, 0x44, 0x99, 0x02};

    // A field of a type not defined, skipped.
    b = b + bytes_t{0x01, 1, 131, 5, 0x00};

    b[1] = uint8_t(b.size() - 2);
    return b;
}

TEST(WifiHe, ReducedNeighborReport)
{
    auto          e = rnr_element();
    wifi_neighbor aps[8];

    ASSERT_EQ(wifi_rnr_parse(e.data() + 2, e.size() - 2, aps, 8), 4u);
    EXPECT_EQ(aps[0].op_class, 131);
    EXPECT_EQ(aps[0].channel, 37);
    EXPECT_EQ(aps[0].mhz, 6135);
    EXPECT_TRUE(aps[0].bssid_valid);
    EXPECT_EQ(hex(aps[0].bssid, 6), "021122334466");
    EXPECT_TRUE(aps[0].short_ssid_valid);
    EXPECT_EQ(aps[0].short_ssid, 0xCBF43926u);
    EXPECT_EQ(aps[0].params, WIFI_RNR_SAME_SSID);
    EXPECT_EQ(hex(aps[1].bssid, 6), "021122334477");
    EXPECT_EQ(aps[2].mhz, 6115);
    EXPECT_FALSE(aps[2].short_ssid_valid);
    EXPECT_FALSE(aps[2].params_valid);
    EXPECT_EQ(aps[3].mhz, 2437);

    // As many as asked for; a truncated field ends the reading.
    EXPECT_EQ(wifi_rnr_parse(e.data() + 2, e.size() - 2, aps, 1), 1u);
    EXPECT_EQ(wifi_rnr_parse(e.data() + 2, 10, aps, 8), 0u);
}

TEST(WifiHe, NeighboursInTheTable)
{
    wifi_bss_table table = {};
    wifi_beacon    b;

    // A 5 GHz access point naming its 6 GHz neighbours: same SSID, and one by its Short SSID.
    auto f = beacon(home, 0x0411, ssid("123456789") + ds(36) + rsn({8}) + rnr_element());

    ASSERT_TRUE(wifi_parse_beacon(f.data(), f.size(), &b));
    ASSERT_NE(b.rnr, nullptr);
    ASSERT_EQ(wifi_bss_add(&table, &b, 5180, -50, 0), 0);
    EXPECT_EQ(table.entries[0].mhz, 5180);

    wifi_neighbor aps[8];
    unsigned      n        = wifi_rnr_parse(b.rnr, b.rnr_length, aps, 8);
    wifi_bss      reporter = table.entries[0];

    EXPECT_EQ(wifi_bss_add_reported(&table, &aps[0], &reporter, 5), 1);
    EXPECT_EQ(wifi_bss_add_reported(&table, &aps[1], &reporter, 5), 2);
    EXPECT_EQ(wifi_bss_add_reported(&table, &aps[2], &reporter, 5), 3);
    EXPECT_EQ(wifi_bss_add_reported(&table, &aps[3], &reporter, 5), -2);  // Not 6 GHz.
    EXPECT_EQ(n, 4u);
    EXPECT_EQ(table.count, 4u);

    const wifi_bss &same = table.entries[1];

    EXPECT_TRUE(same.reported);
    EXPECT_EQ(same.mhz, 6135);
    EXPECT_EQ(same.channel, 37);
    EXPECT_EQ(std::string(reinterpret_cast<const char *>(same.ssid), same.ssid_length), "123456789");
    EXPECT_EQ(same.security, DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_SAE);
    EXPECT_EQ(same.signal, DOS64_WIFI_NO_SIGNAL);

    // Not said to be the same network, nor of its Short SSID: its name is not known.
    EXPECT_EQ(table.entries[2].ssid_length, 0);
    EXPECT_TRUE(table.entries[2].hidden);
    EXPECT_EQ(table.entries[3].ssid_length, 0);

    // Reported again: known, kept fresh.
    EXPECT_EQ(wifi_bss_add_reported(&table, &aps[0], &reporter, 50), WIFI_BSS_KNOWN);
    EXPECT_EQ(table.entries[1].last, 50u);
    EXPECT_TRUE(wifi_bss_on_channel(&table, 6135));
    EXPECT_FALSE(wifi_bss_on_channel(&table, 6155));

    // Its own beacon heard on 6 GHz, without a DS Parameter Set: no longer reported, its channel its HE operation's.
    const uint8_t six[6] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x66};
    auto          g      = beacon(six, 0x0411,
                                  ssid("123456789") + rsn({8}) + he_capabilities() + he_operation_6ghz(37, 2, 39, 0) +
                                      he_6ghz_capabilities(0x063D));

    ASSERT_TRUE(wifi_parse_beacon(g.data(), g.size(), &b));
    EXPECT_EQ(wifi_beacon_mhz(&b, 6135), 6135u);
    EXPECT_EQ(wifi_bss_add(&table, &b, 6135, -60, 60), 1);
    EXPECT_FALSE(table.entries[1].reported);
    EXPECT_TRUE(table.entries[1].he);
    EXPECT_EQ(table.entries[1].he_cap.band_6ghz, 0x063D);
    EXPECT_EQ(table.entries[1].he_op_length, 12 - 1);
    EXPECT_EQ(table.entries[1].signal, -60);

    // Heard again: known.
    EXPECT_EQ(wifi_bss_add(&table, &b, 6135, -61, 70), WIFI_BSS_KNOWN);

    // A reported one is joined only when no access point of the name was heard.
    EXPECT_EQ(wifi_bss_find_join(&table, reinterpret_cast<const uint8_t *>("123456789"), 9, nullptr, true), 0);
    table.entries[0].ssid_length = 0;
    EXPECT_EQ(wifi_bss_find_join(&table, reinterpret_cast<const uint8_t *>("123456789"), 9, nullptr, true), 1);
}

TEST(WifiHe, DsParameterSetReadInItsBand)
{
    wifi_beacon b;
    auto        f = beacon(home, 0x0401, ssid("Five") + ds(36));

    ASSERT_TRUE(wifi_parse_beacon(f.data(), f.size(), &b));
    EXPECT_EQ(wifi_beacon_mhz(&b, 5180), 5180u);
    EXPECT_EQ(wifi_beacon_mhz(&b, 5200), 5180u);

    f = beacon(home, 0x0401, ssid("Two") + ds(6));
    ASSERT_TRUE(wifi_parse_beacon(f.data(), f.size(), &b));
    EXPECT_EQ(wifi_beacon_mhz(&b, 2432), 2437u);

    // At 6 GHz, without an HE Operation, the frequency heard on.
    EXPECT_EQ(wifi_beacon_mhz(&b, 5975), 5975u);
}

/** A FILS Discovery frame from @p bssid, of a full SSID or of a Short SSID. */
bytes_t fils_discovery(const uint8_t *bssid, const std::string &name, bool short_ssid)
{
    bytes_t f = {0xD0, 0x00, 0x00, 0x00};

    f.insert(f.end(), 6, 0xFF);
    f.insert(f.end(), bssid, bssid + 6);
    f.insert(f.end(), bssid, bssid + 6);
    f.insert(f.end(), {0x00, 0x00, 4, 34});

    uint16_t control = short_ssid ? 0x0043 : uint16_t(name.size() - 1);

    f.insert(f.end(), {uint8_t(control), uint8_t(control >> 8)});
    f.insert(f.end(), 8, 0);
    f.insert(f.end(), {0x64, 0x00});

    if(short_ssid)
    {
        uint32_t s = wifi_short_ssid(reinterpret_cast<const uint8_t *>(name.data()), name.size());

        f.insert(f.end(), {uint8_t(s), uint8_t(s >> 8), uint8_t(s >> 16), uint8_t(s >> 24)});
    }
    else
        f.insert(f.end(), name.begin(), name.end());

    return f;
}

TEST(WifiHe, FilsDiscovery)
{
    wifi_fils fils;
    auto      f = fils_discovery(home, "HomeNet", false);

    ASSERT_TRUE(wifi_parse_fils_discovery(f.data(), f.size(), &fils));
    EXPECT_EQ(hex(fils.bssid, 6), hex(home, 6));
    ASSERT_NE(fils.ssid, nullptr);
    EXPECT_EQ(std::string(reinterpret_cast<const char *>(fils.ssid), fils.ssid_length), "HomeNet");
    EXPECT_EQ(fils.interval, 100);
    EXPECT_EQ(fils.short_ssid, wifi_short_ssid(reinterpret_cast<const uint8_t *>("HomeNet"), 7));

    f = fils_discovery(home, "HomeNet", true);
    ASSERT_TRUE(wifi_parse_fils_discovery(f.data(), f.size(), &fils));
    EXPECT_EQ(fils.ssid, nullptr);
    EXPECT_EQ(fils.short_ssid, wifi_short_ssid(reinterpret_cast<const uint8_t *>("HomeNet"), 7));

    // Other action frames, and beacons, are not.
    f[25] = 35;
    EXPECT_FALSE(wifi_parse_fils_discovery(f.data(), f.size(), &fils));

    auto b = beacon(home, 0x0401, ssid("HomeNet"));
    EXPECT_FALSE(wifi_parse_fils_discovery(b.data(), b.size(), &fils));
}

TEST(WifiHe, SixGhzSecurity)
{
    wifi_bss_table table = {};
    wifi_beacon    b;
    const char    *why   = nullptr;
    auto          *named = reinterpret_cast<const uint8_t *>("HomeNet");

    // WPA3 with MFPR and hash-to-element: allowed.
    auto f = beacon(home, 0x0411,
                    ssid("HomeNet") + rsn({8}) + bytes_t{244, 1, 0x20} + he_capabilities() +
                        he_operation_6ghz(37, 2, 39, 0));

    // The RSN capabilities: MFPC and MFPR.
    f[f.size() - (3 + 28 + 14) - 2] = 0xC0;
    ASSERT_TRUE(wifi_parse_beacon(f.data(), f.size(), &b));
    ASSERT_EQ(wifi_bss_add(&table, &b, 6135, -70, 0), 0);
    EXPECT_TRUE(wifi_6ghz_security(&table.entries[0], &why)) << why;

    // Preferred to a stronger 5 GHz access point of the name, with SAE's passphrase; not without.
    auto g = beacon(other, 0x0411, ssid("HomeNet") + ds(36) + rsn({8}));

    ASSERT_TRUE(wifi_parse_beacon(g.data(), g.size(), &b));
    ASSERT_EQ(wifi_bss_add(&table, &b, 5180, -40, 0), 1);
    EXPECT_EQ(wifi_bss_find_join(&table, named, 7, nullptr, true), 0);
    EXPECT_EQ(wifi_bss_find_join(&table, named, 7, nullptr, false), 1);

    // Too weak: the strongest.
    table.entries[0].signal = WIFI_6GHZ_PREFERRED - 1;
    EXPECT_EQ(wifi_bss_find_join(&table, named, 7, nullptr, true), 1);
    table.entries[0].signal = -70;

    // Without hash-to-element, without MFPR, of WPA2, open: refused at 6 GHz.
    wifi_bss bss    = table.entries[0];
    bss.rsnx_length = 0;
    EXPECT_FALSE(wifi_6ghz_security(&bss, &why));
    EXPECT_NE(std::string(why).find("hash-to-element"), std::string::npos);

    bss                         = table.entries[0];
    bss.rsn[bss.rsn_length - 2] = 0x80;
    EXPECT_FALSE(wifi_6ghz_security(&bss, &why));
    EXPECT_NE(std::string(why).find("protected management frames"), std::string::npos);

    bss                         = table.entries[0];
    bss.rsn[bss.rsn_length - 3] = 2;  // PSK.
    EXPECT_FALSE(wifi_6ghz_security(&bss, &why));
    EXPECT_NE(std::string(why).find("SAE"), std::string::npos);

    bss          = table.entries[0];
    bss.security = 0;
    EXPECT_FALSE(wifi_6ghz_security(&bss, &why));
    EXPECT_NE(std::string(why).find("OWE"), std::string::npos);
}

}  // namespace