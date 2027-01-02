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
 * @file stack.h
 * @brief DOS64's TCP/IP stack: its interfaces, Ethernet, ARP and IPv4.
 *
 * The stack is an object without a heap or globals, so that the kernel runs one and the host's tests drive others: the
 * platform sends frames and tells the time, and the stack is given the frames received and a tick now and then. One
 * thing runs at a time, so it takes no locks.
 */

#ifndef DOS64_NET_STACK_H
#define DOS64_NET_STACK_H

#include <net/wire.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define NET_MAX_INTERFACES   8
/** The slot of the loopback interface, which no card has: after the cards', so that the loops over those miss it. */
#define NET_LOOPBACK         NET_MAX_INTERFACES
#define NET_LOOPBACK_QUEUE   1048576  ///< Bytes of packets that may wait on it; those past them are dropped.
#define NET_MULTICAST_GROUPS 32       ///< Groups joined at a time.
#define NET_ARP_ENTRIES      32
#define NET_ARP_TRIES        3     ///< Requests before an address is given up.
#define NET_ARP_RETRY_MS     1000  ///< Between them.
#define NET_ARP_LIFE_MS      600000
#define NET_ARP_HELD         8    ///< Frames that wait for ARP, for any address.
#define NET_TICK_MS          100  ///< How often net_tick() wants to be called.

    typedef struct net_stack net_stack;

    /** What the stack needs of the system. */
    typedef struct
    {
        /** Sends @p frame, from its destination address, on the interface the platform calls @p index. */
        bool (*transmit)(void *context, int index, const void *frame, size_t length);

        /** Milliseconds from any start. */
        uint64_t (*milliseconds)(void *context);

        void *context;

        /** Memory for TCP's buffers, which may be NULL: TCP then has none to work with. */
        void *(*allocate)(void *context, size_t bytes);
        void (*release)(void *context, void *block);

        /** Says, if not NULL, that packets wait on the loopback interface, for net_loopback_run() to be called soon. */
        void (*looped)(void *context);
    } net_platform;

    typedef enum
    {
        NET_OK,
        NET_QUEUED,    ///< It waits for ARP to find the next hop.
        NET_NO_ROUTE,  ///< No interface is configured to reach it.
        NET_TOO_BIG,   ///< Larger than an IPv4 datagram can be, or than what its protocol sends.
        NET_DROPPED,   ///< The card or the ARP queue had no room.
        NET_INVALID,
    } net_result;

    /** What an interface counted. */
    typedef struct
    {
        uint64_t ipv4_in, ipv4_out, ipv4_bad, ipv4_fragments, ipv4_not_ours, arp_in, arp_out, unknown_type;
        uint64_t ipv4_reassembled;     ///< Datagrams put together from the fragments counted in ipv4_fragments.
        uint64_t ipv4_fragments_lost;  ///< Fragments refused, or dropped with a datagram never completed.
        uint64_t ipv4_fragments_out;   ///< Fragments sent, of datagrams larger than the MTU.
    } net_counters;

    typedef struct
    {
        bool         used;
        int          index;  ///< The platform's.
        uint8_t      mac[6];
        uint16_t     mtu;
        uint32_t     address;  ///< 0 while it has none.
        uint32_t     netmask;
        uint32_t     router;
        net_counters counters;
    } net_interface;

    typedef enum
    {
        ARP_FREE,
        ARP_PENDING,
        ARP_RESOLVED,
    } net_arp_state;

    typedef struct
    {
        net_arp_state state;
        int           slot;  ///< Of the interface.
        uint32_t      address;
        uint8_t       mac[6];
        uint8_t       tries;
        uint64_t      when;  ///< Learned, or the last request.
    } net_arp_entry;

    /** A frame that waits for ARP to find its next hop's address. */
    typedef struct
    {
        int8_t   entry;  ///< Of the ARP table, or -1 when the slot is free.
        uint16_t length;
        uint32_t order;  ///< Frames go in the order they were sent.
        uint8_t  data[NET_ETHER_MAX];
    } net_arp_held;

    /** An IPv4 packet received, for the protocols. */
    typedef struct
    {
        int            slot;  ///< Of the interface it came in on.
        uint32_t       source, destination;
        uint8_t        protocol, ttl, tos;
        const uint8_t *header;  ///< Its IPv4 header, header_length bytes.
        size_t         header_length;
        const uint8_t *payload;
        size_t         length;
        bool           broadcast;  ///< Sent to a broadcast address, or to a group.
    } net_ipv4_packet;

