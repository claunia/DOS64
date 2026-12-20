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
 * @file dhcp.c
 * @brief The DHCP client (RFC 2131, RFC 2132), one per interface.
 *
 * Replies are asked to be broadcast, as the interface takes no unicast to an address it does not have yet. Messages
 * are sent again after 4, 8, 16, 32 and 64 seconds, and REQUESTING goes back to SELECTING after four tries.
 */

#include <base/string.h>
#include <net/dhcp.h>

#define FIXED       236  ///< The message before its options.
#define MAGIC       0x63825363
#define MESSAGE_MAX 548  ///< 576 bytes with the IPv4 and UDP headers.

#define BOOTREQUEST 1
#define BOOTREPLY   2

#define OPTION_PAD        0
#define OPTION_NETMASK    1
#define OPTION_ROUTER     3
#define OPTION_DNS        6
#define OPTION_HOST_NAME  12
#define OPTION_DOMAIN     15
#define OPTION_NTP        42
#define OPTION_REQUESTED  50
#define OPTION_LEASE      51
#define OPTION_OVERLOAD   52
#define OPTION_TYPE       53
#define OPTION_SERVER     54
#define OPTION_PARAMETERS 55
#define OPTION_MAX_SIZE   57
#define OPTION_T1         58
#define OPTION_T2         59
#define OPTION_CLIENT_ID  61
#define OPTION_END        255

#define DISCOVER 1
#define OFFER    2
#define REQUEST  3
#define DECLINE  4
#define ACK      5
#define NAK      6
#define RELEASE  7

#define FOREVER 0xFFFFFFFFu

static uint64_t now(net_stack *s) { return s->platform.milliseconds(s->platform.context); }

static uint64_t seconds_ms(uint32_t seconds) { return (uint64_t)seconds * 1000; }

/** Builds a message of @p type into @p m: its length. */
static size_t build(net_stack *s, net_dhcp *d, uint8_t *m, uint8_t type, uint32_t ciaddr, bool request_options)
{
    const net_interface *i = &s->interfaces[d->slot];

    base_memset(m, 0, FIXED + 4);
    m[0] = BOOTREQUEST;
    m[1] = 1;  // Ethernet,
    m[2] = 6;
    net_put32(m + 4, d->xid);
    net_put16(m + 8, (uint16_t)((now(s) - d->start) / 1000));
    net_put16(m + 10, ciaddr ? 0 : 0x8000);  // Broadcast replies while there is no address.
    net_put32(m + 12, ciaddr);
    base_memcpy(m + 28, i->mac, 6);
    net_put32(m + FIXED, MAGIC);

    uint8_t *o = m + FIXED + 4;

    *o++ = OPTION_TYPE;
    *o++ = 1;
    *o++ = type;

    *o++ = OPTION_CLIENT_ID;
    *o++ = 7;
    *o++ = 1;
    base_memcpy(o, i->mac, 6);
    o += 6;

    if(request_options)
    {
        *o++ = OPTION_REQUESTED;
        *o++ = 4;
        net_put32(o, d->offered);
        o += 4;
        *o++ = OPTION_SERVER;
        *o++ = 4;
        net_put32(o, d->server);
        o += 4;
    }

    if(type != RELEASE)
    {
        size_t name = base_strlen(d->host_name);

        if(name)
        {
            *o++ = OPTION_HOST_NAME;
            *o++ = (uint8_t)name;
            base_memcpy(o, d->host_name, name);
            o += name;
        }

        static const uint8_t wanted[] = {OPTION_NETMASK, OPTION_ROUTER, OPTION_DNS, OPTION_DOMAIN,
                                         OPTION_NTP,     OPTION_LEASE,  OPTION_T1,  OPTION_T2};

        *o++ = OPTION_PARAMETERS;
        *o++ = sizeof(wanted);
        base_memcpy(o, wanted, sizeof(wanted));
        o += sizeof(wanted);

        *o++ = OPTION_MAX_SIZE;
        *o++ = 2;
        net_put16(o, MESSAGE_MAX + 28);
        o += 2;
    }

    *o++ = OPTION_END;

    // Some servers want the whole BOOTP size.
    size_t length = (size_t)(o - m);

    if(length < 300)
    {
        base_memset(o, 0, 300 - length);
        length = 300;
    }

    return length;
}

