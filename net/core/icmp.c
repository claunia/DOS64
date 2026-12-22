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
 * @file icmp.c
 * @brief ICMP (RFC 792): echo, for PING, and the errors about echo requests.
 */

#include <base/string.h>
#include <net/stack.h>

static void icmp_input(net_stack *s, void *context, const net_ipv4_packet *packet)
{
    (void)context;

    const uint8_t *m      = packet->payload;
    size_t         length = packet->length;

    if(length < NET_ICMP_HEADER || net_checksum(m, length) != 0) return;

    switch(m[0])
    {
        case NET_ICMP_ECHO_REQUEST:
        {
            // Echo requests sent to a broadcast address are not answered (RFC 1122, 3.2.2.6 allows it).
            if(packet->broadcast) return;

            // A request that came in fragments is answered in fragments.
            uint8_t *reply = length > sizeof(s->scratch) ? s->large : s->scratch;

            base_memcpy(reply, m, length);
            reply[0] = NET_ICMP_ECHO_REPLY;
            net_put16(reply + 2, 0);
            net_put16(reply + 2, net_checksum(reply, length));
            s->icmp_echoes_answered++;
            net_ipv4_send(s, -1, packet->destination, packet->source, NET_PROTOCOL_ICMP, 0, reply, length);
            break;
        }

        case NET_ICMP_ECHO_REPLY:
            if(s->icmp_handler)
            {
                net_icmp_event event = {
                    NET_ICMP_ECHO_REPLY, m[1],        packet->source,      net_get16(m + 4),
                    net_get16(m + 6),    packet->ttl, m + NET_ICMP_HEADER, length - NET_ICMP_HEADER};

                s->icmp_handler(s->icmp_context, &event);
            }

            break;

        case NET_ICMP_UNREACHABLE:
        case NET_ICMP_TIME_EXCEEDED:
        {
            // The error quotes the packet's IPv4 header and its first 8 bytes: an echo request's id and sequence.
            const uint8_t *original = m + NET_ICMP_HEADER;
            size_t         rest     = length - NET_ICMP_HEADER;

            if(!s->icmp_handler || rest < NET_IPV4_HEADER) return;

            size_t header = (size_t)(original[0] & 15) * 4;

            if(header < NET_IPV4_HEADER || rest < header + NET_ICMP_HEADER || original[9] != NET_PROTOCOL_ICMP ||
               original[header] != NET_ICMP_ECHO_REQUEST)
                return;

            net_icmp_event event = {m[0],
                                    m[1],
                                    packet->source,
                                    net_get16(original + header + 4),
                                    net_get16(original + header + 6),
                                    packet->ttl,
                                    NULL,
                                    0};

            s->icmp_handler(s->icmp_context, &event);
            break;
        }

        default:
            break;
    }
}

void net_icmp_init(net_stack *s, net_icmp_handler handler, void *context)
{
    s->icmp_handler = handler;
    s->icmp_context = context;
    net_set_protocol(s, NET_PROTOCOL_ICMP, icmp_input, NULL);
}

net_result net_icmp_echo(net_stack *s, uint32_t destination, uint16_t id, uint16_t sequence, uint8_t ttl,
                         const void *data, size_t length)
{
    if(length > NET_ICMP_ECHO_MAX) return NET_TOO_BIG;

    // What does not fit in scratch is built where UDP builds its large datagrams, and goes in fragments.
    uint8_t *message = length + NET_ICMP_HEADER > sizeof(s->scratch) ? s->large : s->scratch;

    message[0] = NET_ICMP_ECHO_REQUEST;
    message[1] = 0;
    net_put16(message + 2, 0);
    net_put16(message + 4, id);
    net_put16(message + 6, sequence);
    base_memcpy(message + NET_ICMP_HEADER, data, length);
    net_put16(message + 2, net_checksum(message, length + NET_ICMP_HEADER));

    return net_ipv4_send(s, -1, 0, destination, NET_PROTOCOL_ICMP, ttl, message, length + NET_ICMP_HEADER);
}