#define NET_IPV4_MAX       65535  ///< An IPv4 datagram, with its header (RFC 791).
#define NET_REASSEMBLIES   4      ///< Datagrams put together from their fragments at a time; the oldest gives way.
#define NET_REASSEMBLY_MS  30000  ///< How long one waits for its fragments.
#define NET_FRAGMENT_BLOCK 8      ///< Fragments are told in blocks of 8 bytes.

    /** A datagram that comes in fragments, until it has them all (RFC 791, RFC 815). */
    typedef struct
    {
        bool     used;
        uint32_t source, destination;
        uint16_t id;
        uint8_t  protocol;
        int      slot;  ///< The interface its first fragment came by.
        uint64_t started;
        uint32_t total;  ///< Its payload's length, 0 until the last fragment has come.
        uint32_t fragments;
        bool     first;  ///< The fragment at offset 0 has come: the header is its.
        uint8_t  header[60];
        uint8_t  header_length;
        uint8_t  have[NET_IPV4_MAX / NET_FRAGMENT_BLOCK / 8 + 1];  ///< A bit for each block that has come.
        uint8_t  data[NET_IPV4_MAX];
    } net_reassembly;

    /** A multicast group the computer is in, on every card. */
    typedef struct
    {
        uint32_t address;
        uint16_t members;                        ///< How many joined it: 0 for a free place.
        uint64_t report_at[NET_MAX_INTERFACES];  ///< When its IGMP report is due on each card, or 0.
    } net_group;

    /** An IPv4 packet that waits on the loopback interface; the memory is the platform's. */
    typedef struct net_looped
    {
        struct net_looped *next;
        uint16_t           length;
        uint8_t            data[];
    } net_looped;

    /** Handles one protocol's packets. */
    typedef void (*net_protocol_handler)(net_stack *stack, void *context, const net_ipv4_packet *packet);

    /** An ICMP message for the program that sent echo requests: a reply, or an error about one of its requests. */
    typedef struct
    {
        uint8_t        type;  ///< NET_ICMP_ECHO_REPLY, NET_ICMP_UNREACHABLE or NET_ICMP_TIME_EXCEEDED.
        uint8_t        code;
        uint32_t       from;
        uint16_t       id, sequence;
        uint8_t        ttl;
        const uint8_t *data;  ///< A reply's data.
        size_t         length;
    } net_icmp_event;

    typedef void (*net_icmp_handler)(void *context, const net_icmp_event *event);

#define NET_ICMP_NET_UNREACHABLE      0
#define NET_ICMP_HOST_UNREACHABLE     1
#define NET_ICMP_PROTOCOL_UNREACHABLE 2
#define NET_ICMP_PORT_UNREACHABLE     3
#define NET_ICMP_NEEDS_FRAGMENTING    4  ///< And the datagram said not to (RFC 1191).

    /**
     * An ICMP error about a TCP segment or a UDP datagram this stack sent (RFC 792, RFC 1122 3.2.2), for the protocol
     * that sent it: what the error quotes of it.
     */
    typedef struct
    {
        uint8_t        type;  ///< NET_ICMP_UNREACHABLE or NET_ICMP_TIME_EXCEEDED.
        uint8_t        code;
        uint32_t       from;                 ///< The router or host that sent the error.
        uint32_t       source, destination;  ///< The quoted datagram's.
        uint16_t       source_port, destination_port;
        uint16_t       mtu;        ///< NET_ICMP_NEEDS_FRAGMENTING: the next hop's MTU, 0 when the router did not say.
        uint16_t       sent;       ///< The quoted datagram's length, as it was sent.
        const uint8_t *transport;  ///< Its first bytes past its IPv4 header: 8 at least.
        size_t         length;
    } net_icmp_error;

    /** A UDP datagram received. */
    typedef struct
    {
        int            slot;
        uint32_t       source, destination;
        uint16_t       source_port, destination_port;
        const uint8_t *data;
        size_t         length;
        bool           broadcast;
    } net_udp_datagram;

    /** Handles the datagrams for a UDP port. */
    typedef void (*net_udp_handler)(net_stack *stack, void *context, const net_udp_datagram *datagram);

    /** Handles the ICMP errors about what a UDP port sent, with its datagram handler's context. */
    typedef void (*net_udp_error_handler)(net_stack *stack, void *context, const net_icmp_error *error);

#define NET_UDP_PORTS  16
#define NET_UDP_HEADER 8