static void send_message(net_stack *s, net_dhcp *d, uint8_t type)
{
    uint8_t  m[MESSAGE_MAX];
    size_t   length;
    uint32_t to = NET_IPV4_BROADCAST;

    switch(d->state)
    {
        case DHCP_SELECTING:
            length = build(s, d, m, DISCOVER, 0, false);
            break;
        case DHCP_REQUESTING:
            length = build(s, d, m, REQUEST, 0, true);
            break;
        case DHCP_RENEWING:
            length = build(s, d, m, type ? type : REQUEST, d->address, false);
            to     = d->server;
            break;
        default:
            length = build(s, d, m, type ? type : REQUEST, d->address, false);
            break;
    }

    if(type == RELEASE) to = d->server;

    net_udp_send(s, d->slot, 0, NET_DHCP_CLIENT_PORT, to, NET_DHCP_SERVER_PORT, m, length);
}

/** Sends the state's message now, and plans the next try. */
static void transmit(net_stack *s, net_dhcp *d)
{
    uint32_t wait = 4000u << (d->tries < 4 ? d->tries : 4);

    send_message(s, d, 0);
    d->tries++;
    d->next = now(s) + wait;
}

static void lose_address(net_stack *s, net_dhcp *d)
{
    if(!d->address) return;

    d->address = 0;
    net_interface_set_ipv4(s, d->slot, 0, 0, 0);

    if(d->changed) d->changed(d->context, d);
}

static void restart(net_stack *s, net_dhcp *d)
{
    lose_address(s, d);
    d->state = DHCP_SELECTING;
    d->xid   = d->xid * 1103515245u + 12345u;
    d->tries = 0;
    d->start = now(s);
    transmit(s, d);
}

typedef struct
{
    uint8_t     type;
    uint32_t    server, netmask, router, lease, t1, t2;
    uint32_t    dns[3];
    uint8_t     dns_count;
    uint32_t    ntp[3];
    uint8_t     ntp_count;
    const char *domain;
    uint8_t     domain_length;
} options;

/** Reads the options from @p o, @p length bytes; false when they are malformed. */
static bool read_options(const uint8_t *o, size_t length, options *out)
{
    size_t at = 0;

    while(at < length)
    {
        uint8_t code = o[at++];

        if(code == OPTION_PAD) continue;

        if(code == OPTION_END) return true;

        if(at >= length) return false;

        uint8_t size = o[at++];

        if(at + size > length) return false;

        const uint8_t *v = o + at;

        switch(code)
        {
            case OPTION_TYPE:
                if(size == 1) out->type = v[0];
                break;
            case OPTION_SERVER:
                if(size == 4) out->server = net_get32(v);
                break;
            case OPTION_NETMASK:
                if(size == 4) out->netmask = net_get32(v);
                break;
            case OPTION_ROUTER:
                if(size >= 4) out->router = net_get32(v);
                break;
            case OPTION_LEASE:
                if(size == 4) out->lease = net_get32(v);
                break;
            case OPTION_T1:
                if(size == 4) out->t1 = net_get32(v);
                break;
            case OPTION_T2:
                if(size == 4) out->t2 = net_get32(v);
                break;
            case OPTION_DNS:
                for(unsigned n = 0; n + 4 <= size && out->dns_count < 3; n += 4)
                    out->dns[out->dns_count++] = net_get32(v + n);
                break;
            case OPTION_NTP:
                for(unsigned n = 0; n + 4 <= size && out->ntp_count < 3; n += 4)
                    out->ntp[out->ntp_count++] = net_get32(v + n);
                break;
            case OPTION_DOMAIN:
                out->domain        = (const char *)v;
                out->domain_length = size;
                break;
            default:
                break;
        }

        at += size;
    }

    return true;
}

static void bind_lease(net_stack *s, net_dhcp *d, uint32_t address, const options *o)
{
    bool changed = address != d->address || o->netmask != d->netmask || o->router != d->router;

    d->address   = address;
    d->netmask   = o->netmask ? o->netmask : net_class_netmask(address);
    d->router    = o->router;
    d->server    = o->server ? o->server : d->server;
    d->lease     = o->lease ? o->lease : 3600;
    d->t1        = o->t1 ? o->t1 : (d->lease == FOREVER ? FOREVER : d->lease / 2);
    d->t2        = o->t2 ? o->t2 : (d->lease == FOREVER ? FOREVER : (uint32_t)((uint64_t)d->lease * 7 / 8));
    d->dns_count = o->dns_count;

    for(int n = 0; n < 3; n++) d->dns[n] = n < o->dns_count ? o->dns[n] : 0;

    d->ntp_count = o->ntp_count;

    for(int n = 0; n < 3; n++) d->ntp[n] = n < o->ntp_count ? o->ntp[n] : 0;

    d->domain[0] = '\0';

    if(o->domain && o->domain_length < NET_DHCP_TEXT)
    {
        base_memcpy(d->domain, o->domain, o->domain_length);
        d->domain[o->domain_length] = '\0';
    }

    d->state    = DHCP_BOUND;
    d->bound_at = now(s);
    d->tries    = 0;

    if(changed) net_interface_set_ipv4(s, d->slot, d->address, d->netmask, d->router);

    if(d->changed) d->changed(d->context, d);
}

