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

inline std::vector<uint8_t> operator+(std::vector<uint8_t> a, const std::vector<uint8_t> &b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

}  // namespace

#endif  // DOS64_TESTS_WIFI_FRAMES_H