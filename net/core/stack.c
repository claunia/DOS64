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

/** A group's Ethernet address: 01:00:5E and the low 23 bits of its own (RFC 1112, 6.4). */
static void group_mac(uint8_t mac[6], uint32_t group)
{
    mac[0] = 0x01;
    mac[1] = 0x00;
    mac[2] = 0x5E;
    mac[3] = (uint8_t)(group >> 16 & 0x7F);
    mac[4] = (uint8_t)(group >> 8);
    mac[5] = (uint8_t)group;
}

static void arp_free(net_stack *s, net_arp_entry *entry);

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

    for(int h = 0; h < NET_ARP_HELD; h++) s->arp_held[h].entry = -1;

    net_interface *loopback = &s->interfaces[NET_LOOPBACK];

    loopback->used    = true;
    loopback->index   = -1;
    loopback->mtu     = 1500;  // TCP's segments are as on Ethernet; datagrams are never cut to it.
    loopback->address = NET_IPV4_LOOPBACK;
    loopback->netmask = 0xFF000000;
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
        if(s->arp[e].slot == slot) arp_free(s, &s->arp[e]);

    s->interfaces[slot].used = false;
    net_igmp_address_changed(s, slot);
}

uint32_t net_class_netmask(uint32_t address)
{
    if(address >> 31 == 0) return 0xFF000000;

    if(address >> 30 == 2) return 0xFFFF0000;

    return 0xFFFFFF00;
}

/// ARP.

/** Frees an entry, and drops the frames that waited for it. */
static void arp_free(net_stack *s, net_arp_entry *entry)
{
    int8_t index = (int8_t)(entry - s->arp);

    for(int h = 0; h < NET_ARP_HELD; h++)
        if(s->arp_held[h].entry == index) s->arp_held[h].entry = -1;

    entry->state = ARP_FREE;
}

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

    if(oldest) arp_free(s, oldest);

    return oldest;
}

/** Notes that @p address is at @p mac, and sends the frames that waited for it, in their order. */
static void arp_learn(net_stack *s, net_arp_entry *entry, const uint8_t *mac)
{
    int8_t index = (int8_t)(entry - s->arp);

    base_memcpy(entry->mac, mac, 6);
    entry->when  = now(s);
    entry->state = ARP_RESOLVED;

    for(;;)
    {
        net_arp_held *first = NULL;

        for(int h = 0; h < NET_ARP_HELD; h++)
            if(s->arp_held[h].entry == index && (!first || (int32_t)(s->arp_held[h].order - first->order) < 0))
                first = &s->arp_held[h];

        if(!first) break;

        first->entry = -1;
        base_memcpy(first->data, mac, 6);
        send_frame(s, entry->slot, first->data, first->length);
    }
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
        entry->state   = ARP_PENDING;
        entry->slot    = slot;
        entry->address = from;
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

    if(!entry)
    {
        if((entry = arp_new(s)) == NULL) return NET_DROPPED;

        entry->state   = ARP_PENDING;
        entry->slot    = slot;
        entry->address = next_hop;
        entry->tries   = 0;
    }

    // The frame waits in a free place, or in the oldest of its own address's; the protocols send again what is lost.
    int8_t        index = (int8_t)(entry - s->arp);
    net_arp_held *place = NULL;

    for(int h = 0; h < NET_ARP_HELD && !place; h++)
        if(s->arp_held[h].entry < 0) place = &s->arp_held[h];

    for(int h = 0; h < NET_ARP_HELD && !place; h++)
        if(s->arp_held[h].entry == index) place = &s->arp_held[h];

    if(!place) return NET_DROPPED;

    for(int h = 0; h < NET_ARP_HELD; h++)
        if(s->arp_held[h].entry == index && (int32_t)(s->arp_held[h].order - place->order) < 0 && place->entry == index)
            place = &s->arp_held[h];

    place->entry  = index;
    place->length = (uint16_t)length;
    place->order  = s->arp_order++;
    base_memcpy(place->data, frame, length);

    if(entry->tries == 0)
    {
        entry->tries = 1;
        entry->when  = now(s);
        arp_send(s, slot, NET_ARP_REQUEST, NULL, next_hop);
    }

    return NET_QUEUED;
}

static void reassembly_tick(net_stack *s);

