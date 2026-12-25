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
 * @file dns.h
 * @brief The DNS resolver (RFC 1035): host names to IPv4 addresses, one lookup at a time, with a cache.
 */

#ifndef DOS64_NET_DNS_H
#define DOS64_NET_DNS_H

#include <net/stack.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define NET_DNS_PORT      53
#define NET_DNS_NAME      256  ///< A name, with its terminator.
#define NET_DNS_SERVERS   3
#define NET_DNS_ADDRESSES 8
#define NET_DNS_CACHE     16
#define NET_DNS_TRY_MS    2000  ///< How long each try waits.
#define NET_DNS_ROUNDS    2     ///< Times every server is asked.

    typedef enum
    {
        DNS_IDLE,
        DNS_PENDING,
        DNS_DONE,       ///< addresses holds the answer.
        DNS_NOT_FOUND,  ///< The name does not exist, or has no IPv4 address.
        DNS_FAILED,     ///< No server answered, or none is known.
    } net_dns_state;

    typedef struct
    {
        char     name[NET_DNS_NAME];
        uint32_t address;
        uint64_t expires;
    } net_dns_cached;

    typedef struct
    {
        net_dns_state  state;
        uint16_t       id;
        uint16_t       port;  ///< The ephemeral port of the lookup.
        uint32_t       servers[NET_DNS_SERVERS];
        uint8_t        server_count;
        uint8_t        attempt;      ///< Tries so far, across the servers.
        uint8_t        unreachable;  ///< A bit for each server an ICMP error said cannot be reached, for this lookup.
        uint64_t       next;
        char           name[NET_DNS_NAME];   ///< As asked.
        char           query[NET_DNS_NAME];  ///< As sent: with the domain when it had no dot.
        uint32_t       addresses[NET_DNS_ADDRESSES];
        uint8_t        address_count;
        net_dns_cached cache[NET_DNS_CACHE];
    } net_dns;

    void net_dns_init(net_dns *dns);

    /**
     * Starts looking @p name up with @p servers, appending @p domain (which may be NULL) to a name without a dot. A
     * dotted address, or a name in the cache, is answered at once: the state says so.
     */
    net_dns_state net_dns_lookup(net_stack *stack, net_dns *dns, const char *name, const uint32_t *servers,
                                 uint8_t server_count, const char *domain);

    /** Sends again what was not answered, or gives up; every NET_TICK_MS or so while it is pending. */
    void net_dns_tick(net_stack *stack, net_dns *dns);

    /** Stops a pending lookup. */
    void net_dns_cancel(net_stack *stack, net_dns *dns);

    /// What the resolver does to messages, for the tests.

    /** Writes a query for @p name's A records into @p message: its length, or 0 when the name is not valid. */
    size_t net_dns_query(uint8_t *message, size_t size, uint16_t id, const char *name);

    /**
     * Reads a response to query @p id: the RCODE, or -1 when it is not one, with the IPv4 addresses of its answers in
     * @p addresses and the least TTL in @p ttl.
     */
    int net_dns_answers(const uint8_t *message, size_t length, uint16_t id, uint32_t *addresses, uint8_t *count,
                        uint32_t *ttl);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NET_DNS_H