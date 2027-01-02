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
 * @file dns.c
 * @brief The DNS resolver (RFC 1035): host names to IPv4 addresses, one lookup at a time, with a cache.
 */

#include <base/string.h>
#include <net/addr.h>
#include <net/dns.h>

#define HEADER     12
#define TYPE_A     1
#define TYPE_CNAME 5
#define CLASS_IN   1
#define MESSAGE    512
#define TTL_MAX    86400

static uint64_t now(net_stack *s) { return s->platform.milliseconds(s->platform.context); }

void net_dns_init(net_dns *d) { base_memset(d, 0, sizeof(*d)); }

size_t net_dns_query(uint8_t *m, size_t size, uint16_t id, const char *name)
{
    size_t length = base_strlen(name);

    // A trailing dot names the root: it adds nothing.
    if(length && name[length - 1] == '.') length--;

    if(length == 0 || length > 253 || HEADER + length + 2 + 4 > size) return 0;

    base_memset(m, 0, HEADER);
    net_put16(m, id);
    net_put16(m + 2, 0x0100);  // A standard query, recursion desired.
    net_put16(m + 4, 1);

    uint8_t *o     = m + HEADER;
    size_t   start = 0;

    for(size_t i = 0; i <= length; i++)
        if(i == length || name[i] == '.')
        {
            size_t label = i - start;

            if(label == 0 || label > 63) return 0;

            *o++ = (uint8_t)label;
            base_memcpy(o, name + start, label);
            o += label;
            start = i + 1;
        }

    *o++ = 0;
    net_put16(o, TYPE_A);
    net_put16(o + 2, CLASS_IN);
    return (size_t)(o + 4 - m);
}

/** Skips the name at @p at, compressed or not: where it ends, or 0 when it is malformed. */
static size_t skip_name(const uint8_t *m, size_t length, size_t at)
{
    for(int labels = 0; at < length && labels < 128; labels++)
    {
        uint8_t l = m[at];

        if(l == 0) return at + 1;

        if((l & 0xC0) == 0xC0) return at + 2 <= length ? at + 2 : 0;

        if(l & 0xC0) return 0;

        at += 1 + (size_t)l;
    }

    return 0;
}

int net_dns_answers(const uint8_t *m, size_t length, uint16_t id, uint32_t *addresses, uint8_t *count, uint32_t *ttl)
{
    *count = 0;
    *ttl   = TTL_MAX;

    if(length < HEADER || net_get16(m) != id || !(m[2] & 0x80)) return -1;

    unsigned questions = net_get16(m + 4), answers = net_get16(m + 6);
    size_t   at = HEADER;

    for(unsigned q = 0; q < questions; q++)
    {
        if((at = skip_name(m, length, at)) == 0 || at + 4 > length) return -1;

        at += 4;
    }

    // CNAMEs come before their targets' A records: the A records are what count.
    for(unsigned a = 0; a < answers; a++)
    {
        if((at = skip_name(m, length, at)) == 0 || at + 10 > length) return -1;

        uint16_t type = net_get16(m + at), class_ = net_get16(m + at + 2), size = net_get16(m + at + 8);
        uint32_t life = net_get32(m + at + 4);

        at += 10;

        if(at + size > length) return -1;

        if(type == TYPE_A && class_ == CLASS_IN && size == 4 && *count < NET_DNS_ADDRESSES)
        {
            addresses[(*count)++] = net_get32(m + at);

            if(life < *ttl) *ttl = life;
        }

        at += size;
    }

    return m[3] & 15;
}

static net_dns_cached *cache_find(net_stack *s, net_dns *d, const char *name)
{
    for(int i = 0; i < NET_DNS_CACHE; i++)
        if(d->cache[i].name[0] && !base_strcasecmp(d->cache[i].name, name))
        {
            if(now(s) < d->cache[i].expires) return &d->cache[i];

            d->cache[i].name[0] = '\0';
        }

    return NULL;
}

static void cache_add(net_stack *s, net_dns *d, const char *name, uint32_t address, uint32_t ttl)
{
    net_dns_cached *slot = &d->cache[0];

    for(int i = 0; i < NET_DNS_CACHE; i++)
    {
        net_dns_cached *c = &d->cache[i];

        if(!c->name[0] || !base_strcasecmp(c->name, name))
        {
            slot = c;
            break;
        }

        if(c->expires < slot->expires) slot = c;
    }

    base_strlcpy(slot->name, name, sizeof(slot->name));
    slot->address = address;
    slot->expires = now(s) + (uint64_t)(ttl > TTL_MAX ? TTL_MAX : ttl) * 1000;
}

static void finish(net_stack *s, net_dns *d, net_dns_state state)
{
    if(d->port) net_udp_unbind(s, d->port);

    d->port  = 0;
    d->state = state;
}

