// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026-2027 Natalia Portillo.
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
 * @file tcp.c
 * @brief TCP (RFC 793, RFC 1122, RFC 5681, RFC 6298): connections, listeners, retransmission and congestion control.
 *
 * Both buffers are rings of NET_TCP_BUFFER bytes, with windows scaled to say all of it (RFC 7323). The receiver keeps
 * what comes after a gap and tells it with SACK (RFC 2018); it acknowledges every second segment that comes in order.
 * The sender reads the peer's SACK blocks into a scoreboard (tcp_sack.c) and recovers from losses as RFC 6675 says,
 * sending again only what they leave out, as far as the pipe leaves room in the congestion window; with a peer without
 * SACK it recovers as NewReno does (RFC 6582), sending the next hole at each partial ACK. Limited Transmit (RFC 3042)
 * sends new data on the first duplicate ACKs. Timestamps are not sent: the round trip is timed a segment at a time.
 */

#include <base/string.h>
#include <net/stack.h>

#include "tcp_sack.h"

#define FIN 0x01
#define SYN 0x02
#define RST 0x04
#define PSH 0x08
#define ACK 0x10

#define RTO_INITIAL     1000
#define RTO_MIN         200
#define RTO_MAX         60000
#define RETRIES         8
#define SYN_RETRIES     5
#define TIME_WAIT_MS    10000  ///< 2 MSL, short: a DOS machine does not reuse ports quickly.
#define EPHEMERAL_FIRST 49152

static uint64_t now(net_stack *s) { return s->platform.milliseconds(s->platform.context); }

static bool seq_lt(uint32_t a, uint32_t b) { return (int32_t)(a - b) < 0; }

static bool seq_le(uint32_t a, uint32_t b) { return (int32_t)(a - b) <= 0; }

static bool seq_gt(uint32_t a, uint32_t b) { return (int32_t)(a - b) > 0; }

static bool seq_ge(uint32_t a, uint32_t b) { return (int32_t)(a - b) >= 0; }

static uint32_t receive_free(const net_tcp_conn *c) { return NET_TCP_BUFFER - c->receive_length; }

/** The window to advertise, in bytes: what the window field can say of the room, at the connection's scale. */
static uint32_t window(const net_tcp_conn *c)
{
    uint32_t w = receive_free(c), most = 65535u << c->rcv_scale;

    if(w > most) w = most;

    return w >> c->rcv_scale << c->rcv_scale;
}

/** Copies @p size bytes at @p offset of a ring of NET_TCP_BUFFER bytes that starts at @p head out of it. */
static void ring_read(const uint8_t *ring, uint32_t head, uint32_t offset, uint8_t *out, size_t size)
{
    uint32_t at    = (head + offset) % NET_TCP_BUFFER;
    size_t   first = NET_TCP_BUFFER - at < size ? NET_TCP_BUFFER - at : size;

    base_memcpy(out, ring + at, first);
    base_memcpy(out + first, ring, size - first);
}

/** Copies @p size bytes into such a ring, at @p offset. */
static void ring_write(uint8_t *ring, uint32_t head, uint32_t offset, const uint8_t *in, size_t size)
{
    uint32_t at    = (head + offset) % NET_TCP_BUFFER;
    size_t   first = NET_TCP_BUFFER - at < size ? NET_TCP_BUFFER - at : size;

    base_memcpy(ring + at, in, first);
    base_memcpy(ring, in + first, size - first);
}

static uint16_t tcp_checksum(uint32_t source, uint32_t destination, const uint8_t *segment, size_t length)
{
    uint8_t pseudo[12];

    net_put32(pseudo, source);
    net_put32(pseudo + 4, destination);
    pseudo[8] = 0;
    pseudo[9] = NET_PROTOCOL_TCP;
    net_put16(pseudo + 10, (uint16_t)length);
    return net_checksum_finish(net_checksum_add(net_checksum_add(0, pseudo, sizeof(pseudo)), segment, length));
}

/** Sends a segment from @p local to @p remote. */
/**
 * Sends a segment. A SYN's options are its @p mss and, when @p scale is not negative, its window scale. The data is
 * @p data, or with @p ring the @p length bytes at @p offset of that connection's send buffer.
 */
static void send_built(net_stack *s, uint32_t local, uint16_t local_port, uint32_t remote, uint16_t remote_port,
                       uint32_t seq, uint32_t ack, uint8_t flags, uint16_t wnd, uint16_t mss, int scale, bool sack,
                       const net_tcp_conn *early, const net_tcp_conn *ring, uint32_t offset, const uint8_t *data,
                       size_t length)
{
    uint8_t *t      = s->scratch;
    unsigned blocks = early && !length ? early->early_count : 0;

    if(blocks > NET_TCP_SACK_BLOCKS) blocks = NET_TCP_SACK_BLOCKS;

    size_t header = NET_TCP_HEADER + (mss ? 4 : 0) + (mss && scale >= 0 ? 4 : 0) + (mss && sack ? 4 : 0) +
                    (blocks ? 4 + 8 * blocks : 0);

    if(header + length > sizeof(s->scratch)) return;

    net_put16(t, local_port);
    net_put16(t + 2, remote_port);
    net_put32(t + 4, seq);
    net_put32(t + 8, flags & ACK ? ack : 0);
    t[12] = (uint8_t)(header / 4 << 4);
    t[13] = flags;
    net_put16(t + 14, wnd);
    net_put16(t + 16, 0);
    net_put16(t + 18, 0);

    if(mss)
    {
        t[20] = 2;
        t[21] = 4;
        net_put16(t + 22, mss);

        uint8_t *o = t + 24;

        // RFC 7323: a NOP, then the window scale.
        if(scale >= 0)
        {
            o[0] = 1;
            o[1] = 3;
            o[2] = 3;
            o[3] = (uint8_t)scale;
            o += 4;
        }

        // RFC 2018: two NOPs, then selective acknowledgements permitted.
        if(sack)
        {
            o[0] = 1;
            o[1] = 1;
            o[2] = 4;
            o[3] = 2;
        }
    }

    // RFC 2018: two NOPs, then the runs that came after a gap, the one that last grew first.
    if(blocks)
    {
        uint8_t *o = t + NET_TCP_HEADER;

        o[0] = 1;
        o[1] = 1;
        o[2] = 5;
        o[3] = (uint8_t)(2 + 8 * blocks);

        for(unsigned i = 0; i < blocks; i++)
        {
            net_put32(o + 4 + 8 * i, early->early[i].start);
            net_put32(o + 8 + 8 * i, early->early[i].end);
        }
    }

    if(ring)
        ring_read(ring->send_buffer, ring->send_head, offset, t + header, length);
    else if(length)
        base_memcpy(t + header, data, length);

    net_put16(t + 16, tcp_checksum(local, remote, t, header + length));
    net_ipv4_send(s, -1, local, remote, NET_PROTOCOL_TCP, 0, t, header + length);
}

static void send_raw(net_stack *s, uint32_t local, uint16_t local_port, uint32_t remote, uint16_t remote_port,
                     uint32_t seq, uint32_t ack, uint8_t flags, uint16_t wnd, uint16_t mss, const uint8_t *data,
                     size_t length)
{
    send_built(s, local, local_port, remote, remote_port, seq, ack, flags, wnd, mss, -1, false, NULL, NULL, 0, data,
               length);
}

