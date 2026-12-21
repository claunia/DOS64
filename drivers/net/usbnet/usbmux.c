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
 * @file usbmux.c
 * @brief usbmux: an iPhone's packets, its version handshake and the TCP-like connections to its services.
 */

#include "usbmux.h"

#define copy(to, from, n) __builtin_memcpy(to, from, n)
#define zero(to, n)       __builtin_memset(to, 0, n)
#define move(to, from, n) __builtin_memmove(to, from, n)

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | p[2] << 8 | p[3]; }

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/** The header's size, in both directions: 16 bytes once both sides speak version 2. */
static uint32_t header_size(const usbmux *m) { return m->version >= 2 ? USBMUX_HEADER_V2 : USBMUX_HEADER_V1; }

/** Sends @p length bytes of payload, already in m->out after the header, as a packet of @p protocol. */
static bool send_packet(usbmux *m, uint32_t protocol, uint32_t length)
{
    uint32_t header = header_size(m);

    put32(m->out, protocol);
    put32(m->out + 4, header + length);

    if(header == USBMUX_HEADER_V2)
    {
        put32(m->out + 8, USBMUX_MAGIC);
        put16(m->out + 12, m->tx_seq++);
        put16(m->out + 14, m->rx_seq);
    }

    if(m->host.send(m->host.context, m->out, header + length)) return true;

    m->state = USBMUX_FAILED;
    return false;
}

/** Where a packet's payload starts in m->out. */
static uint8_t *payload(usbmux *m) { return m->out + header_size(m); }

/** Sends a TCP packet of @p c with @p flags, and @p length bytes of data already after its TCP header. */
static bool send_tcp(usbmux_connection *c, uint8_t flags, uint32_t length)
{
    uint8_t *t = payload(c->mux);

    put16(t, c->port);
    put16(t + 2, c->device_port);
    put32(t + 4, c->tx_seq);
    put32(t + 8, c->tx_ack);
    t[12] = 5 << 4;  // 20 bytes, no options.
    t[13] = flags;
    put16(t + 14, (uint16_t)(USBMUX_WINDOW >> 8));
    put16(t + 16, 0);  // No checksum: USB carries it.
    put16(t + 18, 0);
    return send_packet(c->mux, USBMUX_PROTOCOL_TCP, USBMUX_TCP + length);
}

static void free_connection(usbmux_connection *c)
{
    usbmux *m = c->mux;

    zero(c, sizeof(*c));
    c->mux = m;
}

bool usbmux_start(usbmux *m, const usbmux_host *host)
{
    zero(m, offsetof(usbmux, in));
    m->host      = *host;
    m->next_port = 1;

    for(int i = 0; i < USBMUX_CONNECTIONS; i++) m->connections[i].mux = m;

    // Version 2.0, and 4 bytes of padding, under the first version's header.
    uint8_t *v = payload(m);

    put32(v, 2);
    put32(v + 4, 0);
    put32(v + 8, 0);
    m->state = USBMUX_HANDSHAKE;
    return send_packet(m, USBMUX_PROTOCOL_VERSION, 12);
}

static void version_input(usbmux *m, const uint8_t *data, uint32_t length)
{
    if(m->state != USBMUX_HANDSHAKE) return;

    uint32_t major = length >= 4 ? get32(data) : 0;

    if(major != 1 && major != 2)
    {
        m->state = USBMUX_FAILED;

        if(m->host.ready) m->host.ready(m->host.context, 0);

        return;
    }

    m->version = (int)major;

    // Version 2's numbering starts with SETUP, which carries 07.
    if(major == 2)
    {
        m->tx_seq     = 0;
        m->rx_seq     = 0xFFFF;
        payload(m)[0] = 0x07;

        if(!send_packet(m, USBMUX_PROTOCOL_SETUP, 1))
        {
            if(m->host.ready) m->host.ready(m->host.context, 0);

            return;
        }
    }

    m->state = USBMUX_ACTIVE;

    if(m->host.ready) m->host.ready(m->host.context, m->version);
}

static usbmux_connection *find_connection(usbmux *m, uint16_t port, uint16_t device_port)
{
    for(int i = 0; i < USBMUX_CONNECTIONS; i++)
    {
        usbmux_connection *c = &m->connections[i];

        if(c->state != USBMUX_FREE && c->port == port && c->device_port == device_port) return c;
    }

    return NULL;
}

/** Answers a packet of no connection with RST, as its sender expects. */
static void refuse(usbmux *m, uint16_t port, uint16_t device_port, uint32_t seq)
{
    usbmux_connection none = {m, USBMUX_CONNECTED, port, device_port, 0, seq, 0, 0, {0}};

    send_tcp(&none, USBMUX_RST, 0);
}

