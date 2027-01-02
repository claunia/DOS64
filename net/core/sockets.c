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
 * @file sockets.c
 * @brief Sockets: programs' TCP streams and UDP datagrams, on the kernel's stack (D130).
 *
 * A socket belongs to the program that made it, and is closed when the program ends. Calls wait in kernel_wait(), so
 * the stack and the drivers run meanwhile, until they can be done, the socket's timeout passes, or Ctrl-C is pressed.
 * A UDP socket keeps up to 256 KiB of datagrams that have not been read, some 170 of the largest; those that come when
 * it is full are dropped, and counted.
 */

#include <base/string.h>
#include <dos64/syscalls.h>

#include "console/con.h"
#include "core/syscall.h"
#include "core/work.h"
#include "dev/timer.h"
#include "ipstack.h"
#include "mm/kheap.h"
#include "proc/process.h"
#include "sockets.h"

#define SOCKETS         DOS64_SOCKET_MAX
#define EPHEMERAL_FIRST 49152
#define EPHEMERAL_PORTS 16384
#define UDP_QUEUE       262144
#define DATAGRAM_MAX  65507  ///< What an IPv4 datagram holds of UDP's data: larger than the MTU, it goes in fragments.
#define RECORD_HEADER 8      ///< Before each queued datagram: its address, port and length.
#define WAIT_FOREVER  0xFFFFFFFFu
#define POLL_ON_STACK 64  ///< The longest poll list kept on the kernel's stack.

typedef struct
{
    bool     used;
    uint64_t owner;
    uint8_t  type;
    int      tcp;  ///< The connection or listener, or -1.
    bool     listening;
    uint16_t port;  ///< Bound.
    uint32_t remote;
    uint16_t remote_port;
    bool     nonblocking, broadcast;
    uint32_t timeout;
    uint32_t groups[DOS64_SOCKET_MEMBERSHIPS];  ///< The multicast groups joined, 0 for a free place.
    uint8_t  group_ttl;
    bool     group_loop;
    uint8_t *queue;
    uint32_t head, length;
    int64_t  error;  ///< A connected UDP socket's: what an ICMP error about its peer said, told once, or 0.
} ksocket;

static ksocket sockets[SOCKETS];
static uint8_t datagram[DATAGRAM_MAX];

static uint64_t owner_id(void)
{
    process *p = process_current();

    return p ? p->id : 0;
}

static ksocket *get(int64_t number)
{
    if(number < 0 || number >= SOCKETS || !sockets[number].used || sockets[number].owner != owner_id()) return NULL;

    return &sockets[number];
}

static int64_t error_of(net_tcp_error e)
{
    switch(e)
    {
        case TCP_ERROR_REFUSED:
            return SYSCALL_ERROR(DOS64_E_CONNECTION_REFUSED);
        case TCP_ERROR_RESET:
            return SYSCALL_ERROR(DOS64_E_CONNECTION_RESET);
        case TCP_ERROR_TIMEOUT:
            return SYSCALL_ERROR(DOS64_E_TIMED_OUT);
        case TCP_ERROR_NO_ROUTE:
            return SYSCALL_ERROR(DOS64_E_HOST_UNREACHABLE);
        default:
            return SYSCALL_ERROR(DOS64_E_NOT_CONNECTED);
    }
}

static net_tcp_conn *conn(ksocket *k)
{
    net_stack *s = ipstack_stack();

    return k->tcp >= 0 && s->tcp[k->tcp].used ? &s->tcp[k->tcp] : NULL;
}

typedef bool (*condition)(ksocket *k);

/**
 * Waits until @p ready holds: 0, or DOS64_E_WOULD_BLOCK for a socket that does not wait, DOS64_E_TIMED_OUT after its
 * timeout, or DOS64_E_INTERRUPTED on Ctrl-C.
 */
