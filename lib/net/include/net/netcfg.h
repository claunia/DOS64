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
 * @file netcfg.h
 * @brief NET.CFG, the network's configuration, as Novell's and Microsoft's DOS clients kept it.
 *
 * Sections start at the left margin and their options are indented below them; ';' and '#' start comments, and case
 * does not matter:
 *
 *     Link Driver VIRTIO          ; a NIC driver, or AUTO for each card that has one
 *         Frame Ethernet_II
 *         Node Address 525400123456
 *         MTU 1500
 *     Protocol TCPIP
 *         IP_Address 10.0.2.15    ; or DHCP
 *         IP_Netmask 255.255.255.0
 *         IP_Router 10.0.2.2
 *         DNS_Server 10.0.2.3     ; up to three lines
 *         Domain_Name example.org
 *         Host_Name DOS64
 *         Bind VIRTIO             ; the link driver it uses, the first one by default
 */

#ifndef DOS64_NET_NETCFG_H
#define DOS64_NET_NETCFG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define NETCFG_MAX_LINKS 4
#define NETCFG_MAX_DNS   3
#define NETCFG_NAME      16  ///< A driver's name, with its terminator.
#define NETCFG_TEXT      64  ///< A host or domain name, with its terminator.

    /** A Link Driver section: the settings of a NIC driver's cards. */
    typedef struct
    {
        char     driver[NETCFG_NAME];  ///< Upper case, as "VIRTIO", or "AUTO".
        uint8_t  node_address[6];      ///< NODE ADDRESS, when node_address_set.
        bool     node_address_set;
        uint16_t mtu;  ///< 0 for the card's own.
    } netcfg_link;

    /** The Protocol TCPIP section. */
    typedef struct
    {
        bool     dhcp;     ///< IP_ADDRESS DHCP, or none given.
        uint32_t address;  ///< Host order, when not dhcp.
        uint32_t netmask;  ///< 0 for the class's own.
        uint32_t router;   ///< 0 for none.
        uint32_t dns[NETCFG_MAX_DNS];
        uint8_t  dns_count;
        char     domain[NETCFG_TEXT];
        char     host_name[NETCFG_TEXT];
        char     bind[NETCFG_NAME];  ///< Empty for the first link driver.
    } netcfg_tcpip;

    typedef struct
    {
        netcfg_link  links[NETCFG_MAX_LINKS];
        uint8_t      link_count;
        netcfg_tcpip tcpip;
        bool         has_tcpip;
    } netcfg;

    /** Told of each line that is wrong, by its number from 1, before the parse goes on with the next. */
    typedef void (*netcfg_error)(void *context, unsigned line, const char *message);

    /** The configuration without a NET.CFG: every card with a driver, and TCP/IP by DHCP. */
    void netcfg_default(netcfg *config);

    /**
     * Reads NET.CFG's @p length bytes into @p config, on top of netcfg_default(). Unknown sections and options and bad
     * values are reported to @p error, which may be NULL, and left out. Returns the number of errors.
     */
    unsigned netcfg_parse(const char *text, size_t length, netcfg *config, netcfg_error error, void *context);

    /** The link section of @p driver, or of AUTO when no section names it; NULL when neither is: the defaults. */
    const netcfg_link *netcfg_find_link(const netcfg *config, const char *driver);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NET_NETCFG_H
