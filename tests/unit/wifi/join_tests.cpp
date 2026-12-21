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
 * @file join_tests.cpp
 * @brief Tests of the 802.11 layer's joining frames, byte for byte: authentication, association and deauthentication,
 * the management frames read, the RSN element, and the rates joined with.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "wifi_frames.h"
#include "wifi_test.h"

namespace
{

const uint8_t station[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};

TEST(WifiJoinFrames, Authentication)
{
    uint8_t f[40];

    ASSERT_EQ(wifi_auth_request(f, sizeof(f), station, home, 1), 30u);
    EXPECT_EQ(hex(f, 30), "b0000000"
                          "021122334455"
                          "020000000001"
                          "021122334455"
                          "1000"
                          "000001000000");
    EXPECT_EQ(wifi_auth_request(f, 29, station, home, 1), 0u);
}

TEST(WifiJoinFrames, AssociationRequest)
{
    const uint8_t rates[] = {0x82, 0x84, 0x8B, 0x96, 0x0C, 0x12, 0x18, 0x24, 0x30, 0x48, 0x60, 0x6C};
    uint8_t       rsn[WIFI_RSN_PSK_CCMP], f[200];

    ASSERT_EQ(wifi_rsn_psk_ccmp(rsn), 22u);
    EXPECT_EQ(hex(rsn, 22), "30140100000fac040100000fac040100000fac020000");

    size_t n =
        wifi_assoc_request(f, sizeof(f), station, home, 2, 0x0411, reinterpret_cast<const uint8_t *>("HomeNet"), 7,
                           rates, sizeof(rates), rsn, sizeof(rsn), nullptr, 0, nullptr, nullptr, false, nullptr, 0);

    ASSERT_EQ(n, 24u + 4 + 9 + 10 + 6 + 22);
    EXPECT_EQ(hex(f, n), "00000000"
                         "021122334455"
                         "020000000001"
                         "021122334455"
                         "2000"
                         "11040a00"
                         "0007486f6d654e6574"
                         "010882848b960c121824"
                         "32043048606c"
                         "30140100000fac040100000fac040100000fac020000");
}

TEST(WifiJoinFrames, AssociationRequestWithHtAndWmm)
{
    const uint8_t rates[] = {0x82, 0x84, 0x8B, 0x96, 0x0C, 0x12, 0x18, 0x24, 0x30, 0x48, 0x60, 0x6C};
    const uint8_t mcs[16] = {0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01};
    uint8_t       rsn[WIFI_RSN_STA_MAX], ht[WIFI_HT_CAP], f[256];
    size_t        rsn_length = wifi_rsn_build(rsn, WIFI_AKM_SAE, WIFI_RSN_CAPABILITY_MFPC, false);
    const uint8_t rsnx[3]    = {244, 1, 0x20};

    // SM power save disabled, short GI at 20 MHz, TX STBC, RX STBC of one stream; 64 KiB A-MPDUs, 4 microseconds.
    wifi_ht_capabilities(ht, 0x01AC, 0x17, mcs);
    EXPECT_EQ(hex(ht, WIFI_HT_CAP), "ac0117ffff000000000000000000000100000000000000000000");

    // In the standard's order: RSN, HT Capabilities, RSN Extension, then WMM's vendor element.
    size_t n =
        wifi_assoc_request(f, sizeof(f), station, home, 4, 0x0411, reinterpret_cast<const uint8_t *>("HomeNet"), 7,
                           rates, sizeof(rates), rsn, rsn_length, rsnx, sizeof(rsnx), ht, nullptr, true, nullptr, 0);

    ASSERT_EQ(n, 24u + 4 + 9 + 10 + 6 + rsn_length + 28 + 3 + 9);
    EXPECT_EQ(hex(f, n), "00000000"
                         "021122334455"
                         "020000000001"
                         "021122334455"
                         "4000"
                         "11040a00"
                         "0007486f6d654e6574"
                         "010882848b960c121824"
                         "32043048606c"
                         "30140100000fac040100000fac040100000fac088000"
                         "2d1aac0117ffff000000000000000000000100000000000000000000"
                         "f40120"
                         "dd070050f202000100");

    // A frame too small for them.
    EXPECT_EQ(wifi_assoc_request(f, n - 1, station, home, 4, 0x0411, reinterpret_cast<const uint8_t *>("HomeNet"), 7,
                                 rates, sizeof(rates), rsn, rsn_length, rsnx, sizeof(rsnx), ht, nullptr, true, nullptr,
                                 0),
              0u);
}

TEST(WifiJoinFrames, AssociationRequestWithVht)
{
    const uint8_t rates[] = {0x8C, 0x12, 0x98, 0x24, 0xB0, 0x48, 0x60, 0x6C};
    const uint8_t mcs[16] = {0xFF, 0, 0, 0, 0x01, 0, 0, 0, 0, 0, 0x96, 0, 0x01};
    uint8_t       ht[WIFI_HT_CAP], vht[WIFI_VHT_CAP], f[256];

    // One stream, VHT-MCS 0 to 9, short GI at 80 MHz, RX STBC of one stream, A-MPDUs of 1 MiB.
    wifi_ht_capabilities(ht, 0x0162, 0x17, mcs);
    wifi_vht_capabilities(vht, 0x03800120, 0xFFFE, 390, 0xFFFE, 390);
    EXPECT_EQ(hex(vht, WIFI_VHT_CAP), "20018003feff8601feff8601");

    // HT Capabilities, then VHT Capabilities, then WMM's vendor element.
    size_t n = wifi_assoc_request(f, sizeof(f), station, home, 4, 0x0411, reinterpret_cast<const uint8_t *>("HomeNet"),
                                  7, rates, sizeof(rates), nullptr, 0, nullptr, 0, ht, vht, true, nullptr, 0);

    ASSERT_EQ(n, 24u + 4 + 9 + 10 + 28 + 14 + 9);
    EXPECT_EQ(hex(f + 24 + 4 + 9 + 10, 28 + 14 + 9), "2d1a620117ff00000001000000000096000100000000000000000000"
                                                     "bf0c20018003feff8601feff8601"
                                                     "dd070050f202000100");
}

TEST(WifiJoinFrames, AddbaResponse)
{
    uint8_t f[40];

    // Declined: dialog token 7, immediate Block Ack for TID 0 of 64 frames (1002h), timeout 0.
    ASSERT_EQ(wifi_addba_response(f, sizeof(f), station, home, 5, 7, WIFI_STATUS_DECLINED, 0x1002, 0), 33u);
    EXPECT_EQ(hex(f, 33), "d0000000"
                          "021122334455"
                          "020000000001"
                          "021122334455"
                          "5000"
                          "0301072500021000"
                          "00");
    EXPECT_EQ(wifi_addba_response(f, 32, station, home, 5, 7, WIFI_STATUS_DECLINED, 0x1002, 0), 0u);
}

TEST(WifiJoinFrames, AddbaRequestAndDelba)
{
    uint8_t f[40];

    // The Block Ack Parameter Set: A-MSDU, immediate, the TID, the buffer's frames.
    EXPECT_EQ(wifi_ba_parameters(false, 0, 64), 0x1002);
    EXPECT_EQ(wifi_ba_parameters(true, 5, 16), 0x0417);

    // Dialog token 3, TID 0 of 64 frames, a timeout of 100 TU, from sequence number 0x123.
    ASSERT_EQ(wifi_addba_request(f, sizeof(f), station, home, 6, 3, 0x1002, 100, 0x123), 33u);
    EXPECT_EQ(hex(f, 33), "d0000000"
                          "021122334455"
                          "020000000001"
                          "021122334455"
                          "6000"
                          "030003021064003012");
    EXPECT_EQ(wifi_addba_request(f, 32, station, home, 6, 3, 0x1002, 100, 0x123), 0u);

    // A DELBA of TID 5: of a session the station sends in, reason 37, and of one it receives in, reason 39.
    ASSERT_EQ(wifi_delba(f, sizeof(f), station, home, 7, 5, true, WIFI_REASON_BA_END), 30u);
    EXPECT_EQ(hex(f, 30), "d0000000"
                          "021122334455"
                          "020000000001"
                          "021122334455"
                          "7000"
                          "030200582500");
    ASSERT_EQ(wifi_delba(f, sizeof(f), station, home, 7, 5, false, WIFI_REASON_BA_TIMEOUT), 30u);
    EXPECT_EQ(hex(f + 24, 6), "030200502700");
    EXPECT_EQ(wifi_delba(f, 29, station, home, 7, 5, false, WIFI_REASON_BA_TIMEOUT), 0u);
}

TEST(WifiJoinFrames, BlockAckRequest)
{
    // Compressed, TID 3, from sequence number 0xABC: frame control, duration, RA, TA, BAR Control, starting sequence.
    auto     f = bytes("8400"
                       "0000"
                       "020000000001"
                       "021122334455"
                       "0430"
                       "c0ab");
    unsigned tid;
    uint16_t start;

    ASSERT_TRUE(wifi_parse_bar(f.data(), f.size(), &tid, &start));
    EXPECT_EQ(tid, 3u);
    EXPECT_EQ(start, 0xABC);

    // With the acknowledgement policy bit, still one.
    f[16] = 0x05;
    EXPECT_TRUE(wifi_parse_bar(f.data(), f.size(), &tid, &start));

    // Too short, a multi-TID one, a basic one, and a Block Ack, which is another frame.
    EXPECT_FALSE(wifi_parse_bar(f.data(), 19, &tid, &start));
    f[16] = 0x06;
    EXPECT_FALSE(wifi_parse_bar(f.data(), f.size(), &tid, &start));
    f[16] = 0x00;
    EXPECT_FALSE(wifi_parse_bar(f.data(), f.size(), &tid, &start));
    f[16] = 0x04;
    f[0]  = 0x94;
    EXPECT_FALSE(wifi_parse_bar(f.data(), f.size(), &tid, &start));
}

TEST(WifiJoinFrames, Deauthentication)
{
    uint8_t f[26];

    ASSERT_EQ(wifi_deauth(f, sizeof(f), station, home, 3, WIFI_REASON_LEAVING), 26u);
    EXPECT_EQ(hex(f, 26), "c0000000021122334455020000000001021122334455"
                          "30000300");
}

TEST(WifiJoinFrames, ReadsTheAnswers)
{
    wifi_mgmt m;
    auto      auth = bytes("b0003a01020000000001021122334455021122334455a000000002000000");

    ASSERT_TRUE(wifi_parse_mgmt(auth.data(), auth.size(), &m));
    EXPECT_EQ(m.subtype, WIFI_SUBTYPE_AUTH);
    EXPECT_EQ(m.algorithm, 0);
    EXPECT_EQ(m.sequence, 2);
    EXPECT_EQ(m.status, 0);
    EXPECT_EQ(std::memcmp(m.da, station, 6), 0);

    auto assoc = bytes("10003a01020000000001021122334455021122334455b0001104000001c0010482848b96");

    ASSERT_TRUE(wifi_parse_mgmt(assoc.data(), assoc.size(), &m));
    EXPECT_EQ(m.subtype, WIFI_SUBTYPE_ASSOC_RESPONSE);
    EXPECT_EQ(m.capabilities, 0x0411);
    EXPECT_EQ(m.status, 0);
    EXPECT_EQ(m.aid, 1);

    auto deauth = bytes("c0003a010200000000010211223344550211223344551000"
                        "0f00");

    ASSERT_TRUE(wifi_parse_mgmt(deauth.data(), deauth.size(), &m));
    EXPECT_EQ(m.subtype, WIFI_SUBTYPE_DEAUTH);
    EXPECT_EQ(m.reason, 15);

    deauth.pop_back();
    EXPECT_FALSE(wifi_parse_mgmt(deauth.data(), deauth.size(), &m));

    auto beacon_frame = beacon(home, 0x0411, ssid("x"));

    EXPECT_FALSE(wifi_parse_mgmt(beacon_frame.data(), beacon_frame.size(), &m));
}

TEST(WifiRsn, TransitionNetwork)
{
    // WPA2/WPA3: PSK and SAE, management frame protection capable.
    auto     e = rsn({2, 8});
    wifi_rsn r;

    e[e.size() - 2] = 0x80;
    ASSERT_TRUE(wifi_rsn_parse(e.data(), e.size(), &r));
    EXPECT_EQ(r.group, WIFI_CIPHER_CCMP);
    EXPECT_EQ(r.pairwise, WIFI_CIPHER_CCMP);
    EXPECT_EQ(r.akms, WIFI_AKM_PSK | WIFI_AKM_SAE);
    EXPECT_EQ(r.capabilities, WIFI_RSN_CAPABILITY_MFPC);
}

TEST(WifiRsn, DefaultsAndOtherCiphers)
{
    wifi_rsn r;
    auto     version_only = bytes("30020100");

    ASSERT_TRUE(wifi_rsn_parse(version_only.data(), version_only.size(), &r));
    EXPECT_EQ(r.group, WIFI_CIPHER_CCMP);
    EXPECT_EQ(r.akms, WIFI_AKM_8021X);

    // TKIP as the group cipher, TKIP and CCMP pairwise: WPA/WPA2 mixed.
    auto mixed = bytes("30180100000fac020200000fac02000fac040100000fac020000");

    ASSERT_TRUE(wifi_rsn_parse(mixed.data(), mixed.size(), &r));
    EXPECT_EQ(r.group, WIFI_CIPHER_TKIP);
    EXPECT_EQ(r.pairwise, WIFI_CIPHER_TKIP | WIFI_CIPHER_CCMP);

    auto truncated = bytes("30100100000fac040200000fac04000f");

    EXPECT_FALSE(wifi_rsn_parse(truncated.data(), truncated.size(), &r));

    auto version2 = bytes("30020200");

    EXPECT_FALSE(wifi_rsn_parse(version2.data(), version2.size(), &r));
}

TEST(WifiRates, CommonRates)
{
    const uint8_t network[] = {0x82, 0x84, 0x8B, 0x96, 0x0C, 0x12, 0x18, 0x24, 0x30, 0x48, 0x60, 0x6C};
    uint8_t       out[WIFI_RATES_MAX];
    bool          unsupported;

    ASSERT_EQ(wifi_common_rates(network, 12, wifi_rates_bg, 12, WIFI_PHY_LEGACY, out, &unsupported), 12u);
    EXPECT_FALSE(unsupported);
    EXPECT_EQ(out[0], 0x82);
    EXPECT_EQ(out[11], 0x6C);
    EXPECT_EQ(wifi_data_rate(out, 12), 48);

    // 802.11b only: 11 Mbit/s.
    EXPECT_EQ(wifi_data_rate(network, 4), 22);

    // A device of 802.11b's rates and a network whose basic rates are OFDM's.
    const uint8_t g_only[] = {0x8C, 0x12, 0x98, 0x24, 0xB0, 0x48, 0x60, 0x6C};

    wifi_common_rates(g_only, 8, wifi_rates_bg, 4, WIFI_PHY_LEGACY, out, &unsupported);
    EXPECT_TRUE(unsupported);

    // A network of 802.11n's stations only: the HT PHY membership selector, basic.
    const uint8_t ht_only[] = {0x82, 0x84, 0xFF};

    EXPECT_EQ(wifi_common_rates(ht_only, 3, wifi_rates_bg, 12, WIFI_PHY_LEGACY, out, &unsupported), 2u);
    EXPECT_TRUE(unsupported);

    // Which a station joining with HT takes; VHT's, 126, it does not.
    EXPECT_EQ(wifi_common_rates(ht_only, 3, wifi_rates_bg, 12, WIFI_PHY_HT, out, &unsupported), 2u);
    EXPECT_FALSE(unsupported);

    const uint8_t vht_only[] = {0x82, 0xFF, 0xFE};

    wifi_common_rates(vht_only, 3, wifi_rates_bg, 12, WIFI_PHY_HT, out, &unsupported);
    EXPECT_TRUE(unsupported);

    // A station joining with VHT takes both.
    EXPECT_EQ(wifi_common_rates(vht_only, 3, wifi_rates_bg, 12, WIFI_PHY_VHT, out, &unsupported), 1u);
    EXPECT_FALSE(unsupported);

    // SAE's hash-to-element selector asks nothing of a PSK station.
    const uint8_t h2e[] = {0x82, 0x84, 0xFB};

    EXPECT_EQ(wifi_common_rates(h2e, 3, wifi_rates_bg, 12, WIFI_PHY_LEGACY, out, &unsupported), 2u);
    EXPECT_FALSE(unsupported);
}

TEST(WifiBss, KeepsTheRsnElementAndFindsTheStrongest)
{
    bss_table   table;
    auto        a = beacon(home, 0x0411, ssid("HomeNet") + rsn({2}) + ds(6));
    auto        b = beacon(other, 0x0411, ssid("HomeNet") + rsn({2, 8}) + ds(11));
    wifi_beacon parsed;

    ASSERT_TRUE(wifi_parse_beacon(a.data(), a.size(), &parsed));
    wifi_bss_add(&table, &parsed, 2437, -70, 0);
    ASSERT_TRUE(wifi_parse_beacon(b.data(), b.size(), &parsed));
    wifi_bss_add(&table, &parsed, 2462, -50, 0);

    int found = wifi_bss_find(&table, reinterpret_cast<const uint8_t *>("HomeNet"), 7, nullptr);

    ASSERT_GE(found, 0);
    EXPECT_EQ(std::memcmp(table.entries[found].bssid, other, 6), 0);
    EXPECT_EQ(table.entries[found].rsn_length, rsn({2, 8}).size());
    EXPECT_EQ(std::memcmp(table.entries[found].rsn, rsn({2, 8}).data(), table.entries[found].rsn_length), 0);

    found = wifi_bss_find(&table, reinterpret_cast<const uint8_t *>("HomeNet"), 7, home);
    ASSERT_GE(found, 0);
    EXPECT_EQ(table.entries[found].channel, 6);
    EXPECT_EQ(wifi_bss_find(&table, reinterpret_cast<const uint8_t *>("Home"), 4, nullptr), -1);
}

}  // namespace