/** Sends a segment of the connection's, with the @p length bytes at @p offset of its send buffer. */
static void send_segment(net_stack *s, net_tcp_conn *c, uint32_t seq, uint8_t flags, uint32_t offset, size_t length)
{
    uint16_t mss   = 0;
    int      scale = -1;
    bool     sack  = false;
    uint16_t field;

    if(flags & SYN)
    {
        uint32_t next_hop;
        int      slot = net_route(s, c->remote, &next_hop);

        mss = (uint16_t)((slot >= 0 ? s->interfaces[slot].mtu : 1500) - NET_IPV4_HEADER - NET_TCP_HEADER);

        // The window scale is offered in a SYN, and answered in a SYN and ACK only when the peer's SYN had it. The
        // window of a segment with SYN is never scaled.
        if(c->state == TCP_SYN_SENT || c->scale_seen) scale = NET_TCP_WSCALE;

        // Selective acknowledgements are permitted the same way.
        sack = c->state == TCP_SYN_SENT || c->sack_seen;

        uint32_t room = receive_free(c);

        c->window_sent = room > 65535 ? 65535 : room;
        field          = (uint16_t)c->window_sent;
    }
    else
    {
        c->window_sent = window(c);
        field          = (uint16_t)(c->window_sent >> c->rcv_scale);
    }

    // Whatever goes acknowledges what has come.
    c->rcv_adv     = c->rcv_nxt + c->window_sent;
    c->ack_pending = 0;
    c->ack_at      = 0;
    send_built(s, c->local, c->local_port, c->remote, c->remote_port, seq, c->rcv_nxt, flags, field, mss, scale, sack,
               c->sack_seen && !(flags & SYN) ? c : NULL, length ? c : NULL, offset, NULL, length);
}

static void arm_rto(net_stack *s, net_tcp_conn *c)
{
    if(!c->rto_at) c->rto_at = now(s) + c->rto;
}

static uint32_t min32(uint32_t a, uint32_t b) { return a < b ? a : b; }

static uint32_t max32(uint32_t a, uint32_t b) { return a > b ? a : b; }

/**
 * Sends again the @p length bytes of sequence space from @p seq, which were sent before: data, and the FIN when its
 * place is among them. A segment sent again is not timed (Karn's rule, RFC 6298, 3).
 */
static void resend(net_stack *s, net_tcp_conn *c, uint32_t seq, uint32_t length)
{
    uint32_t data_end = c->send_base + c->send_length;
    uint32_t data     = seq_lt(seq, data_end) ? min32(length, data_end - seq) : 0;
    uint8_t  flags    = ACK;

    if(c->fin_sent && seq_le(seq, data_end) && seq_gt(seq + length, data_end)) flags |= FIN;

    if(!data && !(flags & FIN)) return;

    send_segment(s, c, seq, flags, seq - c->send_base, data);

    if(c->timing && seq_le(seq, c->timed_seq) && seq_lt(c->timed_seq, seq + length)) c->timing = false;

    arm_rto(s, c);
}

/** The slow start threshold after a loss (RFC 5681, equation 4): half of what is on its way, two segments at least. */
static uint32_t half_flight(const net_tcp_conn *c, uint32_t flight) { return max32(flight / 2, 2u * c->mss); }

static void release(net_stack *s, net_tcp_conn *c)
{
    if(s->platform.release)
    {
        if(c->send_buffer) s->platform.release(s->platform.context, c->send_buffer);

        if(c->receive_buffer) s->platform.release(s->platform.context, c->receive_buffer);
    }

    base_memset(c, 0, sizeof(*c));
}

/** Gives back a connection's buffers, which one that only waits out TIME-WAIT has no use for. */
static void release_buffers(net_stack *s, net_tcp_conn *c)
{
    if(!s->platform.release) return;

    if(c->send_buffer) s->platform.release(s->platform.context, c->send_buffer);

    if(c->receive_buffer) s->platform.release(s->platform.context, c->receive_buffer);

    c->send_buffer = c->receive_buffer = NULL;
    c->send_length = c->receive_length = 0;
}

/** Ends the connection with @p error; it is freed when the program has closed it, or when nobody owns it. */
static void drop(net_stack *s, net_tcp_conn *c, net_tcp_error error)
{
    c->state      = TCP_CLOSED;
    c->error      = error;
    c->rto_at     = 0;
    c->persist_at = 0;

    if(c->user_closed || (c->listener >= 0 && !c->accepted)) release(s, c);
}

static void send_reset(net_stack *s, net_tcp_conn *c)
{
    send_raw(s, c->local, c->local_port, c->remote, c->remote_port, c->snd_nxt, c->rcv_nxt, RST | ACK, 0, 0, NULL, 0);
    s->tcp_resets_sent++;
}

