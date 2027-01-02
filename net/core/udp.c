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
 * @file udp.c
 * @brief UDP (RFC 768): ports with handlers, and datagrams with their checksums.
 */

#include <base/string.h>
#include <net/stack.h>

#define EPHEMERAL_FIRST 49152

/** The checksum of a UDP datagram with its pseudo-header (RFC 768). */
static uint16_t udp_checksum(uint32_t source, uint32_t destination, const uint8_t *datagram, size_t length)
{
    uint8_t pseudo[12];

    net_put32(pseudo, source);
    net_put32(pseudo + 4, destination);
    pseudo[8] = 0;
    pseudo[9] = NET_PROTOCOL_UDP;
    net_put16(pseudo + 10, (uint16_t)length);

    return net_checksum_finish(net_checksum_add(net_checksum_add(0, pseudo, sizeof(pseudo)), datagram, length));
}

static int find_port(const net_stack *s, uint16_t port)
{
    for(int i = 0; i < NET_UDP_PORTS; i++)
        if(s->udp_ports[i].handler && s->udp_ports[i].port == port) return i;

    return -1;
}

static void udp_input(net_stack *s, void *context, const net_ipv4_packet *packet)
{
    (void)context;

    const uint8_t *d = packet->payload;

    if(packet->length < NET_UDP_HEADER) return;

    uint16_t length = net_get16(d + 4);

    if(length < NET_UDP_HEADER || length > packet->length) return;

    // A checksum of 0 means none was computed.
    if(net_get16(d + 6) && udp_checksum(packet->source, packet->destination, d, length) != 0) return;

    int i = find_port(s, net_get16(d + 2));

    if(i < 0)
    {
        s->udp_no_port++;
        return;
    }

    net_udp_datagram datagram = {
        .slot             = packet->slot,
        .source           = packet->source,
        .destination      = packet->destination,
        .source_port      = net_get16(d),
        .destination_port = net_get16(d + 2),
        .data             = d + NET_UDP_HEADER,
        .length           = length - NET_UDP_HEADER,
        .broadcast        = packet->broadcast,
    };

    s->udp_ports[i].handler(s, s->udp_ports[i].context, &datagram);
}

void net_udp_init(net_stack *s)
{
    s->udp_next_port = EPHEMERAL_FIRST + (uint16_t)(s->next_id % 1000);
    net_set_protocol(s, NET_PROTOCOL_UDP, udp_input, NULL);
}

uint16_t net_udp_bind(net_stack *s, uint16_t port, net_udp_handler handler, void *context)
{
    if(!handler) return 0;

    if(port == 0)
    {
        // The next ephemeral port nobody has.
        for(int tries = 0; tries < 16384 && port == 0; tries++)
        {
            uint16_t candidate = s->udp_next_port++;

            if(s->udp_next_port < EPHEMERAL_FIRST) s->udp_next_port = EPHEMERAL_FIRST;

            if(find_port(s, candidate) < 0) port = candidate;
        }

        if(port == 0) return 0;
    }
    else if(find_port(s, port) >= 0)
        return 0;

    for(int i = 0; i < NET_UDP_PORTS; i++)
        if(!s->udp_ports[i].handler)
        {
            s->udp_ports[i].port    = port;
            s->udp_ports[i].handler = handler;
            s->udp_ports[i].error   = NULL;
            s->udp_ports[i].context = context;
            return port;
        }

    return 0;
}

void net_udp_unbind(net_stack *s, uint16_t port)
{
    int i = find_port(s, port);

    if(i >= 0)
    {
        s->udp_ports[i].handler = NULL;
        s->udp_ports[i].error   = NULL;
    }
}

void net_udp_set_error_handler(net_stack *s, uint16_t port, net_udp_error_handler handler)
{
    int i = find_port(s, port);

    if(i >= 0) s->udp_ports[i].error = handler;
}

void net_udp_icmp_error(net_stack *s, const net_icmp_error *error)
{
    int i = find_port(s, error->source_port);

    if(i >= 0 && s->udp_ports[i].error) s->udp_ports[i].error(s, s->udp_ports[i].context, error);
}

/**
 * Builds a datagram from @p source, whose address the checksum covers, in the stack's scratch space, or when it is
 * larger than that in its large one, to go in fragments.
 */
static uint8_t *build(net_stack *s, uint32_t source, uint16_t source_port, uint32_t destination,
                      uint16_t destination_port, const void *data, size_t length)
{
    uint8_t *d = length + NET_UDP_HEADER > sizeof(s->scratch) ? s->large : s->scratch;

    net_put16(d, source_port);
    net_put16(d + 2, destination_port);
    net_put16(d + 4, (uint16_t)(length + NET_UDP_HEADER));
    net_put16(d + 6, 0);
    base_memcpy(d + NET_UDP_HEADER, data, length);

    uint16_t sum = udp_checksum(source, destination, d, length + NET_UDP_HEADER);

    net_put16(d + 6, sum ? sum : 0xFFFF);  // A computed 0 is sent as all ones.
    return d;
}

net_result net_udp_send(net_stack *s, int slot, uint32_t source, uint16_t source_port, uint32_t destination,
                        uint16_t destination_port, const void *data, size_t length)
{
    if(length + NET_UDP_HEADER > NET_IPV4_MAX - NET_IPV4_HEADER) return NET_TOO_BIG;

    // The checksum covers the source address that will be used: the interface's when none is given.
    if(source == 0)
    {
        uint32_t next_hop;
        int      out = slot >= 0 ? slot : net_route(s, destination, &next_hop);

        if(out >= 0) source = net_source(s, out, destination);
    }

    uint8_t *d = build(s, source, source_port, destination, destination_port, data, length);

    return net_ipv4_send(s, slot, source, destination, NET_PROTOCOL_UDP, 0, d, length + NET_UDP_HEADER);
}

net_result net_udp_send_group(net_stack *s, uint16_t source_port, uint32_t group, uint16_t destination_port,
                              const void *data, size_t length, uint8_t ttl, bool loop)
{
    if(!net_is_multicast(group)) return NET_INVALID;

    if(length + NET_UDP_HEADER > NET_IPV4_MAX - NET_IPV4_HEADER) return NET_TOO_BIG;

    int      slot   = net_multicast_slot(s);
    uint32_t source = slot >= 0 ? s->interfaces[slot].address : NET_IPV4_LOOPBACK;
    uint8_t *d      = build(s, source, source_port, group, destination_port, data, length);

    // Without a card, what loops is all there is.
    if(slot < 0 && !loop) return NET_NO_ROUTE;

    net_result result = NET_OK;

    if(loop && net_multicast_member(s, group))
        result =
            net_ipv4_send(s, NET_LOOPBACK, source, group, NET_PROTOCOL_UDP, ttl ? ttl : 1, d, length + NET_UDP_HEADER);

    if(slot >= 0 && ttl)
        result = net_ipv4_send(s, slot, source, group, NET_PROTOCOL_UDP, ttl, d, length + NET_UDP_HEADER);

    return result;
}