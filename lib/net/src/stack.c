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
 * @file stack.c
 * @brief DOS64's TCP/IP stack: its interfaces, Ethernet, ARP (RFC 826) and IPv4 (RFC 791).
 */

#include <base/string.h>
#include <net/stack.h>

static const uint8_t broadcast_mac[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

static uint64_t now(const net_stack *s) { return s->platform.milliseconds(s->platform.context); }

static bool send_frame(net_stack *s, int slot, const void *frame, size_t length)
{
    uint8_t padded[NET_ETHER_MIN];

    // Short frames are padded to Ethernet's minimum, as cards do not all do it.
    if(length < NET_ETHER_MIN)
    {
        base_memset(padded, 0, sizeof(padded));
        base_memcpy(padded, frame, length);
        frame  = padded;
        length = NET_ETHER_MIN;
    }

    return s->platform.transmit(s->platform.context, s->interfaces[slot].index, frame, length);
}

static void ether_header(uint8_t *frame, const uint8_t *destination, const uint8_t *source, uint16_t type)
{
    base_memcpy(frame, destination, 6);
    base_memcpy(frame + 6, source, 6);
    net_put16(frame + 12, type);
}

void net_init(net_stack *s, const net_platform *platform)
{
    base_memset(s, 0, sizeof(*s));
    s->platform = *platform;
    s->next_id  = (uint16_t)now(s);
}

int net_interface_slot(const net_stack *s, int index)
{
    for(int slot = 0; slot < NET_MAX_INTERFACES; slot++)
        if(s->interfaces[slot].used && s->interfaces[slot].index == index) return slot;

    return -1;
}

int net_interface_add(net_stack *s, int index, const uint8_t mac[6], uint16_t mtu)
{
    if(net_interface_slot(s, index) >= 0) return -1;

    for(int slot = 0; slot < NET_MAX_INTERFACES; slot++)
        if(!s->interfaces[slot].used)
        {
            net_interface *i = &s->interfaces[slot];

            base_memset(i, 0, sizeof(*i));
            i->used  = true;
            i->index = index;
            i->mtu   = mtu ? mtu : 1500;
            base_memcpy(i->mac, mac, 6);
            return slot;
        }

    return -1;
}

void net_interface_remove(net_stack *s, int index)
{
    int slot = net_interface_slot(s, index);

    if(slot < 0) return;

    for(int e = 0; e < NET_ARP_ENTRIES; e++)
        if(s->arp[e].slot == slot) s->arp[e].state = ARP_FREE;

    s->interfaces[slot].used = false;
}

uint32_t net_class_netmask(uint32_t address)
{
    if(address >> 31 == 0) return 0xFF000000;

    if(address >> 30 == 2) return 0xFFFF0000;

    return 0xFFFFFF00;
}

/// ARP.

static void arp_send(net_stack *s, int slot, uint16_t operation, const uint8_t *target_mac, uint32_t target_address)
{
    net_interface *i     = &s->interfaces[slot];
    uint8_t       *frame = s->frame;
    uint8_t       *arp   = frame + NET_ETHER_HEADER;

    ether_header(frame, operation == NET_ARP_REQUEST ? broadcast_mac : target_mac, i->mac, NET_TYPE_ARP);
    net_put16(arp, 1);  // Ethernet,
    net_put16(arp + 2, NET_TYPE_IPV4);
    arp[4] = 6;
    arp[5] = 4;
    net_put16(arp + 6, operation);
    base_memcpy(arp + 8, i->mac, 6);
    net_put32(arp + 14, i->address);

    if(operation == NET_ARP_REQUEST)
        base_memset(arp + 18, 0, 6);
    else
        base_memcpy(arp + 18, target_mac, 6);

    net_put32(arp + 24, target_address);
    i->counters.arp_out++;
    send_frame(s, slot, frame, NET_ETHER_HEADER + NET_ARP_SIZE);
}

static net_arp_entry *arp_find(net_stack *s, int slot, uint32_t address)
{
    for(int e = 0; e < NET_ARP_ENTRIES; e++)
        if(s->arp[e].state != ARP_FREE && s->arp[e].slot == slot && s->arp[e].address == address) return &s->arp[e];

    return NULL;
}

/** A free entry, or the one resolved longest ago; NULL when all wait for replies. */
static net_arp_entry *arp_new(net_stack *s)
{
    net_arp_entry *oldest = NULL;

    for(int e = 0; e < NET_ARP_ENTRIES; e++)
    {
        net_arp_entry *entry = &s->arp[e];

        if(entry->state == ARP_FREE) return entry;

        if(entry->state == ARP_RESOLVED && (!oldest || entry->when < oldest->when)) oldest = entry;
    }

    return oldest;
}

/** Notes that @p address is at @p mac, and sends the frame that waited for it. */
static void arp_learn(net_stack *s, net_arp_entry *entry, const uint8_t *mac)
{
    base_memcpy(entry->mac, mac, 6);
    entry->when = now(s);

    if(entry->state == ARP_PENDING && entry->held_length)
    {
        base_memcpy(entry->held, mac, 6);
        send_frame(s, entry->slot, entry->held, entry->held_length);
    }

    entry->state       = ARP_RESOLVED;
    entry->held_length = 0;
}

static void arp_input(net_stack *s, int slot, const uint8_t *arp, size_t length)
{
    net_interface *i = &s->interfaces[slot];

    i->counters.arp_in++;

    if(length < NET_ARP_SIZE || net_get16(arp) != 1 || net_get16(arp + 2) != NET_TYPE_IPV4 || arp[4] != 6 ||
       arp[5] != 4)
        return;

    uint16_t       operation = net_get16(arp + 6);
    const uint8_t *sender    = arp + 8;
    uint32_t       from      = net_get32(arp + 14);
    uint32_t       target    = net_get32(arp + 24);

    if(sender[0] & 1) return;  // A group address cannot be a host's.

    // RFC 826: what is known of the sender is brought up to date; it is added when the message is for us.
    net_arp_entry *entry = from ? arp_find(s, slot, from) : NULL;

    if(entry) arp_learn(s, entry, sender);

    if(!i->address || target != i->address || from == 0) return;

    if(!entry && (entry = arp_new(s)) != NULL)
    {
        entry->state       = ARP_PENDING;
        entry->slot        = slot;
        entry->address     = from;
        entry->held_length = 0;
        arp_learn(s, entry, sender);
    }

    if(operation == NET_ARP_REQUEST) arp_send(s, slot, NET_ARP_REPLY, sender, from);
}

/**
 * Sends @p frame, whose Ethernet header lacks only the destination, to @p next_hop: at once when its address is
 * known, else after ARP finds it.
 */
static net_result arp_output(net_stack *s, int slot, uint32_t next_hop, uint8_t *frame, size_t length)
{
    net_arp_entry *entry = arp_find(s, slot, next_hop);

    if(entry && entry->state == ARP_RESOLVED)
    {
        base_memcpy(frame, entry->mac, 6);
        return send_frame(s, slot, frame, length) ? NET_OK : NET_DROPPED;
    }

    // The newest frame waits; an older one is dropped, as the protocols above will send again.
    if(!entry)
    {
        if((entry = arp_new(s)) == NULL) return NET_DROPPED;

        entry->state   = ARP_PENDING;
        entry->slot    = slot;
        entry->address = next_hop;
        entry->tries   = 0;
    }

    base_memcpy(entry->held, frame, length);
    entry->held_length = (uint16_t)length;

    if(entry->tries == 0)
    {
        entry->tries = 1;
        entry->when  = now(s);
        arp_send(s, slot, NET_ARP_REQUEST, NULL, next_hop);
    }

    return NET_QUEUED;
}

void net_tick(net_stack *s)
{
    uint64_t t = now(s);

    for(int e = 0; e < NET_ARP_ENTRIES; e++)
    {
        net_arp_entry *entry = &s->arp[e];

        if(entry->state == ARP_PENDING && t - entry->when >= NET_ARP_RETRY_MS)
        {
            if(entry->tries >= NET_ARP_TRIES)
            {
                entry->state = ARP_FREE;
                continue;
            }

            entry->tries++;
            entry->when = t;
            arp_send(s, entry->slot, NET_ARP_REQUEST, NULL, entry->address);
        }
        else if(entry->state == ARP_RESOLVED && t - entry->when >= NET_ARP_LIFE_MS)
            entry->state = ARP_FREE;
    }
}

/// IPv4.

void net_interface_set_ipv4(net_stack *s, int slot, uint32_t address, uint32_t netmask, uint32_t router)
{
    if(slot < 0 || slot >= NET_MAX_INTERFACES || !s->interfaces[slot].used) return;

    net_interface *i = &s->interfaces[slot];

    i->address = address;
    i->netmask = address ? (netmask ? netmask : net_class_netmask(address)) : 0;
    i->router  = address ? router : 0;

    // A gratuitous ARP request tells the network, and finds whether another host has the address.
    if(address) arp_send(s, slot, NET_ARP_REQUEST, NULL, address);
}

int net_route(const net_stack *s, uint32_t destination, uint32_t *next_hop)
{
    // On a link first, then through the first router.
    for(int slot = 0; slot < NET_MAX_INTERFACES; slot++)
    {
        const net_interface *i = &s->interfaces[slot];

        if(i->used && i->address && (destination & i->netmask) == (i->address & i->netmask))
        {
            *next_hop = destination;
            return slot;
        }
    }

    for(int slot = 0; slot < NET_MAX_INTERFACES; slot++)
    {
        const net_interface *i = &s->interfaces[slot];

        if(i->used && i->address && i->router)
        {
            *next_hop = i->router;
            return slot;
        }
    }

    return -1;
}

/** Whether @p destination is a broadcast on the interface: everyone, or its network's. */
static bool is_broadcast(const net_interface *i, uint32_t destination)
{
    return destination == NET_IPV4_BROADCAST ||
           (i->address && i->netmask != 0xFFFFFFFF && destination == (i->address | ~i->netmask));
}

net_result net_ipv4_send(net_stack *s, int slot, uint32_t source, uint32_t destination, uint8_t protocol, uint8_t ttl,
                         const void *payload, size_t length)
{
    uint32_t next_hop = destination;

    if(destination == NET_IPV4_BROADCAST && slot < 0)
    {
        for(slot = 0; slot < NET_MAX_INTERFACES && !s->interfaces[slot].used; slot++) {}

        if(slot == NET_MAX_INTERFACES) return NET_NO_ROUTE;
    }
    else if(slot < 0)
    {
        if((slot = net_route(s, destination, &next_hop)) < 0) return NET_NO_ROUTE;
    }
    else if(slot >= NET_MAX_INTERFACES || !s->interfaces[slot].used)
        return NET_INVALID;
    else if(destination != NET_IPV4_BROADCAST)
    {
        const net_interface *i = &s->interfaces[slot];

        if(i->address && i->router && (destination & i->netmask) != (i->address & i->netmask)) next_hop = i->router;
    }

    net_interface *i = &s->interfaces[slot];

    if(length + NET_IPV4_HEADER > i->mtu) return NET_TOO_BIG;

    uint8_t *frame  = s->frame;
    uint8_t *header = frame + NET_ETHER_HEADER;

    ether_header(frame, broadcast_mac, i->mac, NET_TYPE_IPV4);
    header[0] = 0x45;
    header[1] = 0;
    net_put16(header + 2, (uint16_t)(NET_IPV4_HEADER + length));
    net_put16(header + 4, s->next_id++);
    net_put16(header + 6, 0x4000);  // Do not fragment: the stack keeps to the MTU.
    header[8] = ttl ? ttl : 64;
    header[9] = protocol;
    net_put16(header + 10, 0);
    net_put32(header + 12, source ? source : i->address);
    net_put32(header + 16, destination);
    net_put16(header + 10, net_checksum(header, NET_IPV4_HEADER));
    base_memcpy(header + NET_IPV4_HEADER, payload, length);

    size_t total = NET_ETHER_HEADER + NET_IPV4_HEADER + length;

    i->counters.ipv4_out++;

    if(is_broadcast(i, destination)) return send_frame(s, slot, frame, total) ? NET_OK : NET_DROPPED;

    return arp_output(s, slot, next_hop, frame, total);
}

bool net_set_protocol(net_stack *s, uint8_t protocol, net_protocol_handler handler, void *context)
{
    int free = -1;

    for(int p = 0; p < (int)(sizeof(s->protocols) / sizeof(s->protocols[0])); p++)
    {
        if(s->protocols[p].handler && s->protocols[p].protocol == protocol)
        {
            s->protocols[p].handler = handler;
            s->protocols[p].context = context;
            return true;
        }

        if(!s->protocols[p].handler && free < 0) free = p;
    }

    if(!handler) return true;

    if(free < 0) return false;

    s->protocols[free].protocol = protocol;
    s->protocols[free].handler  = handler;
    s->protocols[free].context  = context;
    return true;
}

static void ipv4_input(net_stack *s, int slot, const uint8_t *header, size_t length)
{
    net_interface *i = &s->interfaces[slot];

    i->counters.ipv4_in++;

    size_t header_length = (size_t)(header[0] & 15) * 4;

    if(length < NET_IPV4_HEADER || header[0] >> 4 != 4 || header_length < NET_IPV4_HEADER || header_length > length ||
       net_get16(header + 2) < header_length || net_get16(header + 2) > length ||
       net_checksum(header, header_length) != 0)
    {
        i->counters.ipv4_bad++;
        return;
    }

    // What padding the frame had goes.
    length = net_get16(header + 2);

    // Fragments are not put together: what DOS64 talks to keeps within the MTU (TCP's MSS, small UDP).
    if(net_get16(header + 6) & 0x3FFF)
    {
        i->counters.ipv4_fragments++;
        return;
    }

    net_ipv4_packet packet = {
        .slot          = slot,
        .source        = net_get32(header + 12),
        .destination   = net_get32(header + 16),
        .protocol      = header[9],
        .ttl           = header[8],
        .tos           = header[1],
        .header        = header,
        .header_length = header_length,
        .payload       = header + header_length,
        .length        = length - header_length,
    };

    packet.broadcast = is_broadcast(i, packet.destination);

    // An interface without an address takes what comes, as DHCP's offers do.
    if(i->address && packet.destination != i->address && !packet.broadcast)
    {
        i->counters.ipv4_not_ours++;
        return;
    }

    for(unsigned p = 0; p < sizeof(s->protocols) / sizeof(s->protocols[0]); p++)
        if(s->protocols[p].handler && s->protocols[p].protocol == packet.protocol)
        {
            s->protocols[p].handler(s, s->protocols[p].context, &packet);
            return;
        }
}

void net_input(net_stack *s, int index, const uint8_t *frame, size_t length)
{
    int slot = net_interface_slot(s, index);

    if(slot < 0 || length < NET_ETHER_HEADER) return;

    net_interface *i = &s->interfaces[slot];

    // Only what is for this card, or for everyone: a card in promiscuous mode hands over more.
    if(base_memcmp(frame, i->mac, 6) && !(frame[0] & 1)) return;

    switch(net_get16(frame + 12))
    {
        case NET_TYPE_ARP:
            arp_input(s, slot, frame + NET_ETHER_HEADER, length - NET_ETHER_HEADER);
            break;
        case NET_TYPE_IPV4:
            ipv4_input(s, slot, frame + NET_ETHER_HEADER, length - NET_ETHER_HEADER);
            break;
        default:
            i->counters.unknown_type++;
            break;
    }
}