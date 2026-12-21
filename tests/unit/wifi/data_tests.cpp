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
 * @file data_tests.cpp
 * @brief Tests of the 802.11 layer's data frames: Ethernet frames turned into 802.11 data frames and back, byte for
 * byte, and the data frame headers taken and refused.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "wifi_test.h"

namespace
{

const uint8_t bssid[6]  = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};
const uint8_t mac[6]    = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
const uint8_t router[6] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x56};

/** An Ethernet frame from the station to the router, of @p type, with "hello". */
std::vector<uint8_t> ethernet(uint16_t type)
{
    std::vector<uint8_t> e(router, router + 6);

    e.insert(e.end(), mac, mac + 6);
    e.push_back(uint8_t(type >> 8));
    e.push_back(uint8_t(type));
    e.insert(e.end(), {'h', 'e', 'l', 'l', 'o'});
    return e;
}

TEST(WifiData, EthernetToDataFrame)
{
    auto    e = ethernet(0x0800);
    uint8_t out[100];
    size_t  msdu = wifi_ethernet_to_data(e.data(), e.size(), bssid, mac, 0, out, sizeof(out));

    ASSERT_EQ(msdu, 13u);
    EXPECT_EQ(hex(out, 24 + msdu), "08010000"
                                   "021122334455"
                                   "020000000001"
                                   "001122334456"
                                   "0000"
                                   "aaaa030000000800"
                                   "68656c6c6f");
}

TEST(WifiData, RoomForTheCcmpHeader)
{
    auto    e = ethernet(0x0806);
    uint8_t out[100];

    ASSERT_EQ(wifi_ethernet_to_data(e.data(), e.size(), bssid, mac, 8, out, sizeof(out)), 13u);
    EXPECT_EQ(hex(out + 32, 8), "aaaa030000000806");
}

TEST(WifiData, BridgeTunnelForAarpAndIpx)
{
    auto    e = ethernet(0x8137);
    uint8_t out[100];

    ASSERT_EQ(wifi_ethernet_to_data(e.data(), e.size(), bssid, mac, 0, out, sizeof(out)), 13u);
    EXPECT_EQ(hex(out + 24, 8), "aaaa030000f88137");
}

TEST(WifiData, LengthFramesKeepTheirLlc)
{
    std::vector<uint8_t> e(router, router + 6);

    e.insert(e.end(), mac, mac + 6);
    e.insert(e.end(), {0x00, 0x06, 0xE0, 0xE0, 0x03, 'a', 'b', 'c'});

    uint8_t out[100];

    ASSERT_EQ(wifi_ethernet_to_data(e.data(), e.size(), bssid, mac, 0, out, sizeof(out)), 6u);
    EXPECT_EQ(hex(out + 24, 6), "e0e003616263");
}

TEST(WifiData, TooSmall)
{
    auto    e = ethernet(0x0800);
    uint8_t out[30];

    EXPECT_EQ(wifi_ethernet_to_data(e.data(), e.size(), bssid, mac, 0, out, sizeof(out)), 0u);
    EXPECT_EQ(wifi_ethernet_to_data(e.data(), 13, bssid, mac, 0, out, sizeof(out)), 0u);
}

/** A data frame from the access point to @p to, from @p from, with @p body after the header. */
std::vector<uint8_t> from_ap(const uint8_t *to, const uint8_t *from, const std::vector<uint8_t> &body)
{
    std::vector<uint8_t> f = {0x08, 0x02, 0x00, 0x00};

    f.insert(f.end(), to, to + 6);
    f.insert(f.end(), bssid, bssid + 6);
    f.insert(f.end(), from, from + 6);
    f.insert(f.end(), {0x30, 0x01});
    f.insert(f.end(), body.begin(), body.end());
    return f;
}

TEST(WifiData, DataFrameToEthernet)
{
    auto      f = from_ap(mac, router, bytes("aaaa0300000008060001080006040002"));
    wifi_data d;

    ASSERT_TRUE(wifi_parse_data(f.data(), f.size(), &d));
    EXPECT_EQ(d.header, 24u);
    EXPECT_TRUE(d.from_ds);
    EXPECT_FALSE(d.to_ds);
    EXPECT_FALSE(d.protected_frame);
    EXPECT_FALSE(d.qos);
    EXPECT_EQ(d.tid, 16);

    uint8_t out[64];
    size_t  n = wifi_msdu_to_ethernet(f.data() + 24, f.size() - 24, d.a1, d.a3, out, sizeof(out));

    ASSERT_EQ(n, 22u);
    EXPECT_EQ(hex(out, n), "020000000001"
                           "001122334456"
                           "0806"
                           "0001080006040002");
}

TEST(WifiData, InPlace)
{
    auto    f = from_ap(mac, router, bytes("aaaa030000000800450000"));
    uint8_t da[6], sa[6];

    std::memcpy(da, f.data() + 4, 6);
    std::memcpy(sa, f.data() + 16, 6);

    uint8_t *msdu = f.data() + 24;
    size_t   n    = wifi_msdu_to_ethernet(msdu, f.size() - 24, da, sa, msdu - 6, f.size() - 24 + 6);

    ASSERT_EQ(n, 17u);
    EXPECT_EQ(hex(msdu - 6, n), "0200000000010011223344560800450000");
}

TEST(WifiData, OnlySnap)
{
    uint8_t out[64];
    auto    llc = bytes("aaaa03000001080045");

    EXPECT_EQ(wifi_msdu_to_ethernet(llc.data(), llc.size(), mac, router, out, sizeof(out)), 0u);

    auto tunnel = bytes("aaaa030000f880f3aa");

    EXPECT_EQ(wifi_msdu_to_ethernet(tunnel.data(), tunnel.size(), mac, router, out, sizeof(out)), 15u);
    EXPECT_EQ(hex(out + 12, 3), "80f3aa");
}

TEST(WifiData, QosHeaders)
{
    // QoS data, TID 6, with an HT Control field: 30 bytes of header.
    auto f = from_ap(mac, router, bytes("0600aabbccddaaaa030000000800"));

    f[0] = 0x88;
    f[1] |= 0x80;

    wifi_data d;

    ASSERT_TRUE(wifi_parse_data(f.data(), f.size(), &d));
    EXPECT_TRUE(d.qos);
    EXPECT_EQ(d.tid, 6);
    EXPECT_EQ(d.header, 30u);

    // An aggregated MSDU is not taken.
    f[24] |= 0x80;
    EXPECT_FALSE(wifi_parse_data(f.data(), f.size(), &d));

    // Nor a frame with four addresses.
    f    = from_ap(mac, router, bytes("aaaa030000000800"));
    f[1] = 0x03;
    EXPECT_FALSE(wifi_parse_data(f.data(), f.size(), &d));

    // A null frame has no data.
    f    = from_ap(mac, router, {});
    f[0] = 0x48;
    ASSERT_TRUE(wifi_parse_data(f.data(), f.size(), &d));
    EXPECT_TRUE(d.null);
}

}  // namespace