static int64_t wait_for(ksocket *k, condition ready)
{
    if(ready(k)) return 0;

    if(k->nonblocking) return SYSCALL_ERROR(DOS64_E_WOULD_BLOCK);

    uint64_t until = k->timeout ? timer_ticks() + k->timeout : 0;

    while(!ready(k))
    {
        if(con_break_pending()) return SYSCALL_ERROR(DOS64_E_INTERRUPTED);

        if(until && timer_ticks() >= until) return SYSCALL_ERROR(DOS64_E_TIMED_OUT);

        kernel_wait();
    }

    return 0;
}

static bool connected_or_failed(ksocket *k)
{
    net_tcp_conn *c = conn(k);

    return !c || c->state != TCP_SYN_SENT;
}

static bool can_accept(ksocket *k)
{
    net_stack *s = ipstack_stack();

    for(int i = 0; i < s->tcp_limit; i++)
        if(s->tcp[i].used && s->tcp[i].listener == k->tcp && !s->tcp[i].accepted && s->tcp[i].state != TCP_SYN_RECEIVED)
            return true;

    return false;
}

static bool stream_readable(ksocket *k)
{
    net_tcp_conn *c = conn(k);

    return !c || c->receive_length || c->fin_received || c->state == TCP_CLOSED;
}

static bool stream_writable(ksocket *k)
{
    net_tcp_conn *c = conn(k);

    return !c || c->state == TCP_CLOSED || NET_TCP_BUFFER - c->send_length > 0;
}

static bool datagram_waiting(ksocket *k) { return k->length > 0 || k->error; }

/** Takes a connected UDP socket's error, which is told once. */
static int64_t take_error(ksocket *k)
{
    int64_t error = k->error;

    k->error = 0;
    return error;
}

/** Copies @p size bytes into a UDP socket's queue, a ring, at @p offset from its head. */
static void queue_write(ksocket *k, uint32_t offset, const uint8_t *in, size_t size)
{
    uint32_t at    = (k->head + offset) % UDP_QUEUE;
    size_t   first = UDP_QUEUE - at < size ? UDP_QUEUE - at : size;

    base_memcpy(k->queue + at, in, first);
    base_memcpy(k->queue, in + first, size - first);
}

/** Copies @p size bytes out of it. */
static void queue_read(const ksocket *k, uint32_t offset, uint8_t *out, size_t size)
{
    uint32_t at    = (k->head + offset) % UDP_QUEUE;
    size_t   first = UDP_QUEUE - at < size ? UDP_QUEUE - at : size;

    base_memcpy(out, k->queue + at, first);
    base_memcpy(out + first, k->queue, size - first);
}

/** Queues a datagram for a UDP socket. */
static void udp_handler(net_stack *s, void *context, const net_udp_datagram *d)
{
    ksocket *k = context;

    if(!k->used || !k->queue || d->length > DATAGRAM_MAX) return;

    // A connected socket takes only its peer's.
    if(k->remote && (d->source != k->remote || d->source_port != k->remote_port)) return;

    uint32_t need = RECORD_HEADER + (uint32_t)d->length;

    if(UDP_QUEUE - k->length < need)
    {
        s->udp_queue_full++;
        return;
    }

    uint8_t header[RECORD_HEADER];

    net_put32(header, d->source);
    net_put16(header + 4, d->source_port);
    net_put16(header + 6, (uint16_t)d->length);
    queue_write(k, k->length, header, RECORD_HEADER);
    queue_write(k, k->length + RECORD_HEADER, d->data, d->length);
    k->length += need;
}

/**
 * Keeps what an ICMP error about a datagram to a connected socket's peer says (RFC 1122, 4.1.3.3), for its next call,
 * as BSD's sockets do: a port or a protocol that is not there refuses, anything else does not reach. A socket that is
 * not connected hears nothing of them, as it could not tell which of its datagrams they were about.
 */
