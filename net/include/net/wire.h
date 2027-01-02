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
 * @file wire.h
 * @brief Ethernet, ARP and IPv4 as they are on the wire: offsets, numbers, big-endian access and checksums.
 */

#ifndef DOS64_NET_WIRE_H
#define DOS64_NET_WIRE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define NET_ETHER_HEADER 14
#define NET_ETHER_MIN    60  ///< The shortest frame, without its checksum.
#define NET_ETHER_MAX    1514
#define NET_TYPE_IPV4    0x0800
#define NET_TYPE_ARP     0x0806

#define NET_ARP_SIZE    28
#define NET_ARP_REQUEST 1
#define NET_ARP_REPLY   2

#define NET_IPV4_HEADER    20
#define NET_PROTOCOL_ICMP  1
#define NET_PROTOCOL_IGMP  2
#define NET_PROTOCOL_TCP   6
#define NET_PROTOCOL_UDP   17
#define NET_IPV4_BROADCAST 0xFFFFFFFFu
#define NET_IPV4_LOOPBACK  0x7F000001u  ///< 127.0.0.1, this computer.

#define NET_ALL_HOSTS 0xE0000001u  ///< 224.0.0.1: every host of a network is in it.

#define NET_ICMP_ECHO_REPLY    0
#define NET_ICMP_UNREACHABLE   3
#define NET_ICMP_ECHO_REQUEST  8
#define NET_ICMP_TIME_EXCEEDED 11
#define NET_ICMP_HEADER        8

    /** Whether @p address is a multicast group's, 224.0.0.0/4 (RFC 1112). */
    static inline int net_is_multicast(uint32_t address) { return address >> 28 == 0xE; }

    static inline uint16_t net_get16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

    static inline uint32_t net_get32(const uint8_t *p)
    { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

    static inline void net_put16(uint8_t *p, uint16_t v)
    {
        p[0] = (uint8_t)(v >> 8);
        p[1] = (uint8_t)v;
    }

    static inline void net_put32(uint8_t *p, uint32_t v)
    {
        p[0] = (uint8_t)(v >> 24);
        p[1] = (uint8_t)(v >> 16);
        p[2] = (uint8_t)(v >> 8);
        p[3] = (uint8_t)v;
    }

    /**
     * Adds @p length bytes to an Internet checksum's running sum, from @p sum (0 to start); bytes are taken in
     * pairs, big-endian, as if the data started at an even offset.
     */
    uint32_t net_checksum_add(uint32_t sum, const void *data, size_t length);

    /** Folds a running sum into the checksum, its ones' complement. */
    uint16_t net_checksum_finish(uint32_t sum);

    /** The Internet checksum of @p length bytes: 0 when the data holds a checksum that is right. */
    static inline uint16_t net_checksum(const void *data, size_t length)
    { return net_checksum_finish(net_checksum_add(0, data, length)); }

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NET_WIRE_H