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
 * Sections start at the left margin and their options are indented below them; ';' starts a comment, as '#' does at
 * the start of a line, and case does not matter:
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
 *         Bind VIRTIO             ; the card it configures: its driver, and #2 for the driver's second card
 *     Protocol TCPIP              ; another card's, up to four sections
 *         IP_Address DHCP
 *     Wi-Fi                       ; the Wi-Fi networks to join, up to four sections (D296, lib/wificfg)
 *         Bind RTL8XXXU           ; optional: the adapter, as TCP/IP's Bind names a card
 *         Network "Home" Passphrase "correct horse"
 *
 * Each Protocol TCPIP section configures one card: the one its BIND names (the driver's first card without a number),
 * or, without BIND, the first card no other section's BIND names and no earlier section took. With no Protocol TCPIP
 * section, every card asks DHCP for its address. A Wi-Fi adapter joins the networks of the Wi-Fi section whose Bind
 * names it, or else of the first without Bind.
 */

#ifndef DOS64_NET_NETCFG_H
#define DOS64_NET_NETCFG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <wificfg/wificfg.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define NETCFG_MAX_LINKS 4
#define NETCFG_MAX_TCPIP 4
#define NETCFG_MAX_DNS   3
#define NETCFG_NAME      16  ///< A driver's name, with its terminator.
#define NETCFG_TEXT      64  ///< A host or domain name, with its terminator.

#define NETCFG_MAX_WIFI_SECTIONS 4
#define NETCFG_MAX_WIFI          16  ///< Wi-Fi networks, in every section.

    /** A Link Driver section: the settings of a NIC driver's cards. */
    typedef struct
    {
        char     driver[NETCFG_NAME];  ///< Upper case, as "VIRTIO", or "AUTO".
        uint8_t  node_address[6];      ///< NODE ADDRESS, when node_address_set.
        bool     node_address_set;
        uint16_t mtu;  ///< 0 for the card's own.
    } netcfg_link;

    /** A Protocol TCPIP section: one card's address and names. */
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
        char     bind[NETCFG_NAME];  ///< The driver of the card it configures, upper case; empty without BIND.
        uint8_t  bind_number;        ///< Which of the driver's cards, from 1: BIND's "#2", or 1.
    } netcfg_tcpip;

    /** A Wi-Fi section: the adapter its networks are for. */
    typedef struct
    {
        char    bind[NETCFG_NAME];  ///< The adapter's driver, upper case; empty without Bind, for every adapter.
        uint8_t bind_number;        ///< Which of the driver's adapters, from 1.
    } netcfg_wifi_section;

    /** A Wi-Fi network to join, of a Wi-Fi section. */
    typedef struct
    {
        wificfg_network network;
        uint8_t         section;  ///< Its section, in wifi_sections.
    } netcfg_wifi;

    typedef struct
    {
        netcfg_link  links[NETCFG_MAX_LINKS];
        uint8_t      link_count;
        netcfg_tcpip tcpip[NETCFG_MAX_TCPIP];
        uint8_t      tcpip_count;
        bool         every_card;  ///< No Protocol TCPIP section: tcpip[0], DHCP, applies to every card.

        netcfg_wifi_section wifi_sections[NETCFG_MAX_WIFI_SECTIONS];
        uint8_t             wifi_section_count;
        netcfg_wifi         wifi[NETCFG_MAX_WIFI];  ///< In the file's order.
        uint8_t             wifi_count;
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

    /**
     * The Protocol TCPIP section of card @p card, of the @p count cards there are, whose drivers are @p drivers in
     * the order the cards were added (NULL for a free place); NULL when no section configures it.
     */
    const netcfg_tcpip *netcfg_find_tcpip(const netcfg *config, const char *const *drivers, unsigned count,
                                          unsigned card);

    /**
     * The Wi-Fi section whose networks the @p number th Wi-Fi adapter of @p driver, from 1, joins: the one whose Bind
     * names it, or else the first without Bind. Its index in wifi_sections, or -1 for none.
     */
    int netcfg_find_wifi(const netcfg *config, const char *driver, unsigned number);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NET_NETCFG_H