static void udp_error(net_stack *s, void *context, const net_icmp_error *e)
{
    (void)s;

    ksocket *k = context;

    // The datagram that needed fragments is lost, as any can be: the program sends again.
    if(!k->used || !k->remote || e->destination != k->remote || e->destination_port != k->remote_port ||
       (e->type == NET_ICMP_UNREACHABLE && e->code == NET_ICMP_NEEDS_FRAGMENTING))
        return;

    k->error = e->type == NET_ICMP_UNREACHABLE &&
                       (e->code == NET_ICMP_PROTOCOL_UNREACHABLE || e->code == NET_ICMP_PORT_UNREACHABLE)
                   ? SYSCALL_ERROR(DOS64_E_CONNECTION_REFUSED)
                   : SYSCALL_ERROR(DOS64_E_HOST_UNREACHABLE);
}

static int64_t bind_udp(ksocket *k, uint16_t port)
{
    net_stack *s     = ipstack_stack();
    uint16_t   bound = net_udp_bind(s, port, udp_handler, k);

    if(!bound) return SYSCALL_ERROR(DOS64_E_ADDRESS_IN_USE);

    net_udp_set_error_handler(s, bound, udp_error);
    k->port = bound;
    return 0;
}

static void close_socket(ksocket *k)
{
    net_stack *s = ipstack_stack();

    if(k->type == DOS64_SOCKET_STREAM && k->tcp >= 0)
        net_tcp_close(s, k->tcp);
    else if(k->type == DOS64_SOCKET_DATAGRAM && k->port)
        net_udp_unbind(s, k->port);

    for(int i = 0; i < DOS64_SOCKET_MEMBERSHIPS; i++)
        if(k->groups[i]) net_multicast_leave(s, k->groups[i]);

    kfree(k->queue);
    base_memset(k, 0, sizeof(*k));
}

static int64_t new_socket(uint8_t type)
{
    for(int i = 0; i < SOCKETS; i++)
        if(!sockets[i].used)
        {
            ksocket *k = &sockets[i];

            base_memset(k, 0, sizeof(*k));
            k->used  = true;
            k->owner = owner_id();
            k->type  = type;
            k->tcp   = -1;

            k->group_ttl  = 1;
            k->group_loop = true;

            if(type == DOS64_SOCKET_DATAGRAM && (k->queue = kmalloc(UDP_QUEUE)) == NULL)
            {
                k->used = false;
                return SYSCALL_ERROR(DOS64_E_NO_MEMORY);
            }

            return i;
        }

    return SYSCALL_ERROR(DOS64_E_TOO_MANY_OPEN);
}

static int64_t sys_socket(syscall_frame *frame)
{
    uint64_t type = SYSCALL_ARG0(frame);

    if(type != DOS64_SOCKET_STREAM && type != DOS64_SOCKET_DATAGRAM) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    return new_socket((uint8_t)type);
}

static int64_t sys_connect(syscall_frame *frame)
{
    ksocket *k       = get((int64_t)SYSCALL_ARG0(frame));
    uint32_t address = (uint32_t)SYSCALL_ARG1(frame);
    uint16_t port    = (uint16_t)SYSCALL_ARG2(frame);

    if(!k) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    if(k->type == DOS64_SOCKET_DATAGRAM)
    {
        k->remote      = address;
        k->remote_port = port;
        k->error       = 0;
        return k->port ? 0 : bind_udp(k, 0);
    }

    if(k->tcp >= 0) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    net_stack *s = ipstack_stack();
    uint32_t   next_hop;

    if(net_route(s, address, &next_hop) < 0) return SYSCALL_ERROR(DOS64_E_HOST_UNREACHABLE);

    // From the port dos64_bind() gave it, when it did.
    if(k->port && !net_tcp_port_free(s, k->port, address, port)) return SYSCALL_ERROR(DOS64_E_ADDRESS_IN_USE);

    if((k->tcp = k->port ? net_tcp_connect_port(s, address, port, k->port) : net_tcp_connect(s, address, port)) < 0)
        return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    k->remote      = address;
    k->remote_port = port;

    // A socket that does not wait connects in the background: DOS64_POLL_WRITE says when.
    if(k->nonblocking) return SYSCALL_ERROR(DOS64_E_WOULD_BLOCK);

    int64_t r = wait_for(k, connected_or_failed);

    if(r < 0)
    {
        net_tcp_abort(s, k->tcp);
        k->tcp = -1;
        return r;
    }

    net_tcp_conn *c = conn(k);

    if(!c || c->state == TCP_CLOSED)
    {
        r = c ? error_of(c->error) : SYSCALL_ERROR(DOS64_E_CONNECTION_RESET);
        net_tcp_close(s, k->tcp);
        k->tcp = -1;
        return r;
    }

    return 0;
}

