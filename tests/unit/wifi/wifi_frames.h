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
 * @file wifi_frames.h
 * @brief The 802.11 layer's tests' frames: beacons and probe responses, and their elements.
 */

#ifndef DOS64_TESTS_WIFI_FRAMES_H
#define DOS64_TESTS_WIFI_FRAMES_H

#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

#include <net/wifi.h>

namespace
{

const uint8_t home[6]  = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};
const uint8_t other[6] = {0x02, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE};

/** A beacon (or a probe response) from @p bssid, with its capabilities and elements. */
inline std::vector<uint8_t> beacon(const uint8_t *bssid, uint16_t capabilities, const std::vector<uint8_t> &elements,
                                   bool probe_response = false)
{
    std::vector<uint8_t> f = {uint8_t(probe_response ? 0x50 : 0x80), 0x00, 0x00, 0x00};

    f.insert(f.end(), 6, 0xFF);           // Destination: everyone.
    f.insert(f.end(), bssid, bssid + 6);  // Source.
    f.insert(f.end(), bssid, bssid + 6);  // BSSID.
    f.insert(f.end(), {0x10, 0x00});      // Sequence.
    f.insert(f.end(), 8, 0x00);           // Timestamp.
    f.insert(f.end(), {0x64, 0x00});      // 100 TUs.
    f.push_back(uint8_t(capabilities));
    f.push_back(uint8_t(capabilities >> 8));
    f.insert(f.end(), elements.begin(), elements.end());
    return f;
}

inline std::vector<uint8_t> ssid(const std::string &name)
{
    std::vector<uint8_t> e = {0, uint8_t(name.size())};

    e.insert(e.end(), name.begin(), name.end());
    return e;
}

inline std::vector<uint8_t> ds(uint8_t channel) { return {3, 1, channel}; }

/** An RSN element: version 1, CCMP as the group and pairwise cipher, and the key managements @p akms. */
inline std::vector<uint8_t> rsn(std::initializer_list<uint8_t> akms)
{
    std::vector<uint8_t> e = {48, 0, 1, 0, 0x00, 0x0F, 0xAC, 4, 1, 0, 0x00, 0x0F, 0xAC, 4, uint8_t(akms.size()), 0};

    for(uint8_t akm : akms) e.insert(e.end(), {0x00, 0x0F, 0xAC, akm});

    e.insert(e.end(), {0, 0});  // RSN capabilities.
    e[1] = uint8_t(e.size() - 2);
    return e;
}

/**
 * An access point's HT Capabilities element (9.4.2.55), at 2.4 GHz with two streams: LDPC, 20/40 MHz, SM power save
 * disabled, short GI at 20 and 40 MHz, TX STBC, RX STBC of one stream, DSSS/CCK at 40 MHz (11EFh); A-MPDUs of 64 KiB
 * with 4 microseconds between MPDUs (17h); MCS 0 to 15, the TX MCS set defined.
 */
inline std::vector<uint8_t> ht_capabilities()
{
    std::vector<uint8_t> e = {45, 26, 0xEF, 0x11, 0x17, 0xFF, 0xFF};

    e.resize(2 + 3 + 12, 0);
    e.push_back(0x01);  // TX MCS Set Defined.
    e.resize(2 + 26, 0);
    return e;
}

/**
 * An HT Operation element (9.4.2.56) of primary channel @p channel: the secondary channel above, any width, protection
 * mode 0 with stations without greenfield, basic MCS 0 to 7.
 */
/**
 * The HE Capabilities element of a 6 GHz access point of two streams: 40, 80 and 160 MHz, LDPC, HE-MCS 0 to 11 of
 * both streams at every width.
 */
inline std::vector<uint8_t> he_capabilities()
{
    return {255,  26,   35,   0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0E, 0x20, 0x08, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFA, 0xFF, 0xFA, 0xFF, 0xFA, 0xFF, 0xFA, 0xFF};
}

/**
 * An HE Operation element with its 6 GHz Operation Information: primary channel @p primary, the width of
 * @p control's two bits, centre segments @p ccfs0 and @p ccfs1, minimum rate 6 Mbit/s; BSS color 5, basic HE-MCS 0
 * to 7 of one stream.
 */
inline std::vector<uint8_t> he_operation_6ghz(uint8_t primary, uint8_t control, uint8_t ccfs0, uint8_t ccfs1)
{ return {255, 12, 36, 0x00, 0x00, 0x02, 0x05, 0xFC, 0xFF, primary, control, ccfs0, ccfs1, 6}; }

/** The HE 6 GHz Band Capabilities element of @p info. */
inline std::vector<uint8_t> he_6ghz_capabilities(uint16_t info)
{ return {255, 3, 59, uint8_t(info), uint8_t(info >> 8)}; }

inline std::vector<uint8_t> ht_operation(uint8_t channel)
{
    std::vector<uint8_t> e = {61, 22, channel, 0x05, 0x04, 0x00, 0x00, 0x00, 0xFF};

    e.resize(2 + 22, 0);
    return e;
}

/**
 * WMM's Parameter element (WMM 2.2.2): QoS Info 80h, then the AC Parameter Records, out of order: voice (ACI 3, AIFSN
 * 2, ECW 2 and 3, TXOP 47), best effort (ACI 0, AIFSN 3, ECW 4 and 6), video (ACI 2, AIFSN 1, ECW 3 and 4, TXOP 94),
 * background (ACI 1, AIFSN 7, ECW 4 and 10, admission control).
 */
inline std::vector<uint8_t> wmm_parameters()
{
    return {221,  24,   0x00, 0x50, 0xF2, 0x02, 0x01, 0x01, 0x80, 0x00, 0x62, 0x32, 0x2F,
            0x00, 0x03, 0x64, 0x00, 0x00, 0x41, 0x43, 0x5E, 0x00, 0x37, 0xA4, 0x00, 0x00};
}

/**
 * An access point's VHT Capabilities element (9.4.2.157): MPDUs of 11454 bytes, short GI at 80 MHz, RX LDPC, TX STBC,
 * RX STBC of one stream, A-MPDUs of 1 MiB (038001B2h); VHT-MCS 0 to 9 of two streams both ways, 867 Mbit/s.
 */
inline std::vector<uint8_t> vht_capabilities()
{ return {191, 12, 0xB2, 0x01, 0x80, 0x03, 0xFA, 0xFF, 0x63, 0x03, 0xFA, 0xFF, 0x63, 0x03}; }

/** A VHT Operation element (9.4.2.158): channel width @p width, segment 0 centred on @p segment0, basic MCS 0-7 1SS. */
inline std::vector<uint8_t> vht_operation(uint8_t width, uint8_t segment0)
{ return {192, 5, width, segment0, 0, 0xFC, 0xFF}; }

/** A TIM element: DTIM count 0, of a DTIM period of @p period, no traffic. */
inline std::vector<uint8_t> tim(uint8_t period) { return {5, 4, 0, period, 0, 0}; }

inline std::vector<uint8_t> operator+(std::vector<uint8_t> a, const std::vector<uint8_t> &b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

}  // namespace

#endif  // DOS64_TESTS_WIFI_FRAMES_H