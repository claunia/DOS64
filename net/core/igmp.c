// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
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
 * @file igmp.c
 * @brief IPv4 multicast groups and IGMPv2 (RFC 2236), which tells routers and switches of them.
 *
 * A group is joined once for the whole computer, on every card, however many sockets join it. A querier of IGMPv1
 * (RFC 1112) is answered as it expects.
 */

#include <base/string.h>
#include <net/stack.h>

#define IGMP_QUERY      0x11
#define IGMP_V1_REPORT  0x12
#define IGMP_V2_REPORT  0x16
#define IGMP_LEAVE      0x17
#define IGMP_SIZE       8
#define ALL_ROUTERS     0xE0000002u
#define UNSOLICITED_MS  1000    ///< A report is sent again within this, in case the first was lost.
#define V1_QUERIER_MS   400000  ///< How long a querier of IGMPv1 is taken to be there after its last query.
#define V1_MAX_DELAY_MS 10000

static uint64_t now(const net_stack *s) { return s->platform.milliseconds(s->platform.context); }

/** A time to wait, less than @p most: hosts of a network must not all answer a query at once. */
static uint32_t some_delay(net_stack *s, uint32_t group, int slot, uint32_t most)
{
    uint32_t mac = net_get32(s->interfaces[slot].mac + 2);

    return (mac * 2654435761u + group * 31 + s->next_id++ * 7919u) % (most ? most : 1);
}

static bool has_address(const net_stack *s, int slot)
{ return s->interfaces[slot].used && s->interfaces[slot].address; }

static void send_message(net_stack *s, int slot, uint8_t type, uint32_t group)
{
    uint8_t m[IGMP_SIZE] = {type};

    net_put32(m + 4, group);
    net_put16(m + 2, net_checksum(m, sizeof(m)));
    net_igmp_output(s, slot, type == IGMP_LEAVE ? ALL_ROUTERS : group, m, sizeof(m));
}

static void send_report(net_stack *s, int slot, uint32_t group)
{ send_message(s, slot, now(s) < s->igmp_v1_until[slot] ? IGMP_V1_REPORT : IGMP_V2_REPORT, group); }

static net_group *find_group(net_stack *s, uint32_t group)
{
    for(int i = 0; i < NET_MULTICAST_GROUPS; i++)
        if(s->groups[i].members && s->groups[i].address == group) return &s->groups[i];

    return NULL;
}

bool net_multicast_member(const net_stack *s, uint32_t group)
{ return group == NET_ALL_HOSTS || find_group((net_stack *)s, group); }

/** Reports @p g on @p slot now, and once more a little later. */
static void announce(net_stack *s, net_group *g, int slot)
{
    send_report(s, slot, g->address);
    g->report_at[slot] = now(s) + 1 + some_delay(s, g->address, slot, UNSOLICITED_MS);
}

bool net_multicast_join(net_stack *s, uint32_t group)
{
    if(!net_is_multicast(group)) return false;

    net_group *g = find_group(s, group);

    if(g)
    {
        g->members++;
        return true;
    }

    for(int i = 0; i < NET_MULTICAST_GROUPS && !g; i++)
        if(!s->groups[i].members) g = &s->groups[i];

    if(!g) return false;

    base_memset(g, 0, sizeof(*g));
    g->address = group;
    g->members = 1;

    // Every host is in the all-hosts group, which is never reported (RFC 2236, 6).
    if(group != NET_ALL_HOSTS)
        for(int slot = 0; slot < NET_MAX_INTERFACES; slot++)
            if(has_address(s, slot)) announce(s, g, slot);

    return true;
}

void net_multicast_leave(net_stack *s, uint32_t group)
{
    net_group *g = find_group(s, group);

    if(!g || --g->members || group == NET_ALL_HOSTS) return;

    for(int slot = 0; slot < NET_MAX_INTERFACES; slot++)
        if(has_address(s, slot) && now(s) >= s->igmp_v1_until[slot]) send_message(s, slot, IGMP_LEAVE, group);
}

void net_igmp_address_changed(net_stack *s, int slot)
{
    for(int i = 0; i < NET_MULTICAST_GROUPS; i++)
    {
        net_group *g = &s->groups[i];

        if(!g->members || g->address == NET_ALL_HOSTS) continue;

        if(has_address(s, slot))
            announce(s, g, slot);
        else
            g->report_at[slot] = 0;
    }

    if(!has_address(s, slot)) s->igmp_v1_until[slot] = 0;
}

void net_igmp_tick(net_stack *s)
{
    for(int i = 0; i < NET_MULTICAST_GROUPS; i++)
    {
        net_group *g = &s->groups[i];

        for(int slot = 0; g->members && slot < NET_MAX_INTERFACES; slot++)
            if(g->report_at[slot] && now(s) >= g->report_at[slot])
            {
                g->report_at[slot] = 0;

                if(has_address(s, slot)) send_report(s, slot, g->address);
            }
    }
}

static void igmp_input(net_stack *s, void *context, const net_ipv4_packet *packet)
{
    (void)context;

    const uint8_t *m = packet->payload;

    if(packet->slot >= NET_MAX_INTERFACES || packet->length < IGMP_SIZE || net_checksum(m, packet->length) != 0) return;

    uint32_t group = net_get32(m + 4);

    if(m[0] == IGMP_QUERY)
    {
        uint32_t most = (uint32_t)m[1] * 100;

        if(!most)
        {
            s->igmp_v1_until[packet->slot] = now(s) + V1_QUERIER_MS;
            most                           = V1_MAX_DELAY_MS;
        }

        for(int i = 0; i < NET_MULTICAST_GROUPS; i++)
        {
            net_group *g = &s->groups[i];

            if(!g->members || g->address == NET_ALL_HOSTS || (group && group != g->address)) continue;

            uint64_t at = now(s) + 1 + some_delay(s, g->address, packet->slot, most);

            if(!g->report_at[packet->slot] || g->report_at[packet->slot] > at) g->report_at[packet->slot] = at;
        }
    }
    else if(m[0] == IGMP_V1_REPORT || m[0] == IGMP_V2_REPORT)
    {
        // Another host answered for the group: the routers need no more (RFC 2236, 3).
        net_group *g = find_group(s, group);

        if(g) g->report_at[packet->slot] = 0;
    }
}

void net_igmp_init(net_stack *s) { net_set_protocol(s, NET_PROTOCOL_IGMP, igmp_input, NULL); }