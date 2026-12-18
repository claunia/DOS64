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
 * @file stack.h
 * @brief DOS64's TCP/IP stack: its interfaces, Ethernet, ARP and IPv4.
 *
 * The stack is an object without a heap or globals, so that the kernel runs one and the host's tests drive others: the
 * platform sends frames and tells the time, and the stack is given the frames received and a tick now and then. One
 * thing runs at a time, so it takes no locks.
 */

#ifndef DOS64_NET_STACK_H
#define DOS64_NET_STACK_H

#include <net/wire.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define NET_MAX_INTERFACES 8
#define NET_ARP_ENTRIES    32
#define NET_ARP_TRIES      3     ///< Requests before an address is given up.
#define NET_ARP_RETRY_MS   1000  ///< Between them.
#define NET_ARP_LIFE_MS    600000
#define NET_ARP_HELD       8    ///< Frames that wait for ARP, for any address.
#define NET_TICK_MS        100  ///< How often net_tick() wants to be called.

    typedef struct net_stack net_stack;

    /** What the stack needs of the system. */
    typedef struct
    {
        /** Sends @p frame, from its destination address, on the interface the platform calls @p index. */
        bool (*transmit)(void *context, int index, const void *frame, size_t length);

        /** Milliseconds from any start. */
        uint64_t (*milliseconds)(void *context);

        void *context;
    } net_platform;

    typedef enum
    {
        NET_OK,
        NET_QUEUED,    ///< It waits for ARP to find the next hop.
        NET_NO_ROUTE,  ///< No interface is configured to reach it.
        NET_TOO_BIG,   ///< Larger than the interface's MTU: the stack does not fragment.
        NET_DROPPED,   ///< The card or the ARP queue had no room.
        NET_INVALID,
    } net_result;

    /** What an interface counted. */
    typedef struct
    {
        uint64_t ipv4_in, ipv4_out, ipv4_bad, ipv4_fragments, ipv4_not_ours, arp_in, arp_out, unknown_type;
    } net_counters;

    typedef struct
    {
        bool         used;
        int          index;  ///< The platform's.
        uint8_t      mac[6];
        uint16_t     mtu;
        uint32_t     address;  ///< 0 while it has none.
        uint32_t     netmask;
        uint32_t     router;
        net_counters counters;
    } net_interface;

    typedef enum
    {
        ARP_FREE,
        ARP_PENDING,
        ARP_RESOLVED,
    } net_arp_state;

    typedef struct
    {
        net_arp_state state;
        int           slot;  ///< Of the interface.
        uint32_t      address;
        uint8_t       mac[6];
        uint8_t       tries;
        uint64_t      when;  ///< Learned, or the last request.
    } net_arp_entry;

    /** A frame that waits for ARP to find its next hop's address. */
    typedef struct
    {
        int8_t   entry;  ///< Of the ARP table, or -1 when the slot is free.
        uint16_t length;
        uint32_t order;  ///< Frames go in the order they were sent.
        uint8_t  data[NET_ETHER_MAX];
    } net_arp_held;

    /** An IPv4 packet received, for the protocols. */
    typedef struct
    {
        int            slot;  ///< Of the interface it came in on.
        uint32_t       source, destination;
        uint8_t        protocol, ttl, tos;
        const uint8_t *header;  ///< Its IPv4 header, header_length bytes.
        size_t         header_length;
        const uint8_t *payload;
        size_t         length;
        bool           broadcast;  ///< Sent to a broadcast address.
    } net_ipv4_packet;

    /** Handles one protocol's packets. */
    typedef void (*net_protocol_handler)(net_stack *stack, void *context, const net_ipv4_packet *packet);

    /** An ICMP message for the program that sent echo requests: a reply, or an error about one of its requests. */
    typedef struct
    {
        uint8_t        type;  ///< NET_ICMP_ECHO_REPLY, NET_ICMP_UNREACHABLE or NET_ICMP_TIME_EXCEEDED.
        uint8_t        code;
        uint32_t       from;
        uint16_t       id, sequence;
        uint8_t        ttl;
        const uint8_t *data;  ///< A reply's data.
        size_t         length;
    } net_icmp_event;

    typedef void (*net_icmp_handler)(void *context, const net_icmp_event *event);

    /** A UDP datagram received. */
    typedef struct
    {
        int            slot;
        uint32_t       source, destination;
        uint16_t       source_port, destination_port;
        const uint8_t *data;
        size_t         length;
        bool           broadcast;
    } net_udp_datagram;

    /** Handles the datagrams for a UDP port. */
    typedef void (*net_udp_handler)(net_stack *stack, void *context, const net_udp_datagram *datagram);