void net_tick(net_stack *s)
{
    uint64_t t = now(s);

    reassembly_tick(s);
    net_igmp_tick(s);

    for(int e = 0; e < NET_ARP_ENTRIES; e++)
    {
        net_arp_entry *entry = &s->arp[e];

        if(entry->state == ARP_PENDING && t - entry->when >= NET_ARP_RETRY_MS)
        {
            if(entry->tries >= NET_ARP_TRIES)
            {
                arp_free(s, entry);
                continue;
            }

            entry->tries++;
            entry->when = t;
            arp_send(s, entry->slot, NET_ARP_REQUEST, NULL, entry->address);
        }
        else if(entry->state == ARP_RESOLVED && t - entry->when >= NET_ARP_LIFE_MS)
            arp_free(s, entry);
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

    net_igmp_address_changed(s, slot);
}

/** Whether @p address is this computer: 127.0.0.0/8, or a card's. */
static bool is_local(const net_stack *s, uint32_t address)
{
    if(address >> 24 == 127) return true;

    for(int slot = 0; slot < NET_MAX_INTERFACES; slot++)
        if(s->interfaces[slot].used && address && s->interfaces[slot].address == address) return true;

    return false;
}

int net_multicast_slot(const net_stack *s)
{
    int first = -1;

    for(int slot = 0; slot < NET_MAX_INTERFACES; slot++)
    {
        const net_interface *i = &s->interfaces[slot];

        if(!i->used || !i->address) continue;

        if(i->router) return slot;

        if(first < 0) first = slot;
    }

    return first;
}

uint32_t net_source(const net_stack *s, int slot, uint32_t destination)
{ return slot == NET_LOOPBACK ? destination : s->interfaces[slot].address; }

int net_route(const net_stack *s, uint32_t destination, uint32_t *next_hop)
{
    if(net_is_multicast(destination))
    {
        *next_hop = destination;
        return net_multicast_slot(s);
    }

    if(is_local(s, destination))
    {
        *next_hop = destination;
        return NET_LOOPBACK;
    }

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

/** Writes an IPv4 header without options. */
static void ipv4_header(uint8_t *header, size_t length, uint16_t id, uint16_t fragment, uint8_t protocol, uint8_t ttl,
                        uint32_t source, uint32_t destination)
{
    header[0] = 0x45;
    header[1] = 0;
    net_put16(header + 2, (uint16_t)(NET_IPV4_HEADER + length));
    net_put16(header + 4, id);
    net_put16(header + 6, fragment);
    header[8] = ttl ? ttl : 64;
    header[9] = protocol;
    net_put16(header + 10, 0);
    net_put32(header + 12, source);
    net_put32(header + 16, destination);
    net_put16(header + 10, net_checksum(header, NET_IPV4_HEADER));
}

/** Puts a packet on the loopback interface's queue, whole, whatever its size. */
static net_result loop_output(net_stack *s, uint32_t source, uint32_t destination, uint8_t protocol, uint8_t ttl,
                              const void *payload, size_t length)
{
    size_t total = NET_IPV4_HEADER + length;

    if(!s->platform.allocate || s->loop_bytes + total > NET_LOOPBACK_QUEUE) return NET_DROPPED;

    net_looped *p = s->platform.allocate(s->platform.context, sizeof(*p) + total);

    if(!p) return NET_DROPPED;

    p->next   = NULL;
    p->length = (uint16_t)total;
    ipv4_header(p->data, length, s->next_id++, 0x4000, protocol, ttl, source, destination);
    base_memcpy(p->data + NET_IPV4_HEADER, payload, length);
    s->interfaces[NET_LOOPBACK].counters.ipv4_out++;
    s->loop_bytes += total;

    bool first = !s->loop_first;

    if(first)
        s->loop_first = p;
    else
        s->loop_last->next = p;

    s->loop_last = p;

    if(first && s->platform.looped) s->platform.looped(s->platform.context);

    return NET_OK;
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
    else if(slot > NET_LOOPBACK || !s->interfaces[slot].used)
        return NET_INVALID;
    else if(destination != NET_IPV4_BROADCAST && !net_is_multicast(destination))
    {
        const net_interface *i = &s->interfaces[slot];

        if(i->address && i->router && (destination & i->netmask) != (i->address & i->netmask)) next_hop = i->router;
    }

    net_interface *i = &s->interfaces[slot];

    if(length + NET_IPV4_HEADER > NET_IPV4_MAX || i->mtu < NET_IPV4_HEADER + NET_FRAGMENT_BLOCK) return NET_TOO_BIG;

    if(slot == NET_LOOPBACK)
        return loop_output(s, source ? source : net_source(s, slot, destination), destination, protocol, ttl, payload,
                           length);

    // What fits the MTU goes whole, and says not to fragment it, as TCP's segments count on. What does not goes in
    // fragments of the MTU, of whole blocks of 8 bytes but the last (RFC 791). Those that wait for ARP are held as any
    // frame is, NET_ARP_HELD of them: of a large datagram to a neighbour not known yet, the rest is lost.
    uint16_t   id     = s->next_id++;
    size_t     piece  = (i->mtu - NET_IPV4_HEADER) / NET_FRAGMENT_BLOCK * NET_FRAGMENT_BLOCK;
    bool       whole  = length + NET_IPV4_HEADER <= i->mtu;
    net_result result = NET_OK;
    uint8_t    mac[6];

    base_memcpy(mac, broadcast_mac, 6);

    // A group has an Ethernet address of its own, and what goes to it stays in its network unless told otherwise.
    if(net_is_multicast(destination))
    {
        group_mac(mac, destination);

        if(!ttl) ttl = 1;
    }

    i->counters.ipv4_out++;

    for(size_t at = 0; at < length || at == 0; at += piece)
    {
        size_t   size   = whole ? length : length - at < piece ? length - at : piece;
        bool     more   = !whole && at + size < length;
        uint8_t *frame  = s->frame;
        uint8_t *header = frame + NET_ETHER_HEADER;

        ether_header(frame, mac, i->mac, NET_TYPE_IPV4);
        ipv4_header(header, size, id, whole ? 0x4000 : (uint16_t)((more ? 0x2000 : 0) | at / NET_FRAGMENT_BLOCK),
                    protocol, ttl, source ? source : i->address, destination);
        base_memcpy(header + NET_IPV4_HEADER, (const uint8_t *)payload + at, size);

        size_t total = NET_ETHER_HEADER + NET_IPV4_HEADER + size;

        if(!whole) i->counters.ipv4_fragments_out++;

        // Broadcasts and groups need no ARP: their Ethernet address is known.
        bool       direct = is_broadcast(i, destination) || net_is_multicast(destination);
        net_result sent   = direct ? (send_frame(s, slot, frame, total) ? NET_OK : NET_DROPPED)
                                   : arp_output(s, slot, next_hop, frame, total);

        if(sent != NET_OK && result == NET_OK) result = sent;

        if(whole) break;
    }

    return result;
}

net_result net_igmp_output(net_stack *s, int slot, uint32_t destination, const void *payload, size_t length)
{
    net_interface *i      = &s->interfaces[slot];
    uint8_t       *frame  = s->frame;
    uint8_t       *header = frame + NET_ETHER_HEADER;
    uint8_t        mac[6];

    group_mac(mac, destination);
    ether_header(frame, mac, i->mac, NET_TYPE_IPV4);
    ipv4_header(header, length + 4, s->next_id++, 0x4000, NET_PROTOCOL_IGMP, 1, i->address, destination);

    // Router Alert (RFC 2113), which routers look for (RFC 2236, 2): the header is 24 bytes long.
    header[0] = 0x46;
    header[1] = 0xC0;
    net_put32(header + NET_IPV4_HEADER, 0x94040000);
    net_put16(header + 10, 0);
    net_put16(header + 10, net_checksum(header, NET_IPV4_HEADER + 4));
    base_memcpy(header + NET_IPV4_HEADER + 4, payload, length);
    i->counters.ipv4_out++;

    return send_frame(s, slot, frame, NET_ETHER_HEADER + NET_IPV4_HEADER + 4 + length) ? NET_OK : NET_DROPPED;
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

/** Gives up a datagram that waits for its fragments, which are counted lost. */
static void reassembly_drop(net_stack *s, net_reassembly *r)
{
    if(r->slot >= 0 && r->slot < NET_MAX_INTERFACES)
        s->interfaces[r->slot].counters.ipv4_fragments_lost += r->fragments;

    r->used = false;
}

static bool block_has(const net_reassembly *r, uint32_t block) { return r->have[block / 8] >> (block % 8) & 1; }

/**
 * Takes a fragment: its @p length bytes go to their place in the datagram it belongs to, by its source, destination,
 * protocol and identification. Gives the datagram back once every block of it has come, NULL until then. A fragment
 * that does not end on a block's boundary though more follow, that goes past what a datagram holds, or past the end
 * the last fragment told, is refused; so is one of a datagram when NET_REASSEMBLIES others wait and none is older.
 */
static net_reassembly *reassemble(net_stack *s, int slot, const uint8_t *header, size_t header_length,
                                  const uint8_t *payload, size_t length)
{
    net_interface  *i      = &s->interfaces[slot];
    uint16_t        field  = net_get16(header + 6);
    uint32_t        offset = (uint32_t)(field & 0x1FFF) * NET_FRAGMENT_BLOCK;
    bool            more   = field & 0x2000;
    uint32_t        source = net_get32(header + 12), destination = net_get32(header + 16);
    uint16_t        id = net_get16(header + 4);
    net_reassembly *r = NULL, *free = NULL, *oldest = NULL;

    i->counters.ipv4_fragments++;

    if(length == 0 || (more && length % NET_FRAGMENT_BLOCK) || offset + length > NET_IPV4_MAX - header_length)
    {
        i->counters.ipv4_fragments_lost++;
        return NULL;
    }

    for(int n = 0; n < NET_REASSEMBLIES; n++)
    {
        net_reassembly *k = &s->reassembly[n];

        if(!k->used)
        {
            if(!free) free = k;
        }
        else if(k->source == source && k->destination == destination && k->id == id && k->protocol == header[9])
            r = k;
        else if(!oldest || k->started < oldest->started)
            oldest = k;
    }

    if(!r)
    {
        // A new datagram: in a free place, or in the oldest's, which has waited longest for what may never come.
        if(!free)
        {
            reassembly_drop(s, oldest);
            free = oldest;
        }

        r = free;
        base_memset(r, 0, offsetof(net_reassembly, data));
        r->used        = true;
        r->source      = source;
        r->destination = destination;
        r->id          = id;
        r->protocol    = header[9];
        r->slot        = slot;
        r->started     = now(s);
    }

    if((r->total && offset + length > r->total) || (!more && r->total && r->total != offset + length))
    {
        i->counters.ipv4_fragments_lost++;
        return NULL;
    }

    r->fragments++;
    base_memcpy(r->data + offset, payload, length);

    for(uint32_t block = offset / NET_FRAGMENT_BLOCK; block * NET_FRAGMENT_BLOCK < offset + length; block++)
        r->have[block / 8] |= (uint8_t)(1 << (block % 8));

    if(!more) r->total = offset + (uint32_t)length;

    if(offset == 0)
    {
        r->first         = true;
        r->header_length = (uint8_t)header_length;
        base_memcpy(r->header, header, header_length);
    }

    if(!r->total || !r->first) return NULL;

    for(uint32_t block = 0; block * NET_FRAGMENT_BLOCK < r->total; block++)
        if(!block_has(r, block)) return NULL;

    i->counters.ipv4_reassembled++;
    r->used = false;
    return r;
}

/** Drops the datagrams whose fragments have not all come in NET_REASSEMBLY_MS. */
static void reassembly_tick(net_stack *s)
{
    for(int n = 0; n < NET_REASSEMBLIES; n++)
        if(s->reassembly[n].used && now(s) - s->reassembly[n].started >= NET_REASSEMBLY_MS)
            reassembly_drop(s, &s->reassembly[n]);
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

    uint32_t destination = net_get32(header + 16);

    // No card takes or sends what is of 127.0.0.0/8 (RFC 1122, 3.2.1.3).
    if(slot != NET_LOOPBACK && (destination >> 24 == 127 || net_get32(header + 12) >> 24 == 127))
    {
        i->counters.ipv4_bad++;
        return;
    }

    uint32_t source = net_get32(header + 12);

    // No group sends; and what this card sent to a group, and a network such as Wi-Fi gives back, was looped already.
    if(net_is_multicast(source))
    {
        i->counters.ipv4_bad++;
        return;
    }

    if(net_is_multicast(destination))
    {
        if(!net_multicast_member(s, destination) || (slot != NET_LOOPBACK && i->address && source == i->address))
        {
            i->counters.ipv4_not_ours++;
            return;
        }
    }
    // An interface without an address takes what comes, as DHCP's offers do.
    else if(slot != NET_LOOPBACK && i->address && destination != i->address && !is_broadcast(i, destination))
    {
        i->counters.ipv4_not_ours++;
        return;
    }

    const uint8_t *payload = header + header_length;

    length -= header_length;

    // A fragment waits for the others of its datagram, which is then handed over whole, with its first one's header.
    if(net_get16(header + 6) & 0x3FFF)
    {
        net_reassembly *r = reassemble(s, slot, header, header_length, payload, length);

        if(!r) return;

        header        = r->header;
        header_length = r->header_length;
        payload       = r->data;
        length        = r->total;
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
        .payload       = payload,
        .length        = length,
    };

    // Nothing is answered that was sent to everyone, or to a group (RFC 1122, 3.2.2).
    packet.broadcast = is_broadcast(i, packet.destination) || net_is_multicast(packet.destination);

    for(unsigned p = 0; p < sizeof(s->protocols) / sizeof(s->protocols[0]); p++)
        if(s->protocols[p].handler && s->protocols[p].protocol == packet.protocol)
        {
            s->protocols[p].handler(s, s->protocols[p].context, &packet);
            return;
        }
}

void net_loopback_run(net_stack *s)
{
    net_looped *p = s->loop_first;

    // What waits now: what these make the stack send goes in a queue of its own, for the next call.
    s->loop_first = NULL;
    s->loop_last  = NULL;

    while(p)
    {
        net_looped *next = p->next;

        s->loop_bytes -= p->length;
        ipv4_input(s, NET_LOOPBACK, p->data, p->length);

        if(s->platform.release) s->platform.release(s->platform.context, p);

        p = next;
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