/** Sends what the window allows, the FIN after the data, and an ACK when @p ack is set and nothing else went. */
static void output(net_stack *s, net_tcp_conn *c, bool ack)
{
    if(c->state == TCP_SYN_SENT || c->state == TCP_SYN_RECEIVED)
    {
        if(c->snd_nxt == c->iss)
        {
            send_segment(s, c, c->iss, c->state == TCP_SYN_SENT ? SYN : SYN | ACK, 0, 0);
            c->snd_nxt = c->snd_max = c->iss + 1;
            arm_rto(s, c);
        }
        else if(ack && c->state == TCP_SYN_RECEIVED)
            send_segment(s, c, c->iss, SYN | ACK, 0, 0);

        return;
    }

    if(c->state != TCP_ESTABLISHED && c->state != TCP_CLOSE_WAIT && c->state != TCP_FIN_WAIT_1 &&
       c->state != TCP_CLOSING && c->state != TCP_LAST_ACK)
    {
        if(ack && c->state != TCP_CLOSED) send_segment(s, c, c->snd_nxt, ACK, 0, 0);

        return;
    }

    bool sent = false;

    for(;;)
    {
        uint32_t clip = c->snd_max;

        // Going back after a timeout, what the peer has told it holds is not sent again (RFC 6675, 5.1).
        if(c->sack_seen && seq_lt(c->snd_nxt, c->snd_max))
            c->snd_nxt = tcp_sack_unsacked(&c->sacked, c->snd_nxt, c->snd_max, &clip);

        uint32_t offset    = seq_gt(c->snd_nxt, c->send_base) ? c->snd_nxt - c->send_base : 0;
        uint32_t remaining = offset < c->send_length ? c->send_length - offset : 0;
        uint32_t sent_out  = c->snd_nxt - c->snd_una;
        uint32_t window    = c->snd_wnd > sent_out ? c->snd_wnd - sent_out : 0;

        // The congestion window counts what is on its way: not what the peer SACKed, going back after a timeout.
        uint32_t flight = sent_out - (c->sack_seen ? tcp_sack_below(&c->sacked, c->snd_nxt) : 0);
        uint32_t room   = min32(c->cwnd > flight ? c->cwnd - flight : 0, window);

        if(seq_lt(c->snd_nxt, c->snd_max) && remaining > clip - c->snd_nxt) remaining = clip - c->snd_nxt;

        if(c->recovering && c->sack_seen)
        {
            // RFC 6675, (C): while the congestion window has a segment's room beyond the pipe, NextSeg() says what
            // goes: a hole deemed lost, new data, a hole not deemed lost yet, or the rescue retransmission.
            uint32_t pipe = tcp_sack_pipe(&c->sacked, c->snd_una, c->snd_max, c->high_rxt, c->mss);
            uint32_t seq, length;

            if(pipe + c->mss > c->cwnd) break;

            tcp_next_rule rule = tcp_sack_next(&c->sacked, c->snd_una, c->snd_max, c->high_rxt, c->mss,
                                               remaining && window >= min32(remaining, c->mss),
                                               seq_gt(c->snd_una, c->rescue_end), &seq, &length);

            if(rule == TCP_NEXT_NONE) break;

            if(rule != TCP_NEXT_NEW)
            {
                resend(s, c, seq, length);

                // The rescue retransmission is once a recovery, and leaves HighRxt where it was.
                if(rule == TCP_NEXT_RESCUE)
                    c->rescue_end = c->recover;
                else if(seq_gt(seq + length, c->high_rxt))
                    c->high_rxt = seq + length;

                sent = true;
                continue;
            }

            room = min32(window, c->mss);
        }
        else if(c->dupacks && !c->recovering && c->snd_nxt == c->snd_max)
        {
            // Limited Transmit (RFC 3042; RFC 6675, 5, step 3): new data for each of the first duplicate ACKs, as
            // far as the pipe leaves room in the congestion window with SACK, two segments past it without. Not
            // while going back after a timeout, which the congestion window alone paces.
            uint32_t pipe =
                c->sack_seen ? tcp_sack_pipe(&c->sacked, c->snd_una, c->snd_max, c->snd_una, c->mss) : flight;
            uint32_t allow = c->sack_seen ? c->cwnd : c->cwnd + min32(c->dupacks, NET_TCP_DUPTHRESH - 1) * c->mss;

            room = min32(allow > pipe ? allow - pipe : 0, window);
        }

        if(remaining == 0) break;

        if(room == 0)
        {
            // A closed window is probed now and then, as the update that opens it may be lost.
            if(c->snd_wnd == 0 && sent_out == 0 && !c->persist_at) c->persist_at = now(s) + c->rto;

            break;
        }

        uint32_t size = remaining;

        if(size > c->mss) size = c->mss;

        if(size > room) size = room;

        // RFC 1122, 4.2.3.4: no piece of a segment while others are on their way; the room for a whole one comes
        // with their acknowledgement.
        if(size < c->mss && size < remaining && flight) break;

        send_segment(s, c, c->snd_nxt, ACK | (size == remaining ? PSH : 0), offset, size);

        if(c->dupacks && !c->recovering && c->snd_nxt == c->snd_max) c->limited += size;

        // Only what goes for the first time is timed (Karn's rule).
        if(!c->timing && c->snd_nxt == c->snd_max)
        {
            c->timing    = true;
            c->timed_seq = c->snd_nxt;
            c->timed_at  = now(s);
        }

        c->snd_nxt += size;

        if(seq_gt(c->snd_nxt, c->snd_max)) c->snd_max = c->snd_nxt;

        arm_rto(s, c);
        sent = true;
    }

    // The FIN follows the last byte, once all of it has gone.
    if(c->fin_queued && c->snd_nxt == c->send_base + c->send_length)
    {
        send_segment(s, c, c->snd_nxt, FIN | ACK, 0, 0);
        c->fin_sent = true;
        c->snd_nxt++;

        if(seq_gt(c->snd_nxt, c->snd_max)) c->snd_max = c->snd_nxt;

        arm_rto(s, c);
        sent = true;
    }

    if(ack && !sent) send_segment(s, c, c->snd_nxt, ACK, 0, 0);
}

/**
 * A slot for a new connection, or NULL: a free one, else the one of the connection that has waited longest in
 * TIME-WAIT after its program closed it, which is let go early rather than refuse a new one.
 */
static net_tcp_conn *free_slot(net_stack *s)
{
    net_tcp_conn *oldest = NULL;

    for(int i = 0; i < s->tcp_limit; i++)
    {
        net_tcp_conn *c = &s->tcp[i];

        if(!c->used) return c;

        if(c->state == TCP_TIME_WAIT && c->user_closed && (!oldest || c->time_wait_until < oldest->time_wait_until))
            oldest = c;
    }

    if(s->tcp_limit < NET_TCP_CONNECTIONS) return &s->tcp[s->tcp_limit++];

    if(oldest) release(s, oldest);

    return oldest;
}

static net_tcp_conn *new_connection(net_stack *s)
{
    net_tcp_conn *c = free_slot(s);

    if(!c) return NULL;

    base_memset(c, 0, sizeof(*c));

    if(!s->platform.allocate) return NULL;

    c->send_buffer    = s->platform.allocate(s->platform.context, NET_TCP_BUFFER);
    c->receive_buffer = s->platform.allocate(s->platform.context, NET_TCP_BUFFER);

    if(!c->send_buffer || !c->receive_buffer)
    {
        release(s, c);
        return NULL;
    }

    c->used     = true;
    c->listener = -1;
    c->rto      = RTO_INITIAL;
    c->mss      = 536;
    s->tcp_isn += 64000 + (uint32_t)(now(s) * 250);
    c->iss     = s->tcp_isn;
    c->snd_una = c->snd_nxt = c->snd_max = c->iss;
    c->send_base                         = c->iss + 1;
    c->recover = c->high_rxt = c->rescue_end = c->iss;
    return c;
}

static int index_of(const net_stack *s, const net_tcp_conn *c) { return (int)(c - s->tcp); }

static bool port_used(const net_stack *s, uint16_t port)
{
    for(int i = 0; i < s->tcp_limit; i++)
        if(s->tcp[i].used && s->tcp[i].local_port == port) return true;

    return false;
}

bool net_tcp_port_free(const net_stack *s, uint16_t local_port, uint32_t address, uint16_t port)
{
    if(local_port == 0) return false;

    // A connection in TIME-WAIT keeps its port from its own peer alone, whose late segments it waits out (RFC 1122).
    for(int i = 0; i < s->tcp_limit; i++)
    {
        const net_tcp_conn *k = &s->tcp[i];

        if(k->used && k->local_port == local_port &&
           (k->state != TCP_TIME_WAIT || (k->remote == address && k->remote_port == port)))
            return false;
    }

    return true;
}

bool net_tcp_port_listenable(const net_stack *s, uint16_t port)
{
    if(port == 0) return false;

    for(int i = 0; i < s->tcp_limit; i++)
        if(s->tcp[i].used && s->tcp[i].local_port == port && s->tcp[i].state != TCP_TIME_WAIT) return false;

    return true;
}