static void tcp_input(usbmux *m, const uint8_t *data, uint32_t length)
{
    if(length < USBMUX_TCP) return;

    // The iPhone's source is the host's destination.
    uint16_t device_port = get16(data), port = get16(data + 2);
    uint32_t seq = get32(data + 4), ack = get32(data + 8);
    uint32_t offset = (uint32_t)(data[12] >> 4) * 4;
    uint8_t  flags  = data[13];
    uint32_t window = (uint32_t)get16(data + 14) << 8;

    if(offset < USBMUX_TCP || offset > length) return;

    usbmux_connection *c = find_connection(m, port, device_port);

    if(!c)
    {
        if(!(flags & USBMUX_RST)) refuse(m, port, device_port, seq);

        return;
    }

    usbmux_handler h = c->handler;

    if(c->state == USBMUX_CONNECTING)
    {
        if(flags != (USBMUX_SYN | USBMUX_ACK))
        {
            free_connection(c);

            if(h.connected) h.connected(h.context, c, false);

            return;
        }

        c->tx_seq++;
        c->tx_ack    = seq + 1;
        c->rx_ack    = ack;
        c->rx_window = window;
        c->state     = USBMUX_CONNECTED;

        if(!send_tcp(c, USBMUX_ACK, 0)) return;

        if(h.connected) h.connected(h.context, c, true);

        return;
    }

    // ACK alone carries data; anything else, FIN and RST among them, ends the connection.
    if(flags != USBMUX_ACK)
    {
        if(!(flags & USBMUX_RST)) send_tcp(c, USBMUX_RST, 0);

        free_connection(c);

        if(h.closed) h.closed(h.context, c);

        return;
    }

    bool more = ack != c->rx_ack || window != c->rx_window;

    c->rx_ack    = ack;
    c->rx_window = window;

    uint32_t n = length - offset;

    if(n)
    {
        c->tx_ack = seq + n;

        // At once: the iPhone waits for it.
        if(!send_tcp(c, USBMUX_ACK, 0)) return;

        if(h.received) h.received(h.context, c, data + offset, n);
    }

    if(more && c->state == USBMUX_CONNECTED && h.writable) h.writable(h.context, c);
}

static void packet_input(usbmux *m, const uint8_t *packet, uint32_t length)
{
    uint32_t header = header_size(m), protocol = get32(packet);

    // The iPhone's magic is its own, FACEFACE as the host's is FEEDFACE: it is not checked.
    if(header == USBMUX_HEADER_V2) m->rx_seq = get16(packet + 14);

    const uint8_t *data = packet + header;
    uint32_t       n    = length - header;

    switch(protocol)
    {
        case USBMUX_PROTOCOL_VERSION:
            version_input(m, data, n);
            break;
        case USBMUX_PROTOCOL_CONTROL:
            if(n && m->host.message) m->host.message(m->host.context, data[0], (const char *)data + 1, n - 1);

            break;
        case USBMUX_PROTOCOL_TCP:
            if(m->state == USBMUX_ACTIVE) tcp_input(m, data, n);

            break;
        default:
            break;
    }
}

void usbmux_input(usbmux *m, const uint8_t *data, uint32_t length)
{
    while(length)
    {
        uint32_t take = length;

        if(m->pending + take > sizeof(m->in)) take = (uint32_t)sizeof(m->in) - m->pending;

        copy(m->in + m->pending, data, take);
        m->pending += take;
        data += take;
        length -= take;

        // Every whole packet gathered.
        for(;;)
        {
            uint32_t header = header_size(m);

            if(m->pending < USBMUX_HEADER_V1) break;

            uint32_t size = get32(m->in + 4);

            // A length no packet has: the transfer is dropped, and the next one starts afresh.
            if(size < header || size > sizeof(m->in))
            {
                m->pending = 0;
                return;
            }

            if(m->pending < size) break;

            packet_input(m, m->in, size);

            m->pending -= size;
            move(m->in, m->in + size, m->pending);
        }

        if(take == 0) break;
    }
}

usbmux_connection *usbmux_connect(usbmux *m, uint16_t port, const usbmux_handler *handler)
{
    if(m->state != USBMUX_ACTIVE) return NULL;

    usbmux_connection *c = NULL;

    for(int i = 0; i < USBMUX_CONNECTIONS && !c; i++)
        if(m->connections[i].state == USBMUX_FREE) c = &m->connections[i];

    if(!c) return NULL;

    // The next port of the host's that no connection has.
    uint16_t own = m->next_port;

    for(int tries = 0; tries < 65535; tries++)
    {
        bool used = false;

        for(int i = 0; i < USBMUX_CONNECTIONS; i++)
            used |= m->connections[i].state != USBMUX_FREE && m->connections[i].port == own;

        if(!used) break;

        own = own == 65535 ? 1 : own + 1;
    }

    m->next_port = own == 65535 ? 1 : own + 1;

    c->state       = USBMUX_CONNECTING;
    c->port        = own;
    c->device_port = port;
    c->tx_seq      = 0;
    c->tx_ack      = 0;
    c->rx_ack      = 0;
    c->rx_window   = 0;
    c->handler     = *handler;

    if(send_tcp(c, USBMUX_SYN, 0)) return c;

    free_connection(c);
    return NULL;
}

int32_t usbmux_send(usbmux_connection *c, const uint8_t *data, uint32_t length)
{
    if(c->state != USBMUX_CONNECTED) return -1;

    uint32_t sent = 0;

    while(sent < length)
    {
        uint32_t flight = c->tx_seq - c->rx_ack;
        uint32_t room   = c->rx_window > flight ? c->rx_window - flight : 0;
        uint32_t n      = length - sent;

        if(n > room) n = room;

        if(n > USBMUX_PAYLOAD) n = USBMUX_PAYLOAD;

        if(!n) break;

        copy(payload(c->mux) + USBMUX_TCP, data + sent, n);

        if(!send_tcp(c, USBMUX_ACK, n)) return -1;

        c->tx_seq += n;
        sent += n;
    }

    return (int32_t)sent;
}

void usbmux_close(usbmux_connection *c)
{
    if(c->state == USBMUX_FREE) return;

    send_tcp(c, USBMUX_RST, 0);
    free_connection(c);
}

void usbmux_stop(usbmux *m)
{
    for(int i = 0; i < USBMUX_CONNECTIONS; i++) free_connection(&m->connections[i]);

    m->state   = USBMUX_IDLE;
    m->pending = 0;
}