bool sockets_port_bound(uint16_t port)
{
    for(int i = 0; i < SOCKETS; i++)
        if(sockets[i].used && sockets[i].type == DOS64_SOCKET_STREAM && sockets[i].port == port) return true;

    return false;
}

/** Whether a socket or a connection, a listener's or one in TIME-WAIT included, has the TCP port. */
static bool stream_port_taken(uint16_t port)
{
    net_stack *s = ipstack_stack();

    for(int i = 0; i < s->tcp_limit; i++)
        if(s->tcp[i].used && s->tcp[i].local_port == port) return true;

    return sockets_port_bound(port);
}

/** A TCP port nobody has, from the ephemeral ones, or 0: where the search starts changes with each boot and call. */
static uint16_t free_stream_port(void)
{
    static uint16_t offset;

    if(!offset) offset = (uint16_t)(timer_ticks() % EPHEMERAL_PORTS);

    for(int tries = 0; tries < EPHEMERAL_PORTS; tries++)
    {
        uint16_t port = (uint16_t)(EPHEMERAL_FIRST + offset);

        offset = (uint16_t)((offset + 1) % EPHEMERAL_PORTS);

        if(!stream_port_taken(port)) return port;
    }

    return 0;
}

static int64_t sys_bind(syscall_frame *frame)
{
    ksocket *k    = get((int64_t)SYSCALL_ARG0(frame));
    uint16_t port = (uint16_t)SYSCALL_ARG1(frame);

    if(!k) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    if(k->port || k->tcp >= 0) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    if(k->type == DOS64_SOCKET_DATAGRAM) return bind_udp(k, port);

    // 0 asks for any port, which listen() and connect() then use, as with a datagram socket.
    if(port == 0) port = free_stream_port();
    // One named may have connections in TIME-WAIT: a server that starts again listens at once.
    else if(!net_tcp_port_listenable(ipstack_stack(), port) || sockets_port_bound(port))
        port = 0;

    if(port == 0) return SYSCALL_ERROR(DOS64_E_ADDRESS_IN_USE);

    k->port = port;
    return 0;
}

static int64_t sys_listen(syscall_frame *frame)
{
    ksocket *k = get((int64_t)SYSCALL_ARG0(frame));

    if(!k) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    if(k->type != DOS64_SOCKET_STREAM || !k->port || k->tcp >= 0) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    uint64_t backlog = SYSCALL_ARG1(frame);

    if((k->tcp = net_tcp_listen(ipstack_stack(), k->port, (uint16_t)(backlog > 8 ? 8 : backlog))) < 0)
        return SYSCALL_ERROR(DOS64_E_ADDRESS_IN_USE);

    k->listening = true;
    return 0;
}

static int64_t sys_accept(syscall_frame *frame)
{
    ksocket *k = get((int64_t)SYSCALL_ARG0(frame));

    if(!k) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    if(!k->listening) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    int64_t r = wait_for(k, can_accept);

    if(r < 0) return r;

    net_stack *s      = ipstack_stack();
    int64_t    number = new_socket(DOS64_SOCKET_STREAM);

    if(number < 0) return number;

    ksocket *n = &sockets[number];

    n->tcp         = net_tcp_accept(s, k->tcp);
    n->port        = k->port;
    n->remote      = s->tcp[n->tcp].remote;
    n->remote_port = s->tcp[n->tcp].remote_port;
    n->timeout     = k->timeout;

    if(SYSCALL_ARG1(frame))
    {
        dos64_net_peer peer = {n->remote, n->remote_port, 0};

        if((r = user_write((void *)SYSCALL_ARG1(frame), &peer, sizeof(peer))) < 0)
        {
            close_socket(n);
            return r;
        }
    }

    return number;
}