/** Opens a connection from @p local_port, 0 for an ephemeral one: its index, or -1. */
static int connect_from(net_stack *s, uint32_t address, uint16_t port, uint16_t local_port)
{
    uint32_t next_hop;
    int      slot = net_route(s, address, &next_hop);

    // A connection has two ends: neither a group nor everyone is one.
    if(slot < 0 || net_is_multicast(address) || address == NET_IPV4_BROADCAST ||
       (local_port && !net_tcp_port_free(s, local_port, address, port)))
        return -1;

    net_tcp_conn *c = new_connection(s);

    if(!c) return -1;

    for(int tries = 0; tries < 16384 && !local_port; tries++)
    {
        uint16_t candidate = (uint16_t)(EPHEMERAL_FIRST + (s->tcp_isn + (uint32_t)tries * 7919) % 16384);

        if(!port_used(s, candidate)) local_port = candidate;
    }

    c->local       = net_source(s, slot, address);
    c->local_port  = local_port;
    c->remote      = address;
    c->remote_port = port;
    c->state       = TCP_SYN_SENT;
    c->cwnd        = c->mss;
    c->ssthresh    = NET_TCP_BUFFER;
    output(s, c, false);
    return index_of(s, c);
}

int net_tcp_connect(net_stack *s, uint32_t address, uint16_t port) { return connect_from(s, address, port, 0); }

int net_tcp_connect_port(net_stack *s, uint32_t address, uint16_t port, uint16_t local_port)
{ return local_port ? connect_from(s, address, port, local_port) : -1; }

int net_tcp_connect_reserved(net_stack *s, uint32_t address, uint16_t port, bool (*taken)(uint16_t local_port))
{
    uint32_t next_hop;

    if(net_route(s, address, &next_hop) < 0) return -1;

    // Downward from below the last one given, wrapping from the first to the last, so that a port the server may still
    // hold in TIME-WAIT, from a connection it closed first, is the last to be taken again.
    unsigned count = NET_TCP_RESERVED_LAST - NET_TCP_RESERVED_FIRST + 1;
    unsigned last  = s->tcp_reserved_last >= NET_TCP_RESERVED_FIRST ? s->tcp_reserved_last - NET_TCP_RESERVED_FIRST : 0;

    for(unsigned i = 1; i <= count; i++)
    {
        uint16_t candidate = (uint16_t)(NET_TCP_RESERVED_FIRST + (last + count - i) % count);

        if(!net_tcp_port_free(s, candidate, address, port) || (taken && taken(candidate))) continue;

        int index = connect_from(s, address, port, candidate);

        if(index >= 0) s->tcp_reserved_last = candidate;

        return index;
    }

    return NET_TCP_NO_PORT;
}

int net_tcp_listen(net_stack *s, uint16_t port, uint16_t backlog)
{
    if(!net_tcp_port_listenable(s, port)) return -1;

    net_tcp_conn *c = free_slot(s);

    if(!c) return -1;

    // A listener needs no buffers.
    base_memset(c, 0, sizeof(*c));
    c->used       = true;
    c->state      = TCP_LISTEN;
    c->listener   = -1;
    c->local_port = port;
    c->backlog    = backlog ? backlog : 1;
    return index_of(s, c);
}

int net_tcp_accept(net_stack *s, int listener)
{
    for(int i = 0; i < s->tcp_limit; i++)
    {
        net_tcp_conn *c = &s->tcp[i];

        if(c->used && c->listener == listener && !c->accepted && c->state != TCP_SYN_RECEIVED)
        {
            c->accepted = true;
            return i;
        }
    }

    return -1;
}

static net_tcp_conn *get(net_stack *s, int index)
{ return index >= 0 && index < NET_TCP_CONNECTIONS && s->tcp[index].used ? &s->tcp[index] : NULL; }

int net_tcp_send(net_stack *s, int index, const void *data, size_t length)
{
    net_tcp_conn *c = get(s, index);

    if(!c || c->fin_queued ||
       (c->state != TCP_ESTABLISHED && c->state != TCP_CLOSE_WAIT && c->state != TCP_SYN_SENT &&
        c->state != TCP_SYN_RECEIVED))
        return -1;

    uint32_t room = NET_TCP_BUFFER - c->send_length;

    if(length > room) length = room;

    ring_write(c->send_buffer, c->send_head, c->send_length, data, length);
    c->send_length += (uint32_t)length;
    output(s, c, false);
    return (int)length;
}

int net_tcp_receive(net_stack *s, int index, void *buffer, size_t length)
{
    net_tcp_conn *c = get(s, index);

    if(!c) return -1;

    if(c->receive_length == 0) return c->fin_received || c->state == TCP_CLOSED ? 0 : -1;

    if(length > c->receive_length) length = c->receive_length;

    ring_read(c->receive_buffer, c->receive_head, 0, buffer, length);
    c->receive_head = (c->receive_head + (uint32_t)length) % NET_TCP_BUFFER;
    c->receive_length -= (uint32_t)length;

    // The window grew from small to worth telling, or its edge moved on by half the buffer since the peer was last
    // told: the peer may be waiting for it.
    uint32_t grown = c->rcv_nxt + window(c) - c->rcv_adv;

    if(((c->window_sent < c->mss && window(c) >= c->mss) || grown >= NET_TCP_BUFFER / 2) && c->state != TCP_CLOSED)
        output(s, c, true);

    return (int)length;
}

int net_tcp_peek(const net_stack *s, int index, size_t offset, void *buffer, size_t length)
{
    if(index < 0 || index >= NET_TCP_CONNECTIONS || !s->tcp[index].used) return -1;

    const net_tcp_conn *c = &s->tcp[index];

    if(offset >= c->receive_length) return c->fin_received || c->state == TCP_CLOSED ? 0 : -1;

    if(length > c->receive_length - offset) length = c->receive_length - offset;

    ring_read(c->receive_buffer, c->receive_head, (uint32_t)offset, buffer, length);
    return (int)length;
}

uint32_t net_tcp_readable(const net_stack *s, int index)
{ return index >= 0 && index < NET_TCP_CONNECTIONS && s->tcp[index].used ? s->tcp[index].receive_length : 0; }

uint32_t net_tcp_writable(const net_stack *s, int index)
{
    if(index < 0 || index >= NET_TCP_CONNECTIONS || !s->tcp[index].used) return 0;

    return NET_TCP_BUFFER - s->tcp[index].send_length;
}

void net_tcp_shutdown(net_stack *s, int index)
{
    net_tcp_conn *c = get(s, index);

    if(!c || c->fin_queued) return;

    switch(c->state)
    {
        case TCP_SYN_SENT:
            drop(s, c, TCP_ERROR_NONE);
            return;
        case TCP_SYN_RECEIVED:
        case TCP_ESTABLISHED:
            c->state = TCP_FIN_WAIT_1;
            break;
        case TCP_CLOSE_WAIT:
            c->state = TCP_LAST_ACK;
            break;
        default:
            return;
    }

    c->fin_queued = true;
    output(s, c, false);
}

void net_tcp_close(net_stack *s, int index)
{
    net_tcp_conn *c = get(s, index);

    if(!c) return;

    if(c->state == TCP_LISTEN)
    {
        // Its waiting connections go with it.
        for(int i = 0; i < s->tcp_limit; i++)
            if(s->tcp[i].used && s->tcp[i].listener == index && !s->tcp[i].accepted) net_tcp_abort(s, i);

        release(s, c);
        return;
    }

    c->user_closed = true;

    if(c->state == TCP_CLOSED)
    {
        release(s, c);
        return;
    }

    net_tcp_shutdown(s, index);
}