#define NET_TCP_CONNECTIONS 2048  ///< Listeners and connections in TIME-WAIT included.
#define NET_TCP_BUFFER      262144  ///< Each way, per connection.
#define NET_TCP_HEADER      20
#define NET_TCP_WSCALE      2   ///< The window's scale offered (RFC 7323): windows of up to 65535 << 2, the buffer.
#define NET_TCP_ACK_DELAY   40  ///< A lone segment's ACK waits at most this long, in ms, and for the tick after it.
#define NET_TCP_HOLES       8   ///< Runs of data that came after a gap, kept until the gap is filled.
#define NET_TCP_SACK_BLOCKS 3   ///< Of them, how many an ACK tells the peer of (RFC 2018).
#define NET_TCP_SACKED      16  ///< Runs the peer has told it holds, that the sender keeps (RFC 6675's scoreboard).
#define NET_TCP_DUPTHRESH   3   ///< Duplicate ACKs that tell of a loss (RFC 5681, RFC 6675's DupThresh).

// The reserved ports a connection may come from, as BSD's bindresvport() gives them.
#define NET_TCP_RESERVED_FIRST 512
#define NET_TCP_RESERVED_LAST  1023
#define NET_TCP_NO_PORT        (-2)  ///< net_tcp_connect_reserved(): every reserved port is taken.

    /** A run of sequence numbers: the first, and the one after the last. */
    typedef struct
    {
        uint32_t start, end;
    } net_tcp_range;

    /** What the peer told with SACK it holds past the cumulative ACK: runs in order, apart from one another. */
    typedef struct
    {
        net_tcp_range run[NET_TCP_SACKED];
        uint8_t       count;
    } net_tcp_scoreboard;

    typedef enum
    {
        TCP_CLOSED,
        TCP_LISTEN,
        TCP_SYN_SENT,
        TCP_SYN_RECEIVED,
        TCP_ESTABLISHED,
        TCP_FIN_WAIT_1,
        TCP_FIN_WAIT_2,
        TCP_CLOSE_WAIT,
        TCP_CLOSING,
        TCP_LAST_ACK,
        TCP_TIME_WAIT,
    } net_tcp_state;

    typedef enum
    {
        TCP_ERROR_NONE,
        TCP_ERROR_REFUSED,   ///< The peer answered the SYN with a reset.
        TCP_ERROR_RESET,     ///< The peer reset the connection.
        TCP_ERROR_TIMEOUT,   ///< The peer stopped answering.
        TCP_ERROR_NO_ROUTE,  ///< A router or the peer said the peer cannot be reached (ICMP).
    } net_tcp_error;

    /** A TCP connection, or a listener (RFC 793). */
    typedef struct
    {
        bool          used;
        net_tcp_state state;
        net_tcp_error error;
        net_tcp_error soft_error;   ///< The last ICMP error about it, told if it times out (RFC 1122, 4.2.3.9).
        bool          user_closed;  ///< The program is done with it: it goes once the connection ends.
        bool          fin_queued;   ///< The program shut sending down.
        bool          fin_sent;
        bool          fin_received;
        bool          accepted;
        int16_t       listener;  ///< The listener a connection came from, or -1.
        uint16_t      backlog;   ///< A listener's.

        uint32_t local, remote;
        uint16_t local_port, remote_port;

        // Sending.
        uint32_t iss, snd_una, snd_nxt, snd_wnd, snd_wl1, snd_wl2, snd_max;
        uint32_t send_base;  ///< The sequence number of the first byte kept, at send_head.
        uint16_t mss;
        uint8_t *send_buffer;  ///< A ring.
        uint32_t send_head, send_length;
        uint8_t  snd_scale;  ///< The peer's windows are shifted by it (RFC 7323), 0 when either side has none.

        // Receiving.
        uint32_t irs, rcv_nxt;
        uint8_t *receive_buffer;
        uint32_t receive_head, receive_length;
        uint32_t window_sent;  ///< The window last advertised, in bytes.
        uint32_t rcv_adv;      ///< The window's right edge last advertised.
        uint8_t  rcv_scale;    ///< The windows advertised are shifted by it, 0 when the peer has no window scale.
        bool     scale_seen;   ///< The peer's SYN had the window scale option.
        uint8_t  ack_pending;  ///< Segments taken and not acknowledged yet (RFC 1122's delayed ACK).
        bool     sack_seen;    ///< The peer's SYN permitted selective acknowledgements (RFC 2018).

        /** What came after a gap, already in the receive buffer past rcv_nxt; the run that last grew is first. */
        struct
        {
            uint32_t start, end;  ///< Sequence numbers: the first byte, and the one after the last.
        } early[NET_TCP_HOLES];

        uint8_t  early_count;
        uint64_t ack_at;  ///< When their ACK goes at the latest.

        // Timers and congestion.
        uint64_t rto_at;  ///< 0 when off.
        uint64_t persist_at;
        uint64_t time_wait_until;
        uint32_t rto, srtt, rttvar;
        bool     timing;
        uint32_t timed_seq;
        uint64_t timed_at;
        uint8_t  retries;
        uint32_t cwnd, ssthresh;
        uint8_t  dupacks;

        // Loss recovery: SACK's (RFC 6675) with a peer that permits it, NewReno's (RFC 6582) without.
        net_tcp_scoreboard sacked;
        bool               recovering;
        bool               partial_seen;  ///< NewReno: the first partial ACK restarted the timer.
        uint32_t           recover;       ///< snd_max when recovery or a timeout last began (RecoveryPoint).
        uint32_t           high_rxt;      ///< The byte after the last one sent again in this recovery (HighRxt).
        uint32_t           rescue_end;    ///< The byte after RFC 6675's RescueRxt.
        uint32_t           limited;       ///< Bytes sent by Limited Transmit (RFC 3042) since the last new ACK.
    } net_tcp_conn;

    struct net_stack
    {
        net_platform  platform;
        net_interface interfaces[NET_MAX_INTERFACES + 1];  ///< The cards', then NET_LOOPBACK's.
        net_looped   *loop_first;                          ///< What waits on the loopback interface, oldest first.
        net_looped   *loop_last;
        size_t        loop_bytes;
        net_group     groups[NET_MULTICAST_GROUPS];
        uint64_t      igmp_v1_until[NET_MAX_INTERFACES];  ///< An IGMPv1 querier is on that card until then.
        net_arp_entry arp[NET_ARP_ENTRIES];
        net_arp_held  arp_held[NET_ARP_HELD];
        uint32_t      arp_order;
        uint16_t      next_id;

        struct
        {
            uint8_t              protocol;
            net_protocol_handler handler;
            void                *context;
        } protocols[8];

        struct
        {
            uint16_t              port;
            net_udp_handler       handler;
            net_udp_error_handler error;
            void                 *context;
        } udp_ports[NET_UDP_PORTS];

        uint16_t         udp_next_port;             ///< The next ephemeral port to try.
        struct net_dhcp *dhcp[NET_MAX_INTERFACES];  ///< The interfaces' DHCP clients.
        uint64_t         udp_no_port;               ///< Datagrams for ports nobody listens on.
        uint64_t         udp_queue_full;            ///< Datagrams dropped as their socket's queue had no room.

        net_tcp_conn tcp[NET_TCP_CONNECTIONS];
        uint16_t     tcp_limit;  ///< The slots from this one on were never used: searches stop here.
        uint32_t     tcp_isn;            ///< Moves on with each connection.
        uint16_t     tcp_reserved_last;  ///< The reserved port the last connection from one came from, or 0.
        uint64_t     tcp_resets_sent;

        net_icmp_handler icmp_handler;
        void            *icmp_context;
        uint64_t         icmp_echoes_answered;

        uint8_t frame[NET_ETHER_MAX];  ///< Where frames are built.

        net_reassembly reassembly[NET_REASSEMBLIES];
        uint8_t        large[NET_IPV4_MAX];  ///< Where UDP and ICMP build what does not fit in scratch.
        uint8_t        scratch[1500];        ///< Where ICMP builds its messages, off the kernel's stack.
    };

    void net_init(net_stack *stack, const net_platform *platform);

    /** Adds the platform's interface @p index: its slot, or -1 when all are taken. */
    int  net_interface_add(net_stack *stack, int index, const uint8_t mac[6], uint16_t mtu);
    void net_interface_remove(net_stack *stack, int index);

    /** The slot of the platform's interface @p index, or -1. */
    int net_interface_slot(const net_stack *stack, int index);

    /** Gives an interface its address, netmask (0 for the class's) and router (0 for none); 0 takes it away. */
    void net_interface_set_ipv4(net_stack *stack, int slot, uint32_t address, uint32_t netmask, uint32_t router);

    /** Hands the stack a frame the platform's interface @p index received. */
    void net_input(net_stack *stack, int index, const uint8_t *frame, size_t length);

    /** Retries and forgets ARP entries; every NET_TICK_MS or so. */
    void net_tick(net_stack *stack);

    /** Sets what handles @p protocol's packets, or with NULL takes it away; false when there is no room. */
    bool net_set_protocol(net_stack *stack, uint8_t protocol, net_protocol_handler handler, void *context);

    /**
     * Sends an IPv4 packet of @p length bytes of payload. With @p slot -1 the route picks the interface; @p source 0
     * means the interface's address. To 255.255.255.255 it goes to the interface given, or to the first one.
     */
    net_result net_ipv4_send(net_stack *stack, int slot, uint32_t source, uint32_t destination, uint8_t protocol,
                             uint8_t ttl, const void *payload, size_t length);

    /**
     * The interface that reaches @p destination, and the next hop to it: the slot, or -1. This computer's own
     * addresses, and 127.0.0.0/8, are reached by NET_LOOPBACK.
     */
    int net_route(const net_stack *stack, uint32_t destination, uint32_t *next_hop);

    /**
     * The address a packet to @p destination leaves the interface in @p slot from: the interface's, and on the loopback
     * interface the destination itself, as both ends are this computer.
     */
    uint32_t net_source(const net_stack *stack, int slot, uint32_t destination);

    /**
     * Delivers the packets that wait on the loopback interface. What they make the stack send there waits for the next
     * call, which net_platform's looped() asks for.
     */
    void net_loopback_run(net_stack *stack);

    /** The card multicast goes out by: the first with a router, else the first with an address, or -1. */
    int net_multicast_slot(const net_stack *stack);

    /** Sends a packet of IGMP to @p destination, a group, by the card in @p slot: with TTL 1 and Router Alert. */
    net_result net_igmp_output(net_stack *stack, int slot, uint32_t destination, const void *payload, size_t length);

    /// Multicast groups and IGMPv2 (RFC 2236).

    /** Starts handling IGMP. */
    void net_igmp_init(net_stack *stack);

    /**
     * Joins @p group on every card, once more if the computer is in it already: false unless it is a group's address
     * and there is room for it.
     */
    bool net_multicast_join(net_stack *stack, uint32_t group);

    /** Leaves a group joined, once: the computer is out of it when every join has left. */
    void net_multicast_leave(net_stack *stack, uint32_t group);

    /** Whether the computer takes what is sent to @p group. */
    bool net_multicast_member(const net_stack *stack, uint32_t group);

    /** Reports the groups on a card whose address changed. */
    void net_igmp_address_changed(net_stack *stack, int slot);

    /** Sends the reports that are due; net_tick() calls it. */
    void net_igmp_tick(net_stack *stack);

    /// ICMP (RFC 792).

    /** Answers echo requests from now on, and hands echo replies and errors to @p handler, which may be NULL. */
    void net_icmp_init(net_stack *stack, net_icmp_handler handler, void *context);