static int64_t send_datagram(ksocket *k, const void *buffer, uint64_t length, uint32_t address, uint16_t port)
{
    if(length > DATAGRAM_MAX) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(address == NET_IPV4_BROADCAST && !k->broadcast) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    int64_t r;

    if(!k->port && (r = bind_udp(k, 0)) < 0) return r;

    if((r = user_read(datagram, buffer, length)) < 0) return r;

    net_stack *s    = ipstack_stack();
    net_result sent = net_is_multicast(address)
                          ? net_udp_send_group(s, k->port, address, port, datagram, length, k->group_ttl, k->group_loop)
                          : net_udp_send(s, -1, 0, k->port, address, port, datagram, length);

    switch(sent)
    {
        case NET_NO_ROUTE:
            return SYSCALL_ERROR(DOS64_E_HOST_UNREACHABLE);
        case NET_TOO_BIG:
            return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);
        default:
            return (int64_t)length;
    }
}

static int64_t sys_send(syscall_frame *frame)
{
    ksocket       *k      = get((int64_t)SYSCALL_ARG0(frame));
    const uint8_t *buffer = (const uint8_t *)SYSCALL_ARG1(frame);
    uint64_t       length = SYSCALL_ARG2(frame);

    if(!k) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    if(k->type == DOS64_SOCKET_DATAGRAM)
    {
        if(!k->remote) return SYSCALL_ERROR(DOS64_E_NOT_CONNECTED);

        return k->error ? take_error(k) : send_datagram(k, buffer, length, k->remote, k->remote_port);
    }

    if(k->tcp < 0 || k->listening) return SYSCALL_ERROR(DOS64_E_NOT_CONNECTED);

    net_stack *s    = ipstack_stack();
    uint64_t   done = 0;

    // The program's bytes go into the connection's buffer, a piece at a time, as room frees.
    while(done < length)
    {
        uint8_t  piece[1024];
        uint64_t size = length - done < sizeof(piece) ? length - done : sizeof(piece);
        uint32_t room = net_tcp_writable(s, k->tcp);

        if(room == 0 || !conn(k) || conn(k)->state == TCP_CLOSED)
        {
            net_tcp_conn *c = conn(k);

            if(!c || c->state == TCP_CLOSED) return done ? (int64_t)done : error_of(c ? c->error : TCP_ERROR_RESET);

            int64_t r = wait_for(k, stream_writable);

            if(r < 0) return done ? (int64_t)done : r;

            continue;
        }

        if(size > room) size = room;

        int64_t r = user_read(piece, buffer + done, size);

        if(r < 0) return done ? (int64_t)done : r;

        int n = net_tcp_send(s, k->tcp, piece, size);

        if(n < 0) return done ? (int64_t)done : error_of(conn(k) ? conn(k)->error : TCP_ERROR_NONE);

        done += (uint64_t)n;
    }

    return (int64_t)done;
}

/** Takes the next datagram: its length, cut to @p length, with who sent it. */
static int64_t take_datagram(ksocket *k, uint8_t *buffer, uint64_t length, dos64_net_peer *from)
{
    uint8_t header[RECORD_HEADER];

    queue_read(k, 0, header, RECORD_HEADER);

    uint16_t size = net_get16(header + 6);
    uint16_t copy = (uint16_t)(size < length ? size : length);

    queue_read(k, RECORD_HEADER, datagram, copy);

    k->head = (k->head + RECORD_HEADER + size) % UDP_QUEUE;
    k->length -= RECORD_HEADER + size;
    from->address = net_get32(header);
    from->port    = net_get16(header + 4);

    int64_t r = user_write(buffer, datagram, copy);

    return r < 0 ? r : copy;
}