void net_tcp_abort(net_stack *s, int index)
{
    net_tcp_conn *c = get(s, index);

    if(!c) return;

    if(c->state != TCP_CLOSED && c->state != TCP_LISTEN && c->state != TCP_SYN_SENT && c->state != TCP_TIME_WAIT)
        send_reset(s, c);

    release(s, c);
}

/** Learns the peer's MSS from a SYN's options. */
static void read_options(net_tcp_conn *c, const uint8_t *options, size_t length)
{
    for(size_t at = 0; at < length;)
    {
        uint8_t kind = options[at];

        if(kind == 0) break;

        if(kind == 1)
        {
            at++;
            continue;
        }

        if(at + 1 >= length || options[at + 1] < 2 || at + options[at + 1] > length) break;

        if(kind == 2 && options[at + 1] == 4)
        {
            uint16_t mss = net_get16(options + at + 2);

            if(mss >= 64 && mss < c->mss) c->mss = mss;
        }

        if(kind == 4 && options[at + 1] == 2) c->sack_seen = true;

        // RFC 7323: the window scale, of 14 at most.
        if(kind == 3 && options[at + 1] == 3)
        {
            c->scale_seen = true;
            c->snd_scale  = options[at + 2] > 14 ? 14 : options[at + 2];
        }

        at += options[at + 1];
    }
}

/** The SACK option's blocks (RFC 2018, 3), 4 at most: how many there are. */
static unsigned read_sack(const uint8_t *options, size_t length, net_tcp_range *blocks)
{
    for(size_t at = 0; at < length;)
    {
        uint8_t kind = options[at];

        if(kind == 0) break;

        if(kind == 1)
        {
            at++;
            continue;
        }

        if(at + 1 >= length || options[at + 1] < 2 || at + options[at + 1] > length) break;

        if(kind == 5 && options[at + 1] >= 10 && (options[at + 1] - 2) % 8 == 0)
        {
            unsigned count = (options[at + 1] - 2u) / 8u;

            if(count > 4) count = 4;

            for(unsigned i = 0; i < count; i++)
            {
                blocks[i].start = net_get32(options + at + 2 + 8 * i);
                blocks[i].end   = net_get32(options + at + 6 + 8 * i);
            }

            return count;
        }

        at += options[at + 1];
    }

    return 0;
}

static void rtt_sample(net_tcp_conn *c, uint32_t measured)
{
    // RFC 6298.
    if(c->srtt == 0)
    {
        c->srtt   = measured ? measured : 1;
        c->rttvar = measured / 2;
    }
    else
    {
        uint32_t delta = measured > c->srtt ? measured - c->srtt : c->srtt - measured;

        c->rttvar = (3 * c->rttvar + delta) / 4;
        c->srtt   = (7 * c->srtt + measured) / 8;
    }

    c->rto = c->srtt + (4 * c->rttvar > 100 ? 4 * c->rttvar : 100);

    if(c->rto < RTO_MIN) c->rto = RTO_MIN;

    if(c->rto > RTO_MAX) c->rto = RTO_MAX;
}

/**
 * Fast retransmit, and loss recovery: SACK's (RFC 6675, 5, step 4) or NewReno's (RFC 6582, 3.2, step 2). The first
 * segment not acknowledged goes again, up to the first byte SACKed; the rest goes from output().
 */
static void enter_recovery(net_stack *s, net_tcp_conn *c)
{
    // What Limited Transmit sent is not counted in FlightSize here (RFC 5681, 3.2).
    uint32_t flight = c->snd_max - c->snd_una;
    uint32_t length = min32(c->mss, flight);

    c->ssthresh     = half_flight(c, flight > c->limited ? flight - c->limited : 0);
    c->recover      = c->snd_max;
    c->recovering   = true;
    c->partial_seen = false;

    if(c->sacked.count) length = min32(length, c->sacked.run[0].start - c->snd_una);

    resend(s, c, c->snd_una, length);
    c->high_rxt = c->rescue_end = c->snd_una + length;

    // With SACK the pipe says what is on its way; NewReno counts the segments the duplicate ACKs say have left.
    c->cwnd = c->sack_seen ? c->ssthresh : c->ssthresh + NET_TCP_DUPTHRESH * c->mss;
}

/** The congestion window for an ACK of @p acked new bytes, and the recovery's end when it acknowledges all of it. */
static void new_ack(net_stack *s, net_tcp_conn *c, uint32_t acked)
{
    bool restart = true;

    if(!c->recovering)
    {
        // RFC 5681: slow start below ssthresh, then about one MSS each round trip.
        if(c->cwnd < c->ssthresh)
            c->cwnd += acked < c->mss ? acked : c->mss;
        else
            c->cwnd += c->mss * c->mss / (c->cwnd ? c->cwnd : 1) + 1;
    }
    else if(seq_ge(c->snd_una, c->recover))
    {
        // A full ACK ends the recovery (RFC 6675, A; RFC 6582, 3.2, step 3). SACK's congestion window is ssthresh
        // already; NewReno's, inflated, comes down to what is on its way and a segment, ssthresh at most.
        c->recovering = false;

        if(!c->sack_seen) c->cwnd = min32(c->ssthresh, max32(c->snd_max - c->snd_una, c->mss) + c->mss);
    }
    else if(!c->sack_seen)
    {
        // NewReno's partial ACK: the next hole goes again at once, and the window comes down by what was
        // acknowledged, less a segment for the one that left; only the first one restarts the timer.
        resend(s, c, c->snd_una, min32(c->mss, c->snd_max - c->snd_una));
        c->cwnd = c->cwnd > acked ? c->cwnd - acked : 0;

        if(acked >= c->mss) c->cwnd += c->mss;

        if(c->cwnd < c->mss) c->cwnd = c->mss;

        restart         = !c->partial_seen;
        c->partial_seen = true;
    }

    if(c->cwnd > NET_TCP_BUFFER) c->cwnd = NET_TCP_BUFFER;

    if(c->snd_una == c->snd_max)
        c->rto_at = 0;
    else if(restart)
        c->rto_at = now(s) + c->rto;
}