#define NET_ICMP_ECHO_MAX (NET_IPV4_MAX - NET_IPV4_HEADER - NET_ICMP_HEADER)  ///< An echo's data: 65507 bytes.

    /**
     * Sends an echo request of @p length bytes of data, at most NET_ICMP_ECHO_MAX, with @p ttl (0 for 64): in
     * fragments when it is larger than the MTU.
     */
    net_result net_icmp_echo(net_stack *stack, uint32_t destination, uint16_t id, uint16_t sequence, uint8_t ttl,
                             const void *data, size_t length);

    /// UDP (RFC 768).

    /** Starts handling UDP. */
    void net_udp_init(net_stack *stack);

    /**
     * Hands @p port's datagrams to @p handler: with port 0 an ephemeral port is chosen. Returns the port, or 0 when it
     * is taken or there is no room.
     */
    uint16_t net_udp_bind(net_stack *stack, uint16_t port, net_udp_handler handler, void *context);

    /** Stops handling @p port. */
    void net_udp_unbind(net_stack *stack, uint16_t port);

    /** Hands the ICMP errors about what bound @p port sent to @p handler, until it is unbound. */
    void net_udp_set_error_handler(net_stack *stack, uint16_t port, net_udp_error_handler handler);

    /** Hands an ICMP error about a UDP datagram to the handler of the port that sent it. */
    void net_udp_icmp_error(net_stack *stack, const net_icmp_error *error);

    /** Sends a datagram, as net_ipv4_send() sends packets. */
    net_result net_udp_send(net_stack *stack, int slot, uint32_t source, uint16_t source_port, uint32_t destination,
                            uint16_t destination_port, const void *data, size_t length);

    /**
     * Sends a datagram to a multicast group, with a time to live of @p ttl, 0 for one that stays in the computer. With
     * @p loop, sockets of this computer's that joined the group receive it too.
     */
    net_result net_udp_send_group(net_stack *stack, uint16_t source_port, uint32_t group, uint16_t destination_port,
                                  const void *data, size_t length, uint8_t ttl, bool loop);

    /// TCP (RFC 793, RFC 1122, RFC 5681, RFC 6298). Connections are named by their index; errors are negative.

    /** Starts handling TCP. */
    void net_tcp_init(net_stack *stack);

    /** Opens a connection to @p port at @p address: its index, or -1 when no slot or memory is left. */
    int net_tcp_connect(net_stack *stack, uint32_t address, uint16_t port);

    /**
     * Opens a connection to @p port at @p address from @p local_port: its index, or -1 when the port is not free for
     * it (net_tcp_port_free()), or no slot or memory is left.
     */
    int net_tcp_connect_port(net_stack *stack, uint32_t address, uint16_t port, uint16_t local_port);

    /**
     * Opens a connection to @p port at @p address from a free reserved port, NET_TCP_RESERVED_LAST down to
     * NET_TCP_RESERVED_FIRST, those @p taken (which may be NULL) says are passed over: its index, NET_TCP_NO_PORT when
     * none is free, or -1 without a route, a slot or memory.
     */
    int net_tcp_connect_reserved(net_stack *stack, uint32_t address, uint16_t port, bool (*taken)(uint16_t local_port));

    /**
     * Whether a connection to @p port at @p address may come from @p local_port: no listener nor connection has it,
     * but those in TIME-WAIT with another peer.
     */
    bool net_tcp_port_free(const net_stack *stack, uint16_t local_port, uint32_t address, uint16_t port);

    /**
     * Whether @p port may be listened on: no listener nor connection has it, but those in TIME-WAIT, as a server that
     * stopped and starts again needs (BSD's SO_REUSEADDR). The listener takes new connections only, as one that never
     * stopped would with them there.
     */
    bool net_tcp_port_listenable(const net_stack *stack, uint16_t port);

    /** Listens on @p port for up to @p backlog waiting connections: the listener's index, or -1. */
    int net_tcp_listen(net_stack *stack, uint16_t port, uint16_t backlog);

    /** A connection the listener has made, which is now the caller's: its index, or -1 when none waits. */
    int net_tcp_accept(net_stack *stack, int listener);

    /** Queues up to @p length bytes to send: how many it took, or -1 when the connection cannot send. */
    int net_tcp_send(net_stack *stack, int index, const void *data, size_t length);

    /** Takes up to @p length bytes received: how many, 0 at the end of the stream, or -1 when none yet. */
    int net_tcp_receive(net_stack *stack, int index, void *buffer, size_t length);

    /**
     * Copies up to @p length bytes received, from @p offset into what waits, leaving them to be received: how many, 0
     * at the end of the stream, or -1 when none yet.
     */
    int net_tcp_peek(const net_stack *stack, int index, size_t offset, void *buffer, size_t length);

    /** How many bytes wait to be received, and how many more can be queued to send. */
    uint32_t net_tcp_readable(const net_stack *stack, int index);
    uint32_t net_tcp_writable(const net_stack *stack, int index);

    /** Sends a FIN after what is queued: the program sends no more. */
    void net_tcp_shutdown(net_stack *stack, int index);

    /** The program is done: shuts down, and frees the connection once it ends. A listener goes at once. */
    void net_tcp_close(net_stack *stack, int index);

    /** Resets the connection and frees it. */
    void net_tcp_abort(net_stack *stack, int index);

    /** Runs the retransmission, persist and TIME-WAIT timers; every NET_TICK_MS or so. */
    void net_tcp_tick(net_stack *stack);

    /**
     * Takes an ICMP error about a TCP segment (RFC 1122 4.2.3.9, RFC 5461, RFC 5927, RFC 1191): it ends a connection
     * being opened, is kept to be told if an open one times out, and lowers the segments' size when the path needs.
     */
    void net_tcp_icmp_error(net_stack *stack, const net_icmp_error *error);

    /** The class's netmask of @p address: 255.0.0.0 for class A, and so on. */
    uint32_t net_class_netmask(uint32_t address);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NET_STACK_H