static int64_t receive(ksocket *k, uint8_t *buffer, uint64_t length, void *from_user)
{
    int64_t r;

    if(k->type == DOS64_SOCKET_DATAGRAM)
    {
        dos64_net_peer from = {0};

        if((r = wait_for(k, datagram_waiting)) < 0) return r;

        // What came is read before the error.
        if(!k->length) return take_error(k);

        if((r = take_datagram(k, buffer, length, &from)) < 0) return r;

        if(from_user)
        {
            int64_t w = user_write(from_user, &from, sizeof(from));

            if(w < 0) return w;
        }

        return r;
    }

    if(k->tcp < 0 || k->listening) return SYSCALL_ERROR(DOS64_E_NOT_CONNECTED);

    if((r = wait_for(k, stream_readable)) < 0) return r;

    net_tcp_conn *c = conn(k);

    if(!c) return SYSCALL_ERROR(DOS64_E_NOT_CONNECTED);

    if(c->receive_length == 0) return c->fin_received || c->error == TCP_ERROR_NONE ? 0 : error_of(c->error);

    uint8_t  piece[1024];
    uint64_t done = 0;

    while(done < length && c->receive_length)
    {
        uint64_t size = length - done < sizeof(piece) ? length - done : sizeof(piece);
        int      n    = net_tcp_receive(ipstack_stack(), k->tcp, piece, size);

        if(n <= 0) break;

        if((r = user_write(buffer + done, piece, (size_t)n)) < 0) return r;

        done += (uint64_t)n;
    }

    if(from_user)
    {
        dos64_net_peer from = {k->remote, k->remote_port, 0};

        if((r = user_write(from_user, &from, sizeof(from))) < 0) return r;
    }

    return (int64_t)done;
}

/** A stream's received data, as receive() gives it, but left where it is. */
static int64_t peek(ksocket *k, uint8_t *buffer, uint64_t length)
{
    int64_t r;

    if(k->type != DOS64_SOCKET_STREAM) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    if(k->tcp < 0 || k->listening) return SYSCALL_ERROR(DOS64_E_NOT_CONNECTED);

    if((r = wait_for(k, stream_readable)) < 0) return r;

    net_tcp_conn *c = conn(k);

    if(!c) return SYSCALL_ERROR(DOS64_E_NOT_CONNECTED);

    if(c->receive_length == 0) return c->fin_received || c->error == TCP_ERROR_NONE ? 0 : error_of(c->error);

    uint8_t  piece[1024];
    uint64_t done = 0;

    while(done < length)
    {
        uint64_t size = length - done < sizeof(piece) ? length - done : sizeof(piece);
        int      n    = net_tcp_peek(ipstack_stack(), k->tcp, (size_t)done, piece, size);

        if(n <= 0) break;

        if((r = user_write(buffer + done, piece, (size_t)n)) < 0) return r;

        done += (uint64_t)n;
    }

    return (int64_t)done;
}

static int64_t sys_peek(syscall_frame *frame)
{
    ksocket *k = get((int64_t)SYSCALL_ARG0(frame));

    return k ? peek(k, (uint8_t *)SYSCALL_ARG1(frame), SYSCALL_ARG2(frame)) : SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);
}

static int64_t sys_receive(syscall_frame *frame)
{
    ksocket *k = get((int64_t)SYSCALL_ARG0(frame));

    return k ? receive(k, (uint8_t *)SYSCALL_ARG1(frame), SYSCALL_ARG2(frame), NULL)
             : SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);
}

static int64_t sys_send_to(syscall_frame *frame)
{
    ksocket *k = get((int64_t)SYSCALL_ARG0(frame));

    if(!k) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    if(k->type != DOS64_SOCKET_DATAGRAM) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    return send_datagram(k, (const void *)SYSCALL_ARG1(frame), SYSCALL_ARG2(frame), (uint32_t)SYSCALL_ARG3(frame),
                         (uint16_t)SYSCALL_ARG4(frame));
}

static int64_t sys_receive_from(syscall_frame *frame)
{
    ksocket *k = get((int64_t)SYSCALL_ARG0(frame));

    return k ? receive(k, (uint8_t *)SYSCALL_ARG1(frame), SYSCALL_ARG2(frame), (void *)SYSCALL_ARG3(frame))
             : SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);
}