/** What an ACK of @p ack, with the peer's @p count SACK @p blocks, means for what was sent. */
static void process_ack(net_stack *s, net_tcp_conn *c, uint32_t ack, uint32_t seq, uint32_t wnd, size_t length,
                        const net_tcp_range *blocks, unsigned count)
{
    if(seq_gt(ack, c->snd_max))
    {
        output(s, c, true);  // It acknowledges what was never sent.
        return;
    }

    bool     outstanding = c->snd_una != c->snd_max;
    bool     advanced    = seq_gt(ack, c->snd_una);
    uint32_t acked       = advanced ? ack - c->snd_una : 0;

    if(advanced)
    {
        uint32_t data = seq_gt(ack, c->send_base) ? ack - c->send_base : 0;

        if(data > c->send_length) data = c->send_length;

        c->send_head = (c->send_head + data) % NET_TCP_BUFFER;
        c->send_base += data;
        c->send_length -= data;

        if(c->timing && seq_gt(ack, c->timed_seq))
        {
            if(c->retries == 0) rtt_sample(c, (uint32_t)(now(s) - c->timed_at));

            c->timing = false;
        }

        c->snd_una = ack;

        if(seq_lt(c->snd_nxt, c->snd_una)) c->snd_nxt = c->snd_una;

        if(seq_lt(c->high_rxt, c->snd_una)) c->high_rxt = c->snd_una;

        // The peer is reached: an ICMP error from before tells nothing now.
        c->retries    = 0;
        c->soft_error = TCP_ERROR_NONE;
        c->dupacks    = 0;
        c->limited    = 0;
    }

    // RFC 6675's Update(), and its duplicate ACK: one that SACKs what was not. An ACK without blocks, or from a peer
    // without SACK, is a duplicate one in RFC 5681's sense: no data, nothing new acknowledged, the same window.
    uint32_t newly = c->sack_seen ? tcp_sack_update(&c->sacked, c->snd_una, c->snd_max, blocks, count) : 0;
    bool     dup   = c->sack_seen && count ? newly > 0 && c->snd_una != c->snd_max
                                           : !advanced && length == 0 && outstanding && wnd == c->snd_wnd;

    if(advanced) new_ack(s, c, acked);

    if(dup && !c->recovering)
    {
        // A new recovery waits for the cumulative ACK to reach the last one's, or a timeout's, RecoveryPoint: with
        // SACK all it covered (RFC 6675, 5.1), without it a byte more (RFC 6582, 3.2, step 2).
        bool may = c->sack_seen ? seq_ge(c->snd_una, c->recover) : seq_gt(ack, c->recover);

        if(c->dupacks < UINT8_MAX) c->dupacks++;

        if(may &&
           (c->dupacks >= NET_TCP_DUPTHRESH || (c->sack_seen && tcp_sack_is_lost(&c->sacked, c->snd_una, c->mss))))
            enter_recovery(s, c);
    }
    else if(dup && !c->sack_seen)
        c->cwnd = min32(c->cwnd + c->mss, NET_TCP_BUFFER);  // NewReno: each duplicate ACK is a segment that left.

    // The window, from the newest segment (RFC 793's SND.WL1 and SND.WL2).
    if(seq_lt(c->snd_wl1, seq) || (c->snd_wl1 == seq && seq_le(c->snd_wl2, ack)))
    {
        c->snd_wnd = wnd;
        c->snd_wl1 = seq;
        c->snd_wl2 = ack;

        if(wnd) c->persist_at = 0;
    }
}

static bool fin_acknowledged(const net_tcp_conn *c) { return c->fin_sent && c->snd_una == c->snd_max; }

static void early_remove(net_tcp_conn *c, unsigned i)
{
    for(unsigned k = i; k + 1 < c->early_count; k++) c->early[k] = c->early[k + 1];

    c->early_count--;
}

/**
 * Keeps data that came after a gap: @p length bytes from @p seq, within the window, go to their place in the receive
 * buffer, past what is in order, and their run is noted, joined with those it touches. False when there are already
 * as many runs as are kept and it touches none: it is dropped then, and sent again later.
 */
static bool early_keep(net_tcp_conn *c, uint32_t seq, const uint8_t *data, uint32_t length)
{
    uint32_t start = seq, end = seq + length;
    bool     touches = false;

    for(unsigned i = 0; i < c->early_count; i++)
        touches |= seq_le(start, c->early[i].end) && seq_ge(end, c->early[i].start);

    if(!touches && c->early_count == NET_TCP_HOLES) return false;

    ring_write(c->receive_buffer, c->receive_head, c->receive_length + (seq - c->rcv_nxt), data, length);

    for(unsigned i = 0; i < c->early_count;)
    {
        if(seq_le(start, c->early[i].end) && seq_ge(end, c->early[i].start))
        {
            if(seq_lt(c->early[i].start, start)) start = c->early[i].start;

            if(seq_gt(c->early[i].end, end)) end = c->early[i].end;

            early_remove(c, i);
        }
        else
            i++;
    }

    // The run that last grew is the first an ACK tells of.
    for(unsigned k = c->early_count; k > 0; k--) c->early[k] = c->early[k - 1];

    c->early[0].start = start;
    c->early[0].end   = end;
    c->early_count++;
    return true;
}

/** Takes in what the runs kept hold from rcv_nxt on, now that the data before them has come. */
static void early_take(net_tcp_conn *c)
{
    for(unsigned i = 0; i < c->early_count;)
    {
        if(seq_gt(c->early[i].start, c->rcv_nxt))
        {
            i++;
            continue;
        }

        bool more = seq_gt(c->early[i].end, c->rcv_nxt);

        if(more)
        {
            c->receive_length += c->early[i].end - c->rcv_nxt;
            c->rcv_nxt = c->early[i].end;
        }

        early_remove(c, i);

        // Runs do not touch one another, but those looked at before are cheap to look at again.
        if(more) i = 0;
    }
}

