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
 * @file port_tests.cpp
 * @brief Tests of RTW88.SYS's port 0: the receive configuration and filters of a scan and of a station, its network
 * type, and the EDCA parameters of a station without QoS.
 */

#include <gtest/gtest.h>

#include "rtw88.h"

namespace
{

/// rtw_core_init()'s receive configuration, with the VHT acknowledgements, as the driver starts with it.
constexpr uint32_t start_rcr = 0xF410400Eu;

TEST(Rtw88Port, AScanTakesEveryFrame)
{
    rtw88_port p;

    rtw88_port_scan(start_rcr, &p);

    // Every address (AAP), without checking the BSSID of beacons or data.
    EXPECT_EQ(p.rcr, 0xF410400Fu);
    EXPECT_EQ(p.rxfltmap0, 0xFFFF);
    EXPECT_EQ(p.rxfltmap1, 0xFFFF);
    EXPECT_EQ(p.rxfltmap2, 0xFFFF);
    EXPECT_EQ(p.net_type, 0);
    EXPECT_EQ(p.bcn_ctrl, 0x08);
}

TEST(Rtw88Port, AStationTakesItsNetworksFrames)
{
    rtw88_port p;

    // From a scan's configuration: AAP off, CBSSID_DATA and CBSSID_BCN on, the rest kept.
    rtw88_port_scan(start_rcr, &p);
    rtw88_port_station(p.rcr, &p);

    EXPECT_EQ(p.rcr, 0xF41040CEu);
    EXPECT_EQ(p.rxfltmap0, 0xFFFF);
    EXPECT_EQ(p.rxfltmap1, 0x0FFF);
    EXPECT_EQ(p.rxfltmap2, 0xFFFF);
    // An infrastructure network, linked; the TSF updated by its beacons (no DIS_TSF_UDT).
    EXPECT_EQ(p.net_type, 2);
    EXPECT_EQ(p.bcn_ctrl, 0x08);

    // And back.
    rtw88_port_scan(p.rcr, &p);
    EXPECT_EQ(p.rcr, 0xF410400Fu);
    EXPECT_EQ(p.net_type, 0);
}

TEST(Rtw88Port, EdcaWithoutQos)
{
    // AIFS of 2 short slots after SIFS, 10 us at 2.4 GHz and 16 at 5; ECWmin 4, ECWmax 10; no TXOP limit.
    EXPECT_EQ(rtw88_edca_noqos(false), 0x0000A41Cu);
    EXPECT_EQ(rtw88_edca_noqos(true), 0x0000A422u);
}

}  // namespace