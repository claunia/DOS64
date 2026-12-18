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
 * @file addr.h
 * @brief IPv4 and MAC addresses as text.
 *
 * IPv4 addresses are kept as 32-bit numbers in host order, 10.0.2.15 as 0x0A00020F.
 */

#ifndef DOS64_NET_ADDR_H
#define DOS64_NET_ADDR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// Room for "255.255.255.255" and for "52:54:00:12:34:56", with their terminators.
#define NET_IPV4_TEXT 16
#define NET_MAC_TEXT  18

    /** Reads a dotted IPv4 address, all of @p text up to @p length: false unless it is one. */
    bool net_parse_ipv4(const char *text, size_t length, uint32_t *address);

    /** Writes @p address in dots into @p buffer, NET_IPV4_TEXT bytes. Returns @p buffer. */
    char *net_format_ipv4(uint32_t address, char *buffer);

    /**
     * Reads a MAC address of twelve hexadecimal digits, with ':' or '-' between the bytes or nothing, as NET.CFG's
     * NODE ADDRESS takes it: false unless it is one.
     */
    bool net_parse_mac(const char *text, size_t length, uint8_t mac[6]);

    /** Writes @p mac as "52:54:00:12:34:56" into @p buffer, NET_MAC_TEXT bytes. Returns @p buffer. */
    char *net_format_mac(const uint8_t mac[6], char *buffer);

    /** Whether @p netmask is a run of ones then zeros, as netmasks are. */
    bool net_netmask_valid(uint32_t netmask);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NET_ADDR_H