/** A segment for an existing connection, past SYN-SENT, with the @p count SACK @p blocks of its options. */
static void segment_input(net_stack *s, net_tcp_conn *c, uint32_t seq, uint32_t ack, uint8_t flags, uint32_t wnd,
                          const uint8_t *data, size_t length, const net_tcp_range *blocks, unsigned count)
{
    uint32_t space = receive_free(c);

    // RFC 793's acceptability, with an RST only right at the edge or within the window.
    if(flags & RST)
    {
        if(seq_ge(seq, c->rcv_nxt) && seq_lt(seq, c->rcv_nxt + (space ? space : 1)))
            drop(s, c, c->state == TCP_SYN_RECEIVED ? TCP_ERROR_REFUSED : TCP_ERROR_RESET);

        return;
    }

    if(c->state == TCP_TIME_WAIT)
    {
        // A FIN sent again: the ACK was lost.
        if(flags & FIN)
        {
            c->time_wait_until = now(s) + TIME_WAIT_MS;
            output(s, c, true);
        }

        return;
    }

    if(flags & SYN && c->state != TCP_SYN_RECEIVED)
    {
        send_reset(s, c);
        drop(s, c, TCP_ERROR_RESET);
        return;
    }

    if(!(flags & ACK)) return;

    if(c->state == TCP_SYN_RECEIVED)
    {
        if(ack != c->iss + 1)
        {
            send_raw(s, c->local, c->local_port, c->remote, c->remote_port, ack, 0, RST, 0, 0, NULL, 0);
            return;
        }

        c->state   = TCP_ESTABLISHED;
        c->snd_una = ack;
        c->snd_wnd = wnd;
        c->snd_wl1 = seq;
        c->snd_wl2 = ack;
        c->rto_at  = 0;
    }

    process_ack(s, c, ack, seq, wnd, length, blocks, count);

    if(!c->used || c->state == TCP_CLOSED) return;

    if(fin_acknowledged(c))
    {
        if(c->state == TCP_FIN_WAIT_1)
            c->state = TCP_FIN_WAIT_2;
        else if(c->state == TCP_CLOSING)
        {
            c->state           = TCP_TIME_WAIT;
            c->time_wait_until = now(s) + TIME_WAIT_MS;
        }
        else if(c->state == TCP_LAST_ACK)
        {
            drop(s, c, TCP_ERROR_NONE);
            return;
        }
    }

    bool ack_now = false;

    // Data, in order: what came before rcv_nxt is trimmed, what comes after it waits for the gap to be filled.
    if(length || flags & FIN)
    {
        bool receiving = c->state == TCP_ESTABLISHED || c->state == TCP_FIN_WAIT_1 || c->state == TCP_FIN_WAIT_2;

        ack_now = true;

        // RFC 1122 and 5681: a segment that comes whole and in order, with more to come after it, may wait for the
        // next one, so that one ACK answers two; any other is answered at once.
        bool whole = seq == c->rcv_nxt && receiving && length && length <= space && !c->user_closed &&
                     !(flags & (FIN | PSH)) && !c->early_count;

        if(seq_lt(seq, c->rcv_nxt))
        {
            uint32_t old = c->rcv_nxt - seq;

            if(old >= length)
            {
                data += length;
                seq += (uint32_t)length;
                length = 0;
            }
            else
            {
                data += old;
                length -= old;
                seq = c->rcv_nxt;
            }
        }

        if(seq != c->rcv_nxt)
        {
            // Early: kept for when the gap is filled, as far as the window goes, and the ACK says what is wanted and,
            // to a peer that permits it, what has come. A FIN among it comes again.
            uint32_t ahead = seq - c->rcv_nxt;

            flags &= (uint8_t)~FIN;

            if(receiving && length && !c->user_closed && ahead < space)
                early_keep(c, seq, data, (uint32_t)length < space - ahead ? (uint32_t)length : space - ahead);
        }
        else if(receiving && length)
        {
            uint32_t take = (uint32_t)length < space ? (uint32_t)length : space;

            // Once the program has closed, what still comes is acknowledged and thrown away.
            if(!c->user_closed)
            {
                ring_write(c->receive_buffer, c->receive_head, c->receive_length, data, take);
                c->receive_length += take;
            }

            c->rcv_nxt += take;

            if(take < length) flags &= (uint8_t)~FIN;

            if(!c->user_closed)
                early_take(c);
            else
                c->early_count = 0;
        }

        if(flags & FIN && seq_ge(c->rcv_nxt, seq + (uint32_t)length) && !c->fin_received)
        {
            c->fin_received = true;
            c->rcv_nxt++;

            switch(c->state)
            {
                case TCP_ESTABLISHED:
                    c->state = TCP_CLOSE_WAIT;
                    break;
                case TCP_FIN_WAIT_1:
                    c->state = TCP_CLOSING;

                    if(fin_acknowledged(c))
                    {
                        c->state           = TCP_TIME_WAIT;
                        c->time_wait_until = now(s) + TIME_WAIT_MS;
                    }

                    break;
                case TCP_FIN_WAIT_2:
                    c->state           = TCP_TIME_WAIT;
                    c->time_wait_until = now(s) + TIME_WAIT_MS;
                    break;
                default:
                    break;
            }
        }

        if(whole && ++c->ack_pending < 2)
        {
            ack_now = false;

            if(!c->ack_at) c->ack_at = now(s) + NET_TCP_ACK_DELAY;
        }
    }

    output(s, c, ack_now);
}

static void tcp_input(net_stack *s, void *context, const net_ipv4_packet *packet)
{
    (void)context;

    const uint8_t *t = packet->payload;

    if(packet->length < NET_TCP_HEADER || packet->broadcast) return;

    size_t header = (size_t)(t[12] >> 4) * 4;

    if(header < NET_TCP_HEADER || header > packet->length ||
       tcp_checksum(packet->source, packet->destination, t, packet->length) != 0)
        return;

    uint16_t       from = net_get16(t), to = net_get16(t + 2);
    uint32_t       seq = net_get32(t + 4), ack = net_get32(t + 8);
    uint8_t        flags  = t[13];
    uint32_t       wnd    = net_get16(t + 14);
    const uint8_t *data   = t + header;
    size_t         length = packet->length - header;
    net_tcp_conn  *c      = NULL;
    net_tcp_conn  *listen = NULL;

    for(int i = 0; i < s->tcp_limit; i++)
    {
        net_tcp_conn *k = &s->tcp[i];

        if(!k->used || k->local_port != to) continue;

        if(k->state == TCP_LISTEN)
            listen = k;
        else if(k->remote == packet->source && k->remote_port == from && k->state != TCP_CLOSED)
            c = k;
    }

    if(!c && listen && (flags & (SYN | ACK | RST)) == SYN)
    {
        int waiting = 0, index = index_of(s, listen);

        for(int i = 0; i < s->tcp_limit; i++)
            waiting += s->tcp[i].used && s->tcp[i].listener == index && !s->tcp[i].accepted;

        // A full backlog drops the SYN: the peer tries again.
        if(waiting >= listen->backlog || (c = new_connection(s)) == NULL) return;

        c->listener    = (int16_t)index;
        c->local       = packet->destination;
        c->local_port  = to;
        c->remote      = packet->source;
        c->remote_port = from;
        c->irs         = seq;
        c->rcv_nxt     = seq + 1;
        c->state       = TCP_SYN_RECEIVED;
        c->cwnd        = c->mss;
        c->ssthresh    = NET_TCP_BUFFER;
        c->mss         = 1460;
        read_options(c, t + NET_TCP_HEADER, header - NET_TCP_HEADER);
        c->cwnd = c->mss;

        // The peer scales its windows: so does this side, from the segment after its SYN and ACK.
        if(c->scale_seen) c->rcv_scale = NET_TCP_WSCALE;
        output(s, c, false);
        return;
    }

    if(!c)
    {
        // Nobody's: a reset, unless it is one (RFC 793, page 36).
        if(flags & RST) return;

        uint32_t span = (uint32_t)length + (flags & SYN ? 1 : 0) + (flags & FIN ? 1 : 0);

        if(flags & ACK)
            send_raw(s, packet->destination, to, packet->source, from, ack, 0, RST, 0, 0, NULL, 0);
        else
            send_raw(s, packet->destination, to, packet->source, from, 0, seq + span, RST | ACK, 0, 0, NULL, 0);

        s->tcp_resets_sent++;
        return;
    }

    if(c->state == TCP_SYN_SENT)
    {
        if(flags & ACK && ack != c->iss + 1)
        {
            if(!(flags & RST))
                send_raw(s, c->local, c->local_port, c->remote, c->remote_port, ack, 0, RST, 0, 0, NULL, 0);

            return;
        }

        if(flags & RST)
        {
            if(flags & ACK) drop(s, c, TCP_ERROR_REFUSED);

            return;
        }

        if(!(flags & SYN) || !(flags & ACK)) return;

        c->irs     = seq;
        c->rcv_nxt = seq + 1;
        c->snd_una = ack;
        c->snd_wnd = wnd;
        c->snd_wl1 = seq;
        c->snd_wl2 = ack;
        c->state   = TCP_ESTABLISHED;
        c->rto_at  = 0;
        c->retries = 0;
        c->mss     = 1460;
        read_options(c, t + NET_TCP_HEADER, header - NET_TCP_HEADER);
        c->cwnd = 2u * c->mss;

        // RFC 7323: both scale their windows, or neither does.
        if(c->scale_seen)
            c->rcv_scale = NET_TCP_WSCALE;
        else
            c->snd_scale = 0;

        if(c->timing)
        {
            rtt_sample(c, (uint32_t)(now(s) - c->timed_at));
            c->timing = false;
        }

        // The ACK goes with any data queued meanwhile.
        output(s, c, true);
        return;
    }

    net_tcp_range blocks[4];
    unsigned      count = c->sack_seen ? read_sack(t + NET_TCP_HEADER, header - NET_TCP_HEADER, blocks) : 0;

    // The window of a segment without SYN is scaled.
    segment_input(s, c, seq, ack, flags, flags & SYN ? wnd : wnd << c->snd_scale, data, length, blocks, count);
}

