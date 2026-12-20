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
 * @file dhcp.h
 * @brief The DHCP client (RFC 2131, RFC 2132), one per interface.
 */

#ifndef DOS64_NET_DHCP_H
#define DOS64_NET_DHCP_H

#include <net/stack.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define NET_DHCP_SERVER_PORT 67
#define NET_DHCP_CLIENT_PORT 68
#define NET_DHCP_TEXT        64

    typedef enum
    {
        DHCP_OFF,
        DHCP_SELECTING,   ///< DISCOVER sent, waiting for an offer.
        DHCP_REQUESTING,  ///< REQUEST sent for an offer.
        DHCP_BOUND,
        DHCP_RENEWING,   ///< After T1: asking the server that gave the lease.
        DHCP_REBINDING,  ///< After T2: asking any server.
    } net_dhcp_state;

    typedef struct net_dhcp net_dhcp;

    /** Told when the interface gets its address from DHCP, or loses it (address 0). */
    typedef void (*net_dhcp_changed)(void *context, const net_dhcp *dhcp);

    struct net_dhcp
    {
        net_dhcp_state   state;
        int              slot;
        uint32_t         xid;
        uint8_t          tries;
        uint64_t         next;           ///< When to send again.
        uint64_t         start;          ///< When the exchange began, for secs.
        uint64_t         bound_at;       ///< When the lease was got or renewed.
        uint32_t         lease, t1, t2;  ///< Seconds; 0xFFFFFFFF is forever.
        uint32_t         offered, server;
        uint32_t         address, netmask, router;
        uint32_t         dns[3];
        uint8_t          dns_count;
        uint32_t         ntp[3];  ///< The time servers the lease gave (option 42).
        uint8_t          ntp_count;
        char             domain[NET_DHCP_TEXT];
        char             host_name[NET_DHCP_TEXT];
        net_dhcp_changed changed;
        void            *context;
    };

    /** Starts getting an address for interface @p slot, sending @p host_name (or none) to the server. */
    void net_dhcp_start(net_stack *stack, net_dhcp *dhcp, int slot, const char *host_name, net_dhcp_changed changed,
                        void *context);

    /** Gives the address back to the server, and stops. */
    void net_dhcp_stop(net_stack *stack, net_dhcp *dhcp);

    /** Sends again what was not answered, and renews the lease on time; every NET_TICK_MS or so. */
    void net_dhcp_tick(net_stack *stack, net_dhcp *dhcp);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NET_DHCP_H