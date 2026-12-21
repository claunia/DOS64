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
 * @file wifi_test.h
 * @brief The 802.11 layer's tests' helpers: bytes from hexadecimal and back, and a table of networks with its entries.
 */

#ifndef DOS64_TESTS_WIFI_TEST_H
#define DOS64_TESTS_WIFI_TEST_H

#include <cstdint>
#include <string>
#include <vector>

#include <net/wifi.h>
#include <net/wpa.h>

namespace
{

/** Bytes from hexadecimal digits, two for each. */
inline std::vector<uint8_t> bytes(const std::string &digits)
{
    std::vector<uint8_t> out;

    for(size_t i = 0; i + 1 < digits.size(); i += 2)
        out.push_back(uint8_t(std::stoul(digits.substr(i, 2), nullptr, 16)));

    return out;
}

/** Bytes as lower case hexadecimal digits. */
inline std::string hex(const uint8_t *data, size_t length)
{
    static const char digits[] = "0123456789abcdef";
    std::string       out;

    for(size_t i = 0; i < length; i++)
    {
        out += digits[data[i] >> 4];
        out += digits[data[i] & 15];
    }

    return out;
}

/** A table of networks heard with its entries, WIFI_BSS_MAX of them unless told. */
struct bss_table : wifi_bss_table
{
    std::vector<wifi_bss> storage;

    explicit bss_table(unsigned capacity = WIFI_BSS_MAX) : storage(capacity)
    { wifi_bss_table_init(this, storage.data(), capacity); }

    bss_table(const bss_table &)            = delete;
    bss_table &operator=(const bss_table &) = delete;
};

}  // namespace

#endif  // DOS64_TESTS_WIFI_TEST_H