/** The plateaus of RFC 1191's table 7-1: the MTU below one a router that does not tell its own refused. */
static uint16_t plateau_below(uint16_t sent)
{
    static const uint16_t plateaus[] = {32000, 17914, 8166, 4352, 2002, 1492, 1006, 508, 296, 68};

    for(size_t i = 0; i < sizeof(plateaus) / sizeof(plateaus[0]); i++)
        if(plateaus[i] < sent) return plateaus[i];

    return 68;
}

/**
 * The path to the peer takes no segment as large as the last: the segments get smaller (RFC 1191), and what was
 * sent and not acknowledged goes again in them, without being taken for a loss, as Linux's TCP does.
 */
static void lower_mss(net_stack *s, net_tcp_conn *c, const net_icmp_error *e)
{
    uint16_t mtu = e->mtu;

    // A router from before RFC 1191 leaves the field 0: the plateau below the datagram's length is guessed.
    if(mtu == 0 || mtu >= e->sent) mtu = plateau_below(e->sent);

    // No path has an MTU under 68 bytes (RFC 791).
    if(mtu < 68) mtu = 68;

    uint16_t mss = (uint16_t)(mtu - NET_IPV4_HEADER - NET_TCP_HEADER);

    if(mss >= c->mss) return;

    c->mss = mss;

    if(c->state != TCP_ESTABLISHED && c->state != TCP_CLOSE_WAIT && c->state != TCP_FIN_WAIT_1 &&
       c->state != TCP_CLOSING && c->state != TCP_LAST_ACK)
        return;

    // As after a timeout, but for the window: what was sent goes again, in the new size.
    c->recover    = c->snd_max;
    c->recovering = false;
    c->dupacks    = 0;
    c->limited    = 0;
    c->high_rxt   = c->snd_una;
    c->timing     = false;
    c->rto_at     = 0;
    c->snd_nxt    = c->snd_una;
    tcp_sack_clear(&c->sacked);
    output(s, c, false);
    arm_rto(s, c);
}

void net_tcp_icmp_error(net_stack *s, const net_icmp_error *e)
{
    // The quote has the segment's ports and sequence number.
    if(e->length < 8) return;

    uint32_t      seq = net_get32(e->transport + 4);
    net_tcp_conn *c   = NULL;

    for(int i = 0; i < s->tcp_limit && !c; i++)
    {
        net_tcp_conn *k = &s->tcp[i];

        if(k->used && k->state != TCP_CLOSED && k->state != TCP_LISTEN && k->local == e->source &&
           k->local_port == e->source_port && k->remote == e->destination && k->remote_port == e->destination_port)
            c = k;
    }

    // An error about a segment not in flight is forged, or old (RFC 5927): its sequence number is from SND.UNA to the
    // last one sent.
    if(!c || seq_lt(seq, c->snd_una) || !seq_lt(seq, c->snd_max)) return;

    if(e->type == NET_ICMP_UNREACHABLE && e->code == NET_ICMP_NEEDS_FRAGMENTING)
    {
        lower_mss(s, c, e);
        return;
    }

    // A protocol or a port that is not there is as a reset; anything else says the peer cannot be reached.
    net_tcp_error error = e->type == NET_ICMP_UNREACHABLE &&
                                  (e->code == NET_ICMP_PROTOCOL_UNREACHABLE || e->code == NET_ICMP_PORT_UNREACHABLE)
                              ? TCP_ERROR_REFUSED
                              : TCP_ERROR_NO_ROUTE;

    // A connection being opened gives up at once, with the error, as Linux's and others do (RFC 5461); an open
    // one does not, whatever the error (RFC 5927), but tells it if it then times out (RFC 1122, 4.2.3.9).
    if(c->state == TCP_SYN_SENT || c->state == TCP_SYN_RECEIVED)
        drop(s, c, error);
    else
        c->soft_error = error;
}

void net_tcp_tick(net_stack *s)
{
    uint64_t t = now(s);

    for(int i = 0; i < s->tcp_limit; i++)
    {
        net_tcp_conn *c = &s->tcp[i];

        if(!c->used) continue;

        if(c->state == TCP_TIME_WAIT && t >= c->time_wait_until)
        {
            drop(s, c, TCP_ERROR_NONE);
            continue;
        }

        // Thousands of them may wait at once.
        if(c->state == TCP_TIME_WAIT && c->user_closed && c->receive_buffer) release_buffers(s, c);

        if(c->rto_at && t >= c->rto_at)
        {
            bool syn = c->state == TCP_SYN_SENT || c->state == TCP_SYN_RECEIVED;

            if(c->retries >= (syn ? SYN_RETRIES : RETRIES))
            {
                // What a router last said of the peer is a better reason than silence (RFC 1122, 4.2.3.9).
                drop(s, c, c->soft_error ? c->soft_error : TCP_ERROR_TIMEOUT);
                continue;
            }

            // RFC 6298 and 5681: back off, start slowly again, and send from the first byte not acknowledged. The
            // threshold comes down at the first timeout of a segment, not again at those after it.
            if(c->retries == 0) c->ssthresh = half_flight(c, c->snd_max - c->snd_una);

            // A recovery ends, and none begins again until all that was sent is acknowledged (RFC 6582, 3.2, step 4;
            // RFC 6675, 5.1); what the peer told with SACK is forgotten, as it may have thrown it away (RFC 2018, 8).
            c->recover    = c->snd_max;
            c->recovering = false;
            c->dupacks    = 0;
            c->limited    = 0;
            c->high_rxt   = c->snd_una;
            tcp_sack_clear(&c->sacked);

            c->retries++;
            c->rto     = c->rto * 2 > RTO_MAX ? RTO_MAX : c->rto * 2;
            c->cwnd    = c->mss;
            c->timing  = false;
            c->rto_at  = 0;
            c->snd_nxt = syn ? c->iss : c->snd_una;
            output(s, c, false);
            arm_rto(s, c);
        }

        // A lone segment's ACK, which no second one came to send.
        if(c->ack_pending && t >= c->ack_at) output(s, c, true);

        if(c->persist_at && t >= c->persist_at)
        {
            uint32_t offset = c->snd_nxt - c->send_base;

            c->persist_at = 0;

            // One byte past the window: the peer answers with its window.
            if(c->snd_wnd == 0 && offset < c->send_length)
            {
                send_segment(s, c, c->snd_nxt, ACK, offset, 1);
                c->snd_nxt++;

                if(seq_gt(c->snd_nxt, c->snd_max)) c->snd_max = c->snd_nxt;

                arm_rto(s, c);
            }
        }
    }
}

void net_tcp_init(net_stack *s)
{
    s->tcp_isn = (uint32_t)now(s) * 2654435761u;
    net_set_protocol(s, NET_PROTOCOL_TCP, tcp_input, NULL);
}