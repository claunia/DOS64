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
 * @file ra_tests.cpp
 * @brief Tests of RTW88.SYS's rate adaptation for the access point: the RA from a dos64_wifi_peer, the H2C commands
 * that tell the firmware of it, and the rates its reports tell.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "ra.h"

namespace
{

std::string hex(const uint8_t *p, size_t n)
{
    static const char digits[] = "0123456789abcdef";
    std::string       s;

    for(size_t i = 0; i < n; i++)
    {
        s += digits[p[i] >> 4];
        s += digits[p[i] & 15];
    }

    return s;
}

/** An access point at 2.4 GHz on channel 6 with 802.11b and g's twelve rates, 1 to 11 Mbit/s basic. */
dos64_wifi_peer peer_bg()
{
    static const uint8_t rates[] = {0x82, 0x84, 0x8B, 0x96, 0x0C, 0x12, 0x18, 0x24, 0x30, 0x48, 0x60, 0x6C};
    dos64_wifi_peer      p;

    std::memset(&p, 0, sizeof(p));
    p.size         = sizeof(p);
    p.aid          = 1;
    p.capabilities = 0x0431;
    p.channel      = 6;
    p.rate_count   = sizeof(rates);
    std::memcpy(p.rates, rates, sizeof(rates));
    p.wide.width  = 20;
    p.wide.center = 6;
    return p;
}

/** The same with 802.11n and QoS: MCS 0 to 15, short GI at 20 and 40 MHz. */
dos64_wifi_peer peer_ht()
{
    dos64_wifi_peer p = peer_bg();

    p.flags           = DOS64_WIFI_PEER_HT | DOS64_WIFI_PEER_QOS;
    p.ht.capabilities = 0x11EE;
    p.ht.mcs[0]       = 0xFF;
    p.ht.mcs[1]       = 0xFF;
    return p;
}

/** At 5 GHz on channel 44 with 802.11ac on 80 MHz, centred on 42: VHT-MCS 0 to 9 of two streams, short GI at 80. */
dos64_wifi_peer peer_vht()
{
    static const uint8_t rates[] = {0x8C, 0x12, 0x98, 0x24, 0xB0, 0x48, 0x60, 0x6C};
    dos64_wifi_peer      p       = peer_ht();

    p.channel    = 44;
    p.rate_count = sizeof(rates);
    std::memcpy(p.rates, rates, sizeof(rates));
    p.wide.flags            = DOS64_WIFI_WIDE_VHT;
    p.wide.width            = 80;
    p.wide.center           = 42;
    p.wide.vht.capabilities = 0x038001B2;
    p.wide.vht.rx_mcs       = 0xFFFA;
    p.wide.vht.tx_mcs       = 0xFFFA;
    return p;
}

TEST(Rtw88Ra, RaInformationOfAnHtAccessPoint)
{
    dos64_wifi_peer p = peer_ht();
    rtw88_ra        ra;
    uint8_t         h2c[RTW88_H2C_SIZE];

    rtw88_ra_from_peer(&p, &ra);

    // MCS 0 to 7 of one stream, and of the legacy rates 1 and 5.5 Mbit/s and 6, as rtw88's masks of 2.4 GHz keep them.
    EXPECT_EQ(ra.mask, 0x000FF015u);
    EXPECT_EQ(ra.wireless, RTW88_WIRELESS_CCK | RTW88_WIRELESS_OFDM | RTW88_WIRELESS_HT);
    EXPECT_EQ(ra.rate_id, 3);  // RTW_RATEID_BGN_20M_1SS.
    EXPECT_EQ(ra.bw, RTW88_BW_20);
    EXPECT_TRUE(ra.sgi);
    EXPECT_FALSE(ra.vht);
    EXPECT_FALSE(ra.stbc);
    EXPECT_FALSE(ra.ldpc);
    EXPECT_EQ(ra.highest, RTW88_RATE_MCS7);

    // RA_INFO: ID 40h, MAC ID 0, rate table 3, the first RA level, short GI, 20 MHz, a new mask, power training off.
    rtw88_h2c_ra_info(&ra, true, h2c);
    EXPECT_EQ(hex(h2c, 8), "4000a34015f00f00");

    // Not a new mask: NO_UPDATE.
    rtw88_h2c_ra_info(&ra, false, h2c);
    EXPECT_EQ(hex(h2c, 8), "4000a34815f00f00");

    // On 40 MHz: its rate table, and its short GI.
    p.wide.width  = 40;
    p.wide.center = 4;
    rtw88_ra_from_peer(&p, &ra);
    EXPECT_EQ(ra.rate_id, 1);  // RTW_RATEID_BGN_40M_1SS.
    EXPECT_EQ(ra.bw, RTW88_BW_40);
    EXPECT_TRUE(ra.sgi);
    rtw88_h2c_ra_info(&ra, true, h2c);
    EXPECT_EQ(hex(h2c, 8), "4000a14115f00f00");

    // Without the short GI of 20 MHz.
    p = peer_ht();
    p.ht.capabilities &= ~0x0020;
    rtw88_ra_from_peer(&p, &ra);
    EXPECT_FALSE(ra.sgi);
}

TEST(Rtw88Ra, RaInformationOf80211gOnly)
{
    dos64_wifi_peer p = peer_bg();
    rtw88_ra        ra;
    uint8_t         h2c[RTW88_H2C_SIZE];

    rtw88_ra_from_peer(&p, &ra);

    // OFDM's eight and CCK's 1 and 5.5 Mbit/s, the rate table of 802.11b and g, from 54 Mbit/s.
    EXPECT_EQ(ra.mask, 0x00000FF5u);
    EXPECT_EQ(ra.wireless, RTW88_WIRELESS_CCK | RTW88_WIRELESS_OFDM);
    EXPECT_EQ(ra.rate_id, 6);  // RTW_RATEID_BG.
    EXPECT_FALSE(ra.sgi);
    EXPECT_EQ(ra.highest, RTW88_RATE_54M);
    rtw88_h2c_ra_info(&ra, true, h2c);
    EXPECT_EQ(hex(h2c, 8), "40002640f50f0000");

    // 802.11b alone: CCK's table, from 11 Mbit/s.
    p.rate_count = 4;
    rtw88_ra_from_peer(&p, &ra);
    EXPECT_EQ(ra.mask, 0x0000000Fu);
    EXPECT_EQ(ra.rate_id, 8);  // RTW_RATEID_B_20M.
    EXPECT_EQ(ra.highest, RTW88_RATE_11M);

    // 802.11a at 5 GHz: OFDM's, of the G table.
    p       = peer_vht();
    p.flags = 0;
    p.wide  = {};
    rtw88_ra_from_peer(&p, &ra);
    EXPECT_EQ(ra.mask, 0x00000FF0u);
    EXPECT_EQ(ra.rate_id, 7);  // RTW_RATEID_G.
}

TEST(Rtw88Ra, RaInformationOfAVhtAccessPointOn80Mhz)
{
    dos64_wifi_peer p = peer_vht();
    rtw88_ra        ra;
    uint8_t         h2c[RTW88_H2C_SIZE];

    rtw88_ra_from_peer(&p, &ra);

    // VHT-MCS 0 to 9 of one stream and 6 Mbit/s, the AC table of one stream, 80 MHz with its short GI.
    EXPECT_EQ(ra.mask, 0x003FF010u);
    EXPECT_EQ(ra.wireless, RTW88_WIRELESS_OFDM | RTW88_WIRELESS_VHT);
    EXPECT_EQ(ra.rate_id, 10);  // RTW_RATEID_ARFR1_AC_1SS.
    EXPECT_EQ(ra.bw, RTW88_BW_80);
    EXPECT_TRUE(ra.sgi);
    EXPECT_TRUE(ra.vht);
    EXPECT_EQ(ra.highest, RTW88_RATE_VHT1SS_MCS9);
    rtw88_h2c_ra_info(&ra, true, h2c);
    EXPECT_EQ(hex(h2c, 8), "4000aa5210f03f00");

    // 802.11n at 5 GHz on 40 MHz: MCS 0 to 7 with 6 and 9 Mbit/s.
    p.wide.flags  = 0;
    p.wide.width  = 40;
    p.wide.center = 46;
    rtw88_ra_from_peer(&p, &ra);
    EXPECT_EQ(ra.mask, 0x000FF030u);
    EXPECT_EQ(ra.rate_id, 5);  // RTW_RATEID_GN_N1SS.
    EXPECT_EQ(ra.bw, RTW88_BW_40);

    // A peer of a kernel before the wider channels: 20 MHz, without VHT.
    p      = peer_vht();
    p.size = uint32_t(offsetof(dos64_wifi_peer, wide));
    rtw88_ra_from_peer(&p, &ra);
    EXPECT_EQ(ra.bw, RTW88_BW_20);
    EXPECT_FALSE(ra.vht);
    EXPECT_EQ(ra.mask, 0x000FF030u);
}

TEST(Rtw88Ra, OtherH2cCommands)
{
    uint8_t h2c[RTW88_H2C_SIZE], pkt[RTW88_H2C_PKT_SIZE];

    rtw88_h2c_media_status(0, true, h2c);
    EXPECT_EQ(hex(h2c, 8), "0101000000000000");
    rtw88_h2c_media_status(0, false, h2c);
    EXPECT_EQ(hex(h2c, 8), "0100000000000000");

    rtw88_h2c_general_info(0, 0x10, pkt);
    EXPECT_EQ(hex(pkt, 12), "01ff0d000c00000000001000");
    rtw88_h2c_phydm_info(1, 2, 0, pkt);
    EXPECT_EQ(hex(pkt, 12), "01ff110010000100"
                            "02040011");
}

TEST(Rtw88Ra, ReadsTheRaReportsAndTheirRates)
{
    const uint8_t   c2h[] = {0x0C, 0x01, 0xB5, 0x00, 0x00, 0x00, 0x00, 50, 0x02};
    rtw88_ra_report report;
    dos64_wifi_rate rate;

    ASSERT_TRUE(rtw88_c2h_ra_report(c2h, sizeof(c2h), RTW88_BW_20, &report));
    EXPECT_EQ(report.rate, RTW88_RATE_VHT1SS_MCS9);
    EXPECT_TRUE(report.sgi);
    EXPECT_EQ(report.mac_id, 0);
    EXPECT_EQ(report.ratio, 50);
    EXPECT_EQ(report.bw, RTW88_BW_80);
    EXPECT_FALSE(rtw88_c2h_ra_report(c2h, sizeof(c2h) - 1, RTW88_BW_20, &report));

    // 433.3 Mbit/s, one stream's fastest at 80 MHz.
    ASSERT_TRUE(rtw88_rate_info(report.rate, report.sgi, report.bw, &rate));
    EXPECT_EQ(rate.kbps, 433300u);
    EXPECT_EQ(rate.mcs, 9);
    EXPECT_EQ(rate.nss, 1);
    EXPECT_EQ(rate.flags, DOS64_WIFI_RATE_VHT | DOS64_WIFI_RATE_SHORT_GI | DOS64_WIFI_RATE_80MHZ);

    // 72.2 Mbit/s, MCS 7 at 20 MHz with the short GI, and 150 at 40.
    ASSERT_TRUE(rtw88_rate_info(RTW88_RATE_MCS7, true, RTW88_BW_20, &rate));
    EXPECT_EQ(rate.kbps, 72200u);
    EXPECT_EQ(rate.flags, DOS64_WIFI_RATE_SHORT_GI);
    ASSERT_TRUE(rtw88_rate_info(RTW88_RATE_MCS7, true, RTW88_BW_40, &rate));
    EXPECT_EQ(rate.kbps, 150000u);

    // 54 Mbit/s of 802.11g, without an MCS; MCS 8 of two streams the chip does not send.
    ASSERT_TRUE(rtw88_rate_info(RTW88_RATE_54M, false, RTW88_BW_20, &rate));
    EXPECT_EQ(rate.kbps, 54000u);
    EXPECT_EQ(rate.mcs, DOS64_WIFI_NO_MCS);
    EXPECT_FALSE(rtw88_rate_info(RTW88_RATE_MCS7 + 1, false, RTW88_BW_20, &rate));

    char name[16];

    EXPECT_STREQ(rtw88_rate_name(RTW88_RATE_MCS7, name, sizeof(name)), "MCS7");
    EXPECT_STREQ(rtw88_rate_name(RTW88_RATE_VHT1SS_MCS9, name, sizeof(name)), "VHT-MCS9/1");
    EXPECT_STREQ(rtw88_rate_name(RTW88_RATE_1M + 2, name, sizeof(name)), "5.5M");
}

}  // namespace