#define NET_UDP_PORTS  16
#define NET_UDP_HEADER 8

    struct net_stack
    {
        net_platform  platform;
        net_interface interfaces[NET_MAX_INTERFACES];
        net_arp_entry arp[NET_ARP_ENTRIES];
        net_arp_held  arp_held[NET_ARP_HELD];
        uint32_t      arp_order;
        uint16_t      next_id;

        struct
        {
            uint8_t              protocol;
            net_protocol_handler handler;
            void                *context;
        } protocols[8];

        struct
        {
            uint16_t        port;
            net_udp_handler handler;
            void           *context;
        } udp_ports[NET_UDP_PORTS];

        uint16_t         udp_next_port;             ///< The next ephemeral port to try.
        struct net_dhcp *dhcp[NET_MAX_INTERFACES];  ///< The interfaces' DHCP clients.
        uint64_t         udp_no_port;               ///< Datagrams for ports nobody listens on.

        net_icmp_handler icmp_handler;
        void            *icmp_context;
        uint64_t         icmp_echoes_answered;

        uint8_t frame[NET_ETHER_MAX];  ///< Where frames are built.
        uint8_t scratch[1500];         ///< Where ICMP builds its messages, off the kernel's stack.
    };

    void net_init(net_stack *stack, const net_platform *platform);

    /** Adds the platform's interface @p index: its slot, or -1 when all are taken. */
    int  net_interface_add(net_stack *stack, int index, const uint8_t mac[6], uint16_t mtu);
    void net_interface_remove(net_stack *stack, int index);

    /** The slot of the platform's interface @p index, or -1. */
    int net_interface_slot(const net_stack *stack, int index);

    /** Gives an interface its address, netmask (0 for the class's) and router (0 for none); 0 takes it away. */
    void net_interface_set_ipv4(net_stack *stack, int slot, uint32_t address, uint32_t netmask, uint32_t router);

    /** Hands the stack a frame the platform's interface @p index received. */
    void net_input(net_stack *stack, int index, const uint8_t *frame, size_t length);

    /** Retries and forgets ARP entries; every NET_TICK_MS or so. */
    void net_tick(net_stack *stack);

    /** Sets what handles @p protocol's packets, or with NULL takes it away; false when there is no room. */
    bool net_set_protocol(net_stack *stack, uint8_t protocol, net_protocol_handler handler, void *context);

    /**
     * Sends an IPv4 packet of @p length bytes of payload. With @p slot -1 the route picks the interface; @p source 0
     * means the interface's address. To 255.255.255.255 it goes to the interface given, or to the first one.
     */
    net_result net_ipv4_send(net_stack *stack, int slot, uint32_t source, uint32_t destination, uint8_t protocol,
                             uint8_t ttl, const void *payload, size_t length);

    /** The interface that reaches @p destination, and the next hop to it: the slot, or -1. */
    int net_route(const net_stack *stack, uint32_t destination, uint32_t *next_hop);

    /// ICMP (RFC 792).

    /** Answers echo requests from now on, and hands echo replies and errors to @p handler, which may be NULL. */
    void net_icmp_init(net_stack *stack, net_icmp_handler handler, void *context);

    /** Sends an echo request of @p length bytes of data, with @p ttl (0 for 64). */
    net_result net_icmp_echo(net_stack *stack, uint32_t destination, uint16_t id, uint16_t sequence, uint8_t ttl,
                             const void *data, size_t length);

    /// UDP (RFC 768).

    /** Starts handling UDP. */
    void net_udp_init(net_stack *stack);

    /**
     * Hands @p port's datagrams to @p handler: with port 0 an ephemeral port is chosen. Returns the port, or 0 when it
     * is taken or there is no room.
     */
    uint16_t net_udp_bind(net_stack *stack, uint16_t port, net_udp_handler handler, void *context);

    /** Stops handling @p port. */
    void net_udp_unbind(net_stack *stack, uint16_t port);

    /** Sends a datagram, as net_ipv4_send() sends packets. */
    net_result net_udp_send(net_stack *stack, int slot, uint32_t source, uint16_t source_port, uint32_t destination,
                            uint16_t destination_port, const void *data, size_t length);

    /** The class's netmask of @p address: 255.0.0.0 for class A, and so on. */
    uint32_t net_class_netmask(uint32_t address);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NET_STACK_H