static void dhcp_input(net_stack *s, void *context, const net_udp_datagram *datagram)
{
    (void)context;

    const uint8_t *m = datagram->data;

    if(datagram->length < FIXED + 4 || m[0] != BOOTREPLY || net_get32(m + FIXED) != MAGIC) return;

    net_dhcp *d = NULL;

    for(int i = 0; i < NET_MAX_INTERFACES && !d; i++)
        if(s->dhcp[i] && s->dhcp[i]->state != DHCP_OFF && s->dhcp[i]->xid == net_get32(m + 4) &&
           !base_memcmp(m + 28, s->interfaces[s->dhcp[i]->slot].mac, 6))
            d = s->dhcp[i];

    options o = {0};

    if(!d || !read_options(m + FIXED + 4, datagram->length - FIXED - 4, &o)) return;

    uint32_t yiaddr = net_get32(m + 16);

    switch(o.type)
    {
        case OFFER:
            if(d->state != DHCP_SELECTING || !yiaddr || !o.server) return;

            d->offered = yiaddr;
            d->server  = o.server;
            d->state   = DHCP_REQUESTING;
            d->tries   = 0;
            transmit(s, d);
            break;

        case ACK:
            if(d->state == DHCP_SELECTING || d->state == DHCP_BOUND || !yiaddr) return;

            bind_lease(s, d, yiaddr, &o);
            break;

        case NAK:
            if(d->state == DHCP_SELECTING || d->state == DHCP_BOUND) return;

            restart(s, d);
            break;

        default:
            break;
    }
}

void net_dhcp_start(net_stack *s, net_dhcp *d, int slot, const char *host_name, net_dhcp_changed changed, void *context)
{
    if(slot < 0 || slot >= NET_MAX_INTERFACES || !s->interfaces[slot].used) return;

    const uint8_t *mac = s->interfaces[slot].mac;

    base_memset(d, 0, sizeof(*d));
    d->slot    = slot;
    d->changed = changed;
    d->context = context;
    d->xid     = net_get32(mac + 2) ^ (uint32_t)now(s) * 2654435761u;

    if(host_name) base_strlcpy(d->host_name, host_name, sizeof(d->host_name));

    s->dhcp[slot] = d;

    // Port 68 is shared by every interface's client.
    net_udp_bind(s, NET_DHCP_CLIENT_PORT, dhcp_input, NULL);
    restart(s, d);
}

void net_dhcp_stop(net_stack *s, net_dhcp *d)
{
    if(d->state == DHCP_OFF) return;

    if(d->address && d->server) send_message(s, d, RELEASE);

    lose_address(s, d);
    d->state         = DHCP_OFF;
    s->dhcp[d->slot] = NULL;

    bool others = false;

    for(int i = 0; i < NET_MAX_INTERFACES; i++) others |= s->dhcp[i] != NULL;

    if(!others) net_udp_unbind(s, NET_DHCP_CLIENT_PORT);
}

void net_dhcp_tick(net_stack *s, net_dhcp *d)
{
    uint64_t t = now(s);

    switch(d->state)
    {
        case DHCP_OFF:
            break;

        case DHCP_SELECTING:
            if(t >= d->next) transmit(s, d);
            break;

        case DHCP_REQUESTING:
            if(t < d->next) break;

            if(d->tries >= 4)
                restart(s, d);
            else
                transmit(s, d);

            break;

        case DHCP_BOUND:
        case DHCP_RENEWING:
        case DHCP_REBINDING:
        {
            if(d->lease == FOREVER) break;

            uint64_t since = t - d->bound_at;

            if(since >= seconds_ms(d->lease))
            {
                restart(s, d);
                break;
            }

            net_dhcp_state wanted = since >= seconds_ms(d->t2)   ? DHCP_REBINDING
                                    : since >= seconds_ms(d->t1) ? DHCP_RENEWING
                                                                 : DHCP_BOUND;

            if(wanted != d->state)
            {
                d->state = wanted;
                d->tries = 0;
                d->start = t;
                d->next  = t;
            }

            // Again every minute, at most, while the lease lasts.
            if(d->state != DHCP_BOUND && t >= d->next)
            {
                send_message(s, d, 0);
                d->tries++;
                d->next = t + 60000;
            }

            break;
        }
    }
}