static void send_query(net_stack *s, net_dns *d)
{
    uint8_t m[MESSAGE];
    size_t  length = net_dns_query(m, sizeof(m), d->id, d->query);

    // A server that cannot be reached is not asked again.
    while(d->unreachable >> (d->attempt % d->server_count) & 1) d->attempt++;

    uint32_t server = d->servers[d->attempt % d->server_count];

    d->attempt++;
    d->next = now(s) + NET_DNS_TRY_MS;
    net_udp_send(s, -1, 0, d->port, server, NET_DNS_PORT, m, length);
}

static void dns_input(net_stack *s, void *context, const net_udp_datagram *datagram)
{
    net_dns *d = context;

    if(d->state != DNS_PENDING || datagram->source_port != NET_DNS_PORT) return;

    bool from_server = false;

    for(int i = 0; i < d->server_count; i++) from_server |= datagram->source == d->servers[i];

    uint8_t  count;
    uint32_t ttl;
    int      rcode = net_dns_answers(datagram->data, datagram->length, d->id, d->addresses, &count, &ttl);

    if(!from_server || rcode < 0) return;

    // A server that fails or refuses is not the last word: the next one is asked.
    if(rcode == 2 || rcode == 5) return;

    d->address_count = count;

    if(rcode == 0 && count)
    {
        cache_add(s, d, d->name, d->addresses[0], ttl);
        finish(s, d, DNS_DONE);
    }
    else
        finish(s, d, DNS_NOT_FOUND);
}

/**
 * An ICMP error about a query (RFC 1122, 4.1.3.3): its server, or its port, cannot be reached, so that server is not
 * asked again in this lookup, the next one is asked at once, and the lookup fails at once when none is left.
 */
static void dns_error(net_stack *s, void *context, const net_icmp_error *error)
{
    net_dns *d = context;

    if(d->state != DNS_PENDING || error->destination_port != NET_DNS_PORT ||
       (error->type == NET_ICMP_UNREACHABLE && error->code == NET_ICMP_NEEDS_FRAGMENTING))
        return;

    uint8_t before = d->unreachable;

    for(int i = 0; i < d->server_count; i++)
        if(d->servers[i] == error->destination) d->unreachable |= (uint8_t)(1u << i);

    if(d->unreachable == before) return;

    // When the server asked last cannot be reached, the next one is asked at once.
    if(d->unreachable == (1u << d->server_count) - 1)
        finish(s, d, DNS_FAILED);
    else if(d->unreachable >> ((d->attempt - 1) % d->server_count) & 1)
        send_query(s, d);
}

net_dns_state net_dns_lookup(net_stack *s, net_dns *d, const char *name, const uint32_t *servers, uint8_t server_count,
                             const char *domain)
{
    net_dns_cancel(s, d);
    d->address_count = 0;
    base_strlcpy(d->name, name, sizeof(d->name));

    uint32_t address;

    if(net_parse_ipv4(name, base_strlen(name), &address))
    {
        d->addresses[0]  = address;
        d->address_count = 1;
        return d->state  = DNS_DONE;
    }

    // "localhost" is this computer, and no server is asked for it (RFC 6761, 6.3).
    if(!base_strcasecmp(name, "localhost"))
    {
        d->addresses[0]  = NET_IPV4_LOOPBACK;
        d->address_count = 1;
        return d->state  = DNS_DONE;
    }

    net_dns_cached *cached = cache_find(s, d, name);

    if(cached)
    {
        d->addresses[0]  = cached->address;
        d->address_count = 1;
        return d->state  = DNS_DONE;
    }

    base_strlcpy(d->query, name, sizeof(d->query));

    if(domain && domain[0] && !base_strchr(name, '.'))
    {
        base_strlcat(d->query, ".", sizeof(d->query));
        base_strlcat(d->query, domain, sizeof(d->query));
    }

    uint8_t probe[MESSAGE];

    if(!net_dns_query(probe, sizeof(probe), 1, d->query)) return d->state = DNS_NOT_FOUND;

    d->server_count = 0;

    for(uint8_t i = 0; i < server_count && i < NET_DNS_SERVERS; i++)
        if(servers[i]) d->servers[d->server_count++] = servers[i];

    if(!d->server_count || (d->port = net_udp_bind(s, 0, dns_input, d)) == 0) return d->state = DNS_FAILED;

    net_udp_set_error_handler(s, d->port, dns_error);
    d->id          = (uint16_t)(now(s) * 2654435761u >> 7) ^ d->port;
    d->attempt     = 0;
    d->unreachable = 0;
    d->state       = DNS_PENDING;
    send_query(s, d);
    return d->state;
}

void net_dns_tick(net_stack *s, net_dns *d)
{
    if(d->state != DNS_PENDING || now(s) < d->next) return;

    if(d->attempt >= d->server_count * NET_DNS_ROUNDS)
        finish(s, d, DNS_FAILED);
    else
        send_query(s, d);
}

void net_dns_cancel(net_stack *s, net_dns *d)
{
    if(d->state == DNS_PENDING) finish(s, d, DNS_IDLE);
}