static int64_t sys_shutdown(syscall_frame *frame)
{
    ksocket *k = get((int64_t)SYSCALL_ARG0(frame));

    if(!k) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    if(k->type != DOS64_SOCKET_STREAM || k->tcp < 0 || k->listening) return SYSCALL_ERROR(DOS64_E_NOT_CONNECTED);

    net_tcp_shutdown(ipstack_stack(), k->tcp);
    return 0;
}

static int64_t sys_close(syscall_frame *frame)
{
    ksocket *k = get((int64_t)SYSCALL_ARG0(frame));

    if(!k) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    close_socket(k);
    return 0;
}

/** Joins or leaves a multicast group for a datagram socket. */
static int64_t set_group(ksocket *k, uint32_t group, bool join)
{
    if(k->type != DOS64_SOCKET_DATAGRAM) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    if(!net_is_multicast(group)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    int at = -1, free = -1;

    for(int i = 0; i < DOS64_SOCKET_MEMBERSHIPS; i++)
        if(k->groups[i] == group)
            at = i;
        else if(!k->groups[i] && free < 0)
            free = i;

    if(!join)
    {
        if(at < 0) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

        net_multicast_leave(ipstack_stack(), group);
        k->groups[at] = 0;
        return 0;
    }

    if(at >= 0) return SYSCALL_ERROR(DOS64_E_ADDRESS_IN_USE);

    if(free < 0 || !net_multicast_join(ipstack_stack(), group)) return SYSCALL_ERROR(DOS64_E_TOO_MANY_OPEN);

    k->groups[free] = group;
    return 0;
}

static int64_t sys_set_option(syscall_frame *frame)
{
    ksocket *k     = get((int64_t)SYSCALL_ARG0(frame));
    uint32_t value = (uint32_t)SYSCALL_ARG2(frame);

    if(!k) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    switch(SYSCALL_ARG1(frame))
    {
        case DOS64_SOCKET_NONBLOCKING:
            k->nonblocking = value != 0;
            return 0;
        case DOS64_SOCKET_TIMEOUT:
            k->timeout = value;
            return 0;
        case DOS64_SOCKET_BROADCAST:
            k->broadcast = value != 0;
            return 0;
        case DOS64_SOCKET_JOIN_GROUP:
            return set_group(k, value, true);
        case DOS64_SOCKET_LEAVE_GROUP:
            return set_group(k, value, false);
        case DOS64_SOCKET_MULTICAST_TTL:
            if(value > 255) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

            k->group_ttl = (uint8_t)value;
            return 0;
        case DOS64_SOCKET_MULTICAST_LOOP:
            k->group_loop = value != 0;
            return 0;
        default:
            return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);
    }
}

/** What holds for @p k of DOS64_POLL_*. */
static uint16_t events_of(ksocket *k)
{
    uint16_t events = 0;

    if(k->type == DOS64_SOCKET_DATAGRAM)
        return (uint16_t)((k->length ? DOS64_POLL_READ : 0) | (k->error ? DOS64_POLL_ERROR | DOS64_POLL_READ : 0) |
                          DOS64_POLL_WRITE);

    if(k->listening) return can_accept(k) ? DOS64_POLL_READ : 0;

    net_tcp_conn *c = conn(k);

    if(!c) return k->tcp >= 0 ? DOS64_POLL_ERROR : 0;

    if(c->receive_length || c->fin_received) events |= DOS64_POLL_READ;

    if(c->fin_received) events |= DOS64_POLL_HANGUP;

    if(c->state == TCP_CLOSED)
        events |= c->error ? DOS64_POLL_ERROR | DOS64_POLL_READ : DOS64_POLL_HANGUP;
    else if(c->state != TCP_SYN_SENT && c->state != TCP_SYN_RECEIVED && net_tcp_writable(ipstack_stack(), k->tcp) &&
            !c->fin_queued)
        events |= DOS64_POLL_WRITE;

    return events;
}

static int64_t sys_poll(syscall_frame *frame)
{
    dos64_net_poll *user  = (dos64_net_poll *)SYSCALL_ARG0(frame);
    uint64_t        count = SYSCALL_ARG1(frame);
    uint32_t        ms    = (uint32_t)SYSCALL_ARG2(frame);
    dos64_net_poll  few[POLL_ON_STACK], *entries = few;
    int64_t         r;

    if(count > SOCKETS) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    // A long list does not fit on the kernel's stack.
    if(count > POLL_ON_STACK && (entries = kmalloc(count * sizeof(dos64_net_poll))) == NULL)
        return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    if((r = user_read(entries, user, count * sizeof(dos64_net_poll))) < 0) goto done;

    uint64_t until = ms == WAIT_FOREVER ? 0 : timer_ticks() + ms;
    int64_t  ready;

    for(;;)
    {
        ready = 0;

        for(uint64_t i = 0; i < count; i++)
        {
            ksocket *k = get(entries[i].socket);

            entries[i].revents =
                k ? (uint16_t)(events_of(k) & (entries[i].events | DOS64_POLL_ERROR | DOS64_POLL_HANGUP))
                  : DOS64_POLL_ERROR;

            if(entries[i].revents) ready++;
        }

        if(ready || (until && timer_ticks() >= until) || ms == 0) break;

        if(con_break_pending())
        {
            r = SYSCALL_ERROR(DOS64_E_INTERRUPTED);
            goto done;
        }

        kernel_wait();
    }

    if((r = user_write(user, entries, count * sizeof(dos64_net_poll))) >= 0) r = ready;

done:
    if(entries != few) kfree(entries);

    return r;
}

static int64_t sys_socket_info(syscall_frame *frame)
{
    ksocket *k = get((int64_t)SYSCALL_ARG0(frame));

    if(!k) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    dos64_net_socket_info info = {.size = sizeof(info), .type = k->type};
    net_tcp_conn         *c    = conn(k);
    uint32_t              size;
    int64_t               r = user_read(&size, (void *)SYSCALL_ARG1(frame), sizeof(size));

    if(r < 0) return r;

    if(size < sizeof(size)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    info.local.port    = c ? c->local_port : k->port;
    info.local.address = c ? c->local : 0;
    info.remote        = (dos64_net_peer){k->remote, k->remote_port, 0};

    if(c)
    {
        info.state    = (uint8_t)c->state;
        info.readable = c->receive_length;
        info.writable = net_tcp_writable(ipstack_stack(), k->tcp);
    }
    else if(k->type == DOS64_SOCKET_DATAGRAM)
        info.readable = k->length;

    return user_write((void *)SYSCALL_ARG1(frame), &info, size < sizeof(info) ? size : sizeof(info));
}

void sockets_process_ended(uint64_t owner)
{
    for(int i = 0; i < SOCKETS; i++)
        if(sockets[i].used && sockets[i].owner == owner) close_socket(&sockets[i]);
}

void sockets_syscalls_init(void)
{
    syscall_register(DOS64_SYS_NET_SOCKET, sys_socket);
    syscall_register(DOS64_SYS_NET_CONNECT, sys_connect);
    syscall_register(DOS64_SYS_NET_BIND, sys_bind);
    syscall_register(DOS64_SYS_NET_LISTEN, sys_listen);
    syscall_register(DOS64_SYS_NET_ACCEPT, sys_accept);
    syscall_register(DOS64_SYS_NET_SEND, sys_send);
    syscall_register(DOS64_SYS_NET_RECEIVE, sys_receive);
    syscall_register(DOS64_SYS_NET_PEEK, sys_peek);
    syscall_register(DOS64_SYS_NET_SEND_TO, sys_send_to);
    syscall_register(DOS64_SYS_NET_RECEIVE_FROM, sys_receive_from);
    syscall_register(DOS64_SYS_NET_SHUTDOWN, sys_shutdown);
    syscall_register(DOS64_SYS_NET_CLOSE, sys_close);
    syscall_register(DOS64_SYS_NET_SET_OPTION, sys_set_option);
    syscall_register(DOS64_SYS_NET_POLL, sys_poll);
    syscall_register(DOS64_SYS_NET_SOCKET_INFO, sys_socket_info);
}