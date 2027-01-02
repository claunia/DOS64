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
 * @file tcp_tests.cpp
 * @brief Tests of the network's TCP: two stacks talking through a wire that can lose frames.
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "net/stack.h"

extern "C"
{
#include "core/tcp_sack.h"
}

namespace
{
const uint8_t  kMacA[6] = {0x52, 0x54, 0x00, 0x00, 0x00, 0x0A};
const uint8_t  kMacB[6] = {0x52, 0x54, 0x00, 0x00, 0x00, 0x0B};
const uint32_t kIpA     = 0x0A000001;
const uint32_t kIpB     = 0x0A000002;
const uint32_t kRouter  = 0x0A0000FE;  ///< Where the ICMP errors come from.

class Tcp : public ::testing::Test
{
protected:
    struct Side
    {
        Tcp      *test;
        net_stack stack;
        int       peer;  ///< Which side frames go to: 0 for A, 1 for B.
    };

    void SetUp() override
    {
        for(int i = 0; i < 2; i++)
        {
            sides[i].test = this;
            sides[i].peer = 1 - i;

            net_platform platform = {Transmit, Milliseconds, &sides[i], Allocate, Release};

            net_init(&sides[i].stack, &platform);
            net_tcp_init(&sides[i].stack);
            net_icmp_init(&sides[i].stack, nullptr, nullptr);
            net_interface_add(&sides[i].stack, 1, i ? kMacB : kMacA, 1500);
            net_interface_set_ipv4(&sides[i].stack, 0, i ? kIpB : kIpA, 0xFFFFFF00, 0);
        }

        Pump();
    }

    static bool Transmit(void *context, int, const void *frame, size_t length)
    {
        auto *side = static_cast<Side *>(context);
        auto *f    = static_cast<const uint8_t *>(frame);

        side->test->wire.push_back({side->peer, std::vector<uint8_t>(f, f + length)});
        return true;
    }

    static uint64_t Milliseconds(void *context) { return static_cast<Side *>(context)->test->clock; }

    static void *Allocate(void *, size_t bytes) { return std::calloc(1, bytes); }

    static void Release(void *, void *block) { std::free(block); }

    /** Whether a TCP frame carries data. */
    static size_t PayloadOf(const std::vector<uint8_t> &f)
    {
        if(net_get16(f.data() + 12) != NET_TYPE_IPV4 || f[14 + 9] != NET_PROTOCOL_TCP) return 0;

        const uint8_t *ip = f.data() + 14;
        const uint8_t *t  = ip + (ip[0] & 15) * 4;

        return net_get16(ip + 2) - (size_t)(ip[0] & 15) * 4 - (size_t)(t[12] >> 4) * 4;
    }

    static uint8_t FlagsOf(const std::vector<uint8_t> &f)
    {
        if(net_get16(f.data() + 12) != NET_TYPE_IPV4 || f[14 + 9] != NET_PROTOCOL_TCP) return 0;

        return f[14 + (f[14] & 15) * 4 + 13];
    }

    /** Delivers what is on the wire until it is quiet; @p lose may drop frames. */
    void Pump(std::function<bool(int to, const std::vector<uint8_t> &)> lose = nullptr)
    {
        for(int guard = 0; guard < 100000 && !wire.empty(); guard++)
        {
            auto [to, frame] = wire.front();

            wire.pop_front();

            if(lose && lose(to, frame)) continue;

            net_input(&sides[to].stack, 1, frame.data(), frame.size());
        }
    }

    /** Lets @p ms pass in steps of a tick, pumping between them. */
    void Advance(uint64_t ms, std::function<bool(int, const std::vector<uint8_t> &)> lose = nullptr)
    {
        for(uint64_t t = 0; t < ms; t += NET_TICK_MS)
        {
            clock += NET_TICK_MS;

            for(auto &side : sides) net_tcp_tick(&side.stack);

            Pump(lose);
        }
    }

    net_stack *A() { return &sides[0].stack; }

    net_stack *B() { return &sides[1].stack; }

    /** A connection from A to B's port 80: the indexes at both ends. */
    void Connect(int &client, int &server)
    {
        int listener = net_tcp_listen(B(), 80, 4);

        ASSERT_GE(listener, 0);
        client = net_tcp_connect(A(), kIpB, 80);
        ASSERT_GE(client, 0);
        Pump();
        server = net_tcp_accept(B(), listener);
        ASSERT_GE(server, 0);
        ASSERT_EQ(TCP_ESTABLISHED, A()->tcp[client].state);
        ASSERT_EQ(TCP_ESTABLISHED, B()->tcp[server].state);
        net_tcp_close(B(), listener);
    }

    /**
     * A connection from A to B's port 80 without SACK: the option that permits it is taken out of A's SYN, as a peer
     * without it sends its SYN, so that B does not permit it either.
     */
    void ConnectWithoutSack(int &client, int &server)
    {
        int listener = net_tcp_listen(B(), 80, 4);

        ASSERT_GE(listener, 0);
        client = net_tcp_connect(A(), kIpB, 80);
        ASSERT_GE(client, 0);

        for(int guard = 0; guard < 10 && !wire.empty() && FlagsOf(wire.front().second) != 0x02; guard++)
        {
            auto [to, frame] = wire.front();

            wire.pop_front();
            net_input(&sides[to].stack, 1, frame.data(), frame.size());
        }

        ASSERT_FALSE(wire.empty());

        // MSS, NOP and window scale, two NOPs and SACK permitted: the last two bytes become NOPs (RFC 1624).
        uint8_t *ip  = wire.front().second.data() + 14;
        uint8_t *t   = ip + (ip[0] & 15) * 4;
        uint32_t sum = (uint32_t)(uint16_t)~net_get16(t + 16);

        ASSERT_EQ(4, t[30]);
        sum += (uint16_t)~net_get16(t + 30);
        t[30] = t[31] = 1;
        sum += net_get16(t + 30);

        while(sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);

        net_put16(t + 16, (uint16_t)~sum);
        Pump();
        server = net_tcp_accept(B(), listener);
        ASSERT_GE(server, 0);
        ASSERT_FALSE(A()->tcp[client].sack_seen);
        ASSERT_FALSE(B()->tcp[server].sack_seen);
        net_tcp_close(B(), listener);
    }

    /** A's segments with data on their way to B, taken off the wire: their sequence numbers and lengths. */
    std::vector<std::pair<uint32_t, uint32_t>> TakeSent()
    {
        std::vector<std::pair<uint32_t, uint32_t>> sent;

        for(auto it = wire.begin(); it != wire.end();)
        {
            if(it->first == 1 && (PayloadOf(it->second) || FlagsOf(it->second) & 0x01))
            {
                const uint8_t *t = it->second.data() + 14 + (it->second[14] & 15) * 4;

                sent.push_back({net_get32(t + 4), (uint32_t)PayloadOf(it->second)});
                it = wire.erase(it);
            }
            else
                ++it;
        }

        return sent;
    }

    /** An ACK from B to A's @p client, as a peer would send it: @p ack, and SACK's @p blocks, the newest first. */
    void Ack(int client, uint32_t ack, std::vector<std::pair<uint32_t, uint32_t>> blocks = {})
    {
        const net_tcp_conn  &c       = A()->tcp[client];
        size_t               options = blocks.empty() ? 0 : 4 + 8 * blocks.size();
        size_t               tcp     = 20 + options;
        std::vector<uint8_t> f(14 + 20 + tcp, 0);
        uint8_t             *ip = f.data() + 14, *t = ip + 20;

        std::memcpy(f.data(), kMacA, 6);
        std::memcpy(f.data() + 6, kMacB, 6);
        net_put16(f.data() + 12, NET_TYPE_IPV4);
        ip[0] = 0x45;
        net_put16(ip + 2, (uint16_t)(20 + tcp));
        ip[8] = 64;
        ip[9] = NET_PROTOCOL_TCP;
        net_put32(ip + 12, kIpB);
        net_put32(ip + 16, kIpA);
        net_put16(ip + 10, net_checksum(ip, 20));
        net_put16(t, c.remote_port);
        net_put16(t + 2, c.local_port);
        net_put32(t + 4, c.rcv_nxt);
        net_put32(t + 8, ack);
        t[12] = (uint8_t)(tcp / 4 << 4);
        t[13] = 0x10;
        net_put16(t + 14, 0xFFFF);

        if(!blocks.empty())
        {
            t[20] = t[21] = 1;
            t[22]         = 5;
            t[23]         = (uint8_t)(2 + 8 * blocks.size());

            for(size_t i = 0; i < blocks.size(); i++)
            {
                net_put32(t + 24 + 8 * i, blocks[i].first);
                net_put32(t + 28 + 8 * i, blocks[i].second);
            }
        }

        uint8_t pseudo[12];

        net_put32(pseudo, kIpB);
        net_put32(pseudo + 4, kIpA);
        pseudo[8] = 0;
        pseudo[9] = NET_PROTOCOL_TCP;
        net_put16(pseudo + 10, (uint16_t)tcp);
        net_put16(t + 16, net_checksum_finish(net_checksum_add(net_checksum_add(0, pseudo, 12), t, tcp)));
        net_input(A(), 1, f.data(), f.size());
    }

    /**
     * Puts @p segments whole segments in A's @p client, with a congestion window that sends them all at once, and
     * takes them off the wire: B, a peer the test plays, has them on their way. Returns the first one's sequence.
     */
    uint32_t SendWindow(int client, unsigned segments)
    {
        net_tcp_conn &c = A()->tcp[client];
        std::string   data(segments * c.mss, 'w');

        c.cwnd     = 20u * c.mss;
        c.ssthresh = NET_TCP_BUFFER;

        uint32_t first = c.snd_nxt;

        EXPECT_EQ((int)data.size(), net_tcp_send(A(), client, data.data(), data.size()));
        EXPECT_EQ(segments, TakeSent().size());
        return first;
    }

    std::string Read(net_stack *stack, int index)
    {
        std::string text;
        char        buffer[4096];
        int         n;

        while((n = net_tcp_receive(stack, index, buffer, sizeof(buffer))) > 0) text.append(buffer, (size_t)n);

        return text;
    }

    /**
     * An ICMP error to A about @p sent, a frame A sent, from @p from: its IPv4 header and first 8 bytes, as RFC 792
     * quotes them; @p to is A's address, or a broadcast one.
     */
    static std::vector<uint8_t> IcmpError(const std::vector<uint8_t> &sent, uint8_t type, uint8_t code,
                                          uint16_t mtu = 0, uint32_t from = kRouter, uint32_t to = kIpA)
    {
        const uint8_t       *ip    = sent.data() + 14;
        size_t               quote = std::min<size_t>(net_get16(ip + 2), (size_t)(ip[0] & 15) * 4 + 8);
        std::vector<uint8_t> f(14 + 20 + 8 + quote);

        std::memcpy(f.data(), kMacA, 6);
        std::memcpy(f.data() + 6, kMacB, 6);
        net_put16(f.data() + 12, NET_TYPE_IPV4);

        uint8_t *h = f.data() + 14;

        h[0] = 0x45;
        net_put16(h + 2, (uint16_t)(20 + 8 + quote));
        h[8] = 64;
        h[9] = NET_PROTOCOL_ICMP;
        net_put32(h + 12, from);
        net_put32(h + 16, to);
        net_put16(h + 10, net_checksum(h, 20));

        uint8_t *m = h + 20;

        m[0] = type;
        m[1] = code;
        net_put16(m + 6, mtu);
        std::memcpy(m + 8, ip, quote);
        net_put16(m + 2, net_checksum(m, 8 + quote));
        return f;
    }

    /** Opens a connection from A to B's port 80 whose SYN never reaches B: the SYN, for the errors about it. */
    std::vector<uint8_t> SynLost(int &client)
    {
        std::vector<uint8_t> syn;

        client = net_tcp_connect(A(), kIpB, 80);
        Pump(
            [&](int to, const std::vector<uint8_t> &f)
            {
                if(to != 1 || FlagsOf(f) != 0x02) return false;

                syn = f;
                return true;
            });

        return syn;
    }

    void ToA(const std::vector<uint8_t> &frame) { net_input(A(), 1, frame.data(), frame.size()); }

    Side                                             sides[2];
    std::deque<std::pair<int, std::vector<uint8_t>>> wire;
    uint64_t                                         clock = 100000;
};
}  // namespace

TEST_F(Tcp, ConnectsTalksAndCloses)
{
    int client, server;

    Connect(client, server);

    EXPECT_EQ(5, net_tcp_send(A(), client, "hello", 5));
    Pump();

    char peeked[8] = {};

    EXPECT_EQ(3, net_tcp_peek(B(), server, 2, peeked, sizeof(peeked)));  // From the third byte, and left there.
    EXPECT_STREQ("llo", peeked);
    EXPECT_EQ(-1, net_tcp_peek(B(), server, 5, peeked, sizeof(peeked)));  // Past what came: none yet.
    EXPECT_EQ("hello", Read(B(), server));
    EXPECT_EQ(-1, net_tcp_receive(B(), server, nullptr, 0));  // Nothing yet, and not the end.

    EXPECT_EQ(6, net_tcp_send(B(), server, "world!", 6));
    Pump();
    EXPECT_EQ("world!", Read(A(), client));

    net_tcp_close(A(), client);
    Pump();
    EXPECT_EQ(TCP_CLOSE_WAIT, B()->tcp[server].state);
    EXPECT_EQ(0, net_tcp_receive(B(), server, nullptr, 0));  // The end of the stream.
    EXPECT_EQ(0, net_tcp_peek(B(), server, 0, nullptr, 0));

    net_tcp_close(B(), server);
    Pump();
    EXPECT_FALSE(B()->tcp[server].used);
    EXPECT_EQ(TCP_TIME_WAIT, A()->tcp[client].state);

    Advance(1);  // The wait keeps the slot, and none of the buffers.
    EXPECT_EQ(nullptr, A()->tcp[client].send_buffer);
    EXPECT_EQ(nullptr, A()->tcp[client].receive_buffer);

    Advance(10000);
    EXPECT_FALSE(A()->tcp[client].used);
}

TEST_F(Tcp, IsRefusedByAClosedPort)
{
    int client = net_tcp_connect(A(), kIpB, 81);

    Pump();
    EXPECT_EQ(TCP_CLOSED, A()->tcp[client].state);
    EXPECT_EQ(TCP_ERROR_REFUSED, A()->tcp[client].error);
    EXPECT_EQ(1u, B()->tcp_resets_sent);
    net_tcp_close(A(), client);
    EXPECT_FALSE(A()->tcp[client].used);
}

TEST_F(Tcp, ConnectsFromReservedPortsDownward)
{
    int listener = net_tcp_listen(B(), 2049, 4);
    int c1       = net_tcp_connect_reserved(A(), kIpB, 2049, nullptr);
    int c2       = net_tcp_connect_reserved(A(), kIpB, 2049, nullptr);

    ASSERT_GE(c1, 0);
    ASSERT_GE(c2, 0);
    Pump();
    EXPECT_EQ(TCP_ESTABLISHED, A()->tcp[c1].state);
    EXPECT_EQ(TCP_ESTABLISHED, A()->tcp[c2].state);
    EXPECT_EQ(1023, A()->tcp[c1].local_port);
    EXPECT_EQ(1022, A()->tcp[c2].local_port);

    int s1 = net_tcp_accept(B(), listener);

    ASSERT_GE(s1, 0);
    EXPECT_EQ(1023, B()->tcp[s1].remote_port);  // The server sees the port it came from.

    // From 512 the next is 1023 again.
    net_tcp_abort(A(), c1);
    A()->tcp_reserved_last = 512;

    int c3 = net_tcp_connect_reserved(A(), kIpB, 2049, nullptr);

    ASSERT_GE(c3, 0);
    EXPECT_EQ(1023, A()->tcp[c3].local_port);
}

TEST_F(Tcp, PassesOverReservedPortsInUseOrTaken)
{
    ASSERT_GE(net_tcp_listen(A(), 1023, 1), 0);  // A listener has 1023.
    ASSERT_GE(net_tcp_listen(B(), 111, 4), 0);

    int c = net_tcp_connect_reserved(A(), kIpB, 111, [](uint16_t port) { return port == 1022; });

    ASSERT_GE(c, 0);
    EXPECT_EQ(1021, A()->tcp[c].local_port);
    EXPECT_FALSE(net_tcp_port_free(A(), 1021, kIpB, 2049));  // Live, to any peer.
    EXPECT_EQ(-1, net_tcp_connect_port(A(), kIpB, 2049, 1021));
    EXPECT_EQ(-1, net_tcp_listen(A(), 1021, 1));

    EXPECT_EQ(NET_TCP_NO_PORT, net_tcp_connect_reserved(A(), kIpB, 111, [](uint16_t) { return true; }));
    EXPECT_EQ(-1, net_tcp_connect_reserved(A(), 0x0B000001, 111, nullptr));  // No route.
}

TEST_F(Tcp, ReusesAPortInTimeWaitOnlyWithAnotherPeer)
{
    int l80 = net_tcp_listen(B(), 80, 4), l81 = net_tcp_listen(B(), 81, 4);
    int client = net_tcp_connect_port(A(), kIpB, 80, 700);

    ASSERT_GE(l80, 0);
    ASSERT_GE(l81, 0);
    ASSERT_GE(client, 0);
    Pump();

    int server = net_tcp_accept(B(), l80);

    ASSERT_GE(server, 0);
    net_tcp_close(A(), client);
    Pump();
    net_tcp_close(B(), server);
    Pump();
    ASSERT_EQ(TCP_TIME_WAIT, A()->tcp[client].state);
    EXPECT_EQ(700, A()->tcp[client].local_port);

    // Not to the same peer, whose late segments TIME-WAIT waits out; to another one, which tells them apart.
    EXPECT_FALSE(net_tcp_port_free(A(), 700, kIpB, 80));
    EXPECT_EQ(-1, net_tcp_connect_port(A(), kIpB, 80, 700));
    EXPECT_TRUE(net_tcp_port_free(A(), 700, kIpB, 81));

    int other = net_tcp_connect_port(A(), kIpB, 81, 700);

    ASSERT_GE(other, 0);
    Pump();
    EXPECT_EQ(TCP_ESTABLISHED, A()->tcp[other].state);
    EXPECT_EQ(TCP_TIME_WAIT, A()->tcp[client].state);

    int s81 = net_tcp_accept(B(), l81);

    ASSERT_GE(s81, 0);
    EXPECT_EQ(5, net_tcp_send(B(), s81, "later", 5));
    Pump();
    EXPECT_EQ("later", Read(A(), other));  // To the new connection, not the one in TIME-WAIT.

    // The reserved ports skip it too, for its peer: 1023 in TIME-WAIT with B's port 80 is passed over.
    net_tcp_abort(A(), other);
    Pump();

    int r1 = net_tcp_connect_port(A(), kIpB, 80, 1023);

    ASSERT_GE(r1, 0);
    Pump();
    ASSERT_GE(server = net_tcp_accept(B(), l80), 0);
    net_tcp_close(A(), r1);
    Pump();
    net_tcp_close(B(), server);
    Pump();
    ASSERT_EQ(TCP_TIME_WAIT, A()->tcp[r1].state);

    int r2 = net_tcp_connect_reserved(A(), kIpB, 80, nullptr);

    ASSERT_GE(r2, 0);
    EXPECT_EQ(1022, A()->tcp[r2].local_port);
    net_tcp_abort(A(), r2);
    Pump();

    // Once TIME-WAIT is over the port is free again.
    Advance(10000);
    EXPECT_FALSE(A()->tcp[client].used);
    EXPECT_TRUE(net_tcp_port_free(A(), 700, kIpB, 80));
    EXPECT_GE(net_tcp_connect_port(A(), kIpB, 80, 700), 0);
}

TEST_F(Tcp, ListensAgainOnAPortThatOnlyTimeWaitHolds)
{
    int listener = net_tcp_listen(B(), 80, 4);
    int client   = net_tcp_connect(A(), kIpB, 80);

    ASSERT_GE(listener, 0);
    ASSERT_GE(client, 0);
    Pump();

    int server = net_tcp_accept(B(), listener);

    ASSERT_GE(server, 0);
    EXPECT_FALSE(net_tcp_port_listenable(B(), 80));  // A listener and a connection.

    // The server closes first, so that the wait is its side's.
    net_tcp_close(B(), listener);
    EXPECT_FALSE(net_tcp_port_listenable(B(), 80));  // The connection is still open.
    net_tcp_close(B(), server);
    Pump();
    net_tcp_close(A(), client);
    Pump();
    ASSERT_EQ(TCP_TIME_WAIT, B()->tcp[server].state);

    EXPECT_TRUE(net_tcp_port_listenable(B(), 80));
    ASSERT_GE(listener = net_tcp_listen(B(), 80, 4), 0);
    EXPECT_EQ(-1, net_tcp_listen(B(), 80, 4));  // But one listener at a time.

    int again = net_tcp_connect(A(), kIpB, 80);

    ASSERT_GE(again, 0);
    Pump();
    EXPECT_EQ(TCP_ESTABLISHED, A()->tcp[again].state);
    EXPECT_GE(net_tcp_accept(B(), listener), 0);
    EXPECT_EQ(TCP_TIME_WAIT, B()->tcp[server].state);
}

TEST_F(Tcp, LetsTheOldestTimeWaitGoWhenEverySlotIsTaken)
{
    int listener = net_tcp_listen(B(), 80, 4);

    ASSERT_GE(listener, 0);

    // Each round leaves A, which closes first, with a connection in TIME-WAIT: more rounds than it has slots.
    for(int round = 0; round < NET_TCP_CONNECTIONS + 4; round++)
    {
        int client = net_tcp_connect(A(), kIpB, 80);

        ASSERT_GE(client, 0) << "round " << round;
        Pump();

        int server = net_tcp_accept(B(), listener);

        ASSERT_GE(server, 0) << "round " << round;
        net_tcp_close(A(), client);
        Pump();
        net_tcp_close(B(), server);
        Pump();
        ASSERT_EQ(TCP_TIME_WAIT, A()->tcp[client].state);

        // A millisecond a round, all within TIME-WAIT, with the tick that takes back the buffers.
        clock += 1;
        net_tcp_tick(A());
        net_tcp_tick(B());
        Pump();
    }

    // The first rounds' have gone, the oldest first: the last one still waits.
    int waiting = 0;

    for(int i = 0; i < NET_TCP_CONNECTIONS; i++)
        if(A()->tcp[i].used && A()->tcp[i].state == TCP_TIME_WAIT) ++waiting;

    EXPECT_EQ(NET_TCP_CONNECTIONS, waiting);
    EXPECT_GE(net_tcp_listen(A(), 99, 1), 0);  // A listener takes a slot the same way.
}

TEST_F(Tcp, MovesMoreThanTheWindowThroughASlowReader)
{
    int client, server;

    Connect(client, server);

    std::string sent, got;

    for(int i = 0; i < 100000; i++) sent += (char)('a' + i * 7 % 26);

    size_t at = 0;

    for(int round = 0; round < 1000 && got.size() < sent.size(); round++)
    {
        if(at < sent.size())
        {
            int n = net_tcp_send(A(), client, sent.data() + at, sent.size() - at);

            ASSERT_GE(n, 0);
            at += (size_t)n;
        }

        Pump();

        // The reader takes a little at a time, so the window closes and opens.
        char buffer[3000];
        int  n = net_tcp_receive(B(), server, buffer, sizeof(buffer));

        if(n > 0) got.append(buffer, (size_t)n);

        Advance(NET_TICK_MS);
    }

    EXPECT_EQ(sent.size(), got.size());
    EXPECT_TRUE(sent == got);
}

TEST_F(Tcp, MovesMegabytesAcrossTheSequenceWrap)
{
    // The server's first sequence number is 1 MiB short of the wrap, so the 4 MiB it sends cross it.
    B()->tcp_isn = 0u - 1048576u - 64000u - (uint32_t)(clock * 250);

    int client, server;

    Connect(client, server);
    ASSERT_GE(B()->tcp[server].iss, 0xFFF00000u);

    std::string sent, got;

    for(int i = 0; i < 4 * 1048576; i++) sent += (char)(i * 31 + i / 4096);

    size_t at = 0;

    // Like a file copy from a share: the server sends, and the reader takes uneven pieces, so the window closes and
    // opens again many times over.
    for(int round = 0; round < 200000 && got.size() < sent.size(); round++)
    {
        if(at < sent.size())
        {
            int n = net_tcp_send(B(), server, sent.data() + at, sent.size() - at);

            ASSERT_GE(n, 0);
            at += (size_t)n;
        }

        Pump();

        char buffer[4096];
        int  n = net_tcp_receive(A(), client, buffer, round % 3 ? sizeof(buffer) : 700);

        if(n > 0) got.append(buffer, (size_t)n);

        Advance(NET_TICK_MS);
    }

    EXPECT_EQ(sent.size(), got.size());
    EXPECT_TRUE(sent == got);
    EXPECT_EQ(0u, B()->tcp[server].retries);
    EXPECT_EQ(TCP_ESTABLISHED, A()->tcp[client].state);
}

TEST_F(Tcp, RecoversFromLostSegments)
{
    int client, server;

    Connect(client, server);

    std::string sent(16000, 'x');

    for(size_t i = 0; i < sent.size(); i++) sent[i] = (char)(i * 13);

    int  lost = 0;
    // The second and the fifth segments with data, and an ACK from B, are lost.
    auto lose = [&](int to, const std::vector<uint8_t> &f)
    {
        if(to == 1 && PayloadOf(f) && (++lost == 2 || lost == 5)) return true;

        return to == 0 && lost == 6 && (FlagsOf(f) & 0x10);
    };

    ASSERT_EQ((int)sent.size(), net_tcp_send(A(), client, sent.data(), sent.size()));
    Pump(lose);
    Advance(5000, lose);
    EXPECT_TRUE(sent == Read(B(), server));
    EXPECT_EQ(0u, A()->tcp[client].send_length);
}

TEST_F(Tcp, GivesUpOnASilentPeer)
{
    int  client = net_tcp_connect(A(), kIpB, 80);
    auto all    = [](int, const std::vector<uint8_t> &f) { return net_get16(f.data() + 12) == NET_TYPE_IPV4; };

    Pump(all);
    Advance(120000, all);
    EXPECT_EQ(TCP_CLOSED, A()->tcp[client].state);
    EXPECT_EQ(TCP_ERROR_TIMEOUT, A()->tcp[client].error);
}

TEST_F(Tcp, AbortResetsThePeer)
{
    int client, server;

    Connect(client, server);
    net_tcp_abort(A(), client);
    Pump();
    EXPECT_FALSE(A()->tcp[client].used);
    EXPECT_EQ(TCP_CLOSED, B()->tcp[server].state);
    EXPECT_EQ(TCP_ERROR_RESET, B()->tcp[server].error);
    EXPECT_EQ(-1, net_tcp_send(B(), server, "x", 1));
}

TEST_F(Tcp, AcceptsSeveralConnections)
{
    int listener = net_tcp_listen(B(), 21, 2);
    int c1       = net_tcp_connect(A(), kIpB, 21);
    int c2       = net_tcp_connect(A(), kIpB, 21);

    Pump();

    int s1 = net_tcp_accept(B(), listener), s2 = net_tcp_accept(B(), listener);

    ASSERT_GE(s1, 0);
    ASSERT_GE(s2, 0);
    EXPECT_EQ(-1, net_tcp_accept(B(), listener));
    EXPECT_NE(A()->tcp[c1].local_port, A()->tcp[c2].local_port);

    net_tcp_send(A(), c1, "one", 3);
    net_tcp_send(A(), c2, "two", 3);
    Pump();

    std::string r1 = Read(B(), s1), r2 = Read(B(), s2);

    EXPECT_TRUE((r1 == "one" && r2 == "two") || (r1 == "two" && r2 == "one"));
    EXPECT_EQ(-1, net_tcp_listen(B(), 21, 1));  // Taken.
}

TEST_F(Tcp, ScalesItsWindowsWithAPeerThatDoes)
{
    int client, server;

    Connect(client, server);

    // RFC 7323: both offered the window scale, so both use theirs.
    EXPECT_EQ(NET_TCP_WSCALE, A()->tcp[client].rcv_scale);
    EXPECT_EQ(NET_TCP_WSCALE, A()->tcp[client].snd_scale);
    EXPECT_EQ(NET_TCP_WSCALE, B()->tcp[server].rcv_scale);
    EXPECT_EQ(NET_TCP_WSCALE, B()->tcp[server].snd_scale);

    // 200000 bytes that nobody reads: more than a window field without a scale can say.
    std::string sent(200000, '\0');

    for(size_t i = 0; i < sent.size(); i++) sent[i] = (char)(i * 7 + i / 1000);

    size_t at = 0;

    for(int round = 0; round < 1000 && at < sent.size(); round++)
    {
        int n = net_tcp_send(A(), client, sent.data() + at, sent.size() - at);

        ASSERT_GE(n, 0);
        at += (size_t)n;
        Pump();
        Advance(NET_TICK_MS);
    }

    EXPECT_EQ(sent.size(), net_tcp_readable(B(), server));
    EXPECT_EQ(0u, A()->tcp[client].retries);

    // What A believes of B's window is what B has left, to the scale's 4 bytes.
    EXPECT_EQ((NET_TCP_BUFFER - 200000u) >> NET_TCP_WSCALE << NET_TCP_WSCALE, A()->tcp[client].snd_wnd);
    EXPECT_EQ(sent, Read(B(), server));
}

TEST_F(Tcp, KeepsTo64KWithAPeerWithoutTheWindowScale)
{
    int listener = net_tcp_listen(B(), 80, 4);
    int client   = net_tcp_connect(A(), kIpB, 80);

    ASSERT_GE(listener, 0);
    ASSERT_GE(client, 0);

    // What comes before A's SYN, its ARP request and the answer, is delivered.
    for(int guard = 0; guard < 10 && !wire.empty() && FlagsOf(wire.front().second) != 0x02; guard++)
    {
        auto [to, frame] = wire.front();

        wire.pop_front();
        net_input(&sides[to].stack, 1, frame.data(), frame.size());
    }

    ASSERT_FALSE(wire.empty());

    // A's SYN: its MSS, a NOP and the window scale, two NOPs and SACK permitted. The scale is taken out, as a peer
    // without it sends its SYN.
    auto    &syn = wire.front().second;
    uint8_t *ip  = syn.data() + 14;
    uint8_t *t   = ip + (ip[0] & 15) * 4;

    ASSERT_EQ(32, (t[12] >> 4) * 4);
    ASSERT_EQ(3, t[25]);
    ASSERT_EQ(4, t[30]);
    ASSERT_EQ(NET_TCP_WSCALE, t[27]);

    uint32_t sum = (uint32_t)(uint16_t)~net_get16(t + 16);

    // The checksum, less the words that go and plus those that come (RFC 1624).
    sum += (uint16_t)~net_get16(t + 24);
    sum += (uint16_t)~net_get16(t + 26);
    t[24] = t[25] = t[26] = t[27] = 1;
    sum += net_get16(t + 24);
    sum += net_get16(t + 26);

    while(sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);

    net_put16(t + 16, (uint16_t)~sum);

    // B's SYN and ACK then has no window scale: its MSS, and SACK permitted.
    bool answered = false;

    Pump(
        [&](int to, const std::vector<uint8_t> &f)
        {
            if(to == 0 && (FlagsOf(f) & 0x12) == 0x12)
            {
                const uint8_t *header = f.data() + 14 + (f[14] & 15) * 4;

                EXPECT_EQ(28, (header[12] >> 4) * 4);
                EXPECT_EQ(4, header[26]);
                answered = true;
            }

            return false;
        });

    int server = net_tcp_accept(B(), listener);

    ASSERT_TRUE(answered);
    ASSERT_GE(server, 0);
    EXPECT_EQ(0, A()->tcp[client].rcv_scale);
    EXPECT_EQ(0, A()->tcp[client].snd_scale);
    EXPECT_EQ(0, B()->tcp[server].rcv_scale);
    EXPECT_EQ(0, B()->tcp[server].snd_scale);

    // Neither window ever says more than the 65535 bytes a window field without a scale can, whatever room there is.
    std::string sent(100000, 'x');
    size_t      at = 0;

    for(size_t i = 0; i < sent.size(); i++) sent[i] = (char)(i * 13 + i / 500);

    for(int round = 0; round < 200 && at < sent.size(); round++)
    {
        int n = net_tcp_send(A(), client, sent.data() + at, sent.size() - at);

        ASSERT_GE(n, 0);
        at += (size_t)n;
        Pump();
        EXPECT_LE(A()->tcp[client].snd_wnd, 65535u);
        EXPECT_LE(A()->tcp[client].snd_nxt - A()->tcp[client].snd_una, 65535u);
        Advance(NET_TICK_MS);
    }

    EXPECT_EQ(sent.size(), net_tcp_readable(B(), server));
    EXPECT_EQ(65535u, A()->tcp[client].snd_wnd);
    EXPECT_EQ(65535u, B()->tcp[server].window_sent);
    EXPECT_EQ(sent, Read(B(), server));
}

TEST_F(Tcp, AcknowledgesEverySecondSegmentAndALoneOneLater)
{
    int client, server;

    Connect(client, server);

    unsigned data = 0, acks = 0;
    auto     count = [&](int to, const std::vector<uint8_t> &f)
    {
        if(to == 1 && PayloadOf(f)) data++;

        if(to == 0 && !PayloadOf(f) && FlagsOf(f) == 0x10) acks++;

        return false;
    };

    // B, which accepted, starts with a congestion window of one segment: the first of these 10000 bytes goes alone,
    // without PSH, and A keeps its ACK back for the next one.
    std::string sent(10000, 'y');

    ASSERT_EQ(10000, net_tcp_send(B(), server, sent.data(), sent.size()));
    Pump();
    EXPECT_EQ(1460u, net_tcp_readable(A(), client));
    EXPECT_EQ(1, A()->tcp[client].ack_pending);
    EXPECT_TRUE(wire.empty());

    // No second segment comes: the ACK goes with the tick, and the rest follows.
    Advance(NET_TICK_MS);
    EXPECT_EQ(0, A()->tcp[client].ack_pending);
    Advance(10 * NET_TICK_MS);
    EXPECT_EQ(sent, Read(A(), client));

    // 150 segments one way: about one ACK for every two, and the last one's, with PSH, at once.
    std::string more(150 * 1460, 'z');
    size_t      at = 0;

    for(int round = 0; round < 1000 && at < more.size(); round++)
    {
        int n = net_tcp_send(A(), client, more.data() + at, more.size() - at);

        ASSERT_GE(n, 0);
        at += (size_t)n;
        Pump(count);
    }

    Pump(count);
    EXPECT_EQ(more.size(), net_tcp_readable(B(), server));
    EXPECT_EQ(0, B()->tcp[server].ack_pending);
    EXPECT_GE(data, 150u);
    EXPECT_LE(acks, data * 6 / 10);
    EXPECT_GE(acks, data / 2);
}

TEST_F(Tcp, KeepsWhatComesAfterALostSegment)
{
    int client, server;

    Connect(client, server);
    EXPECT_TRUE(A()->tcp[client].sack_seen);
    EXPECT_TRUE(B()->tcp[server].sack_seen);

    std::string sent(120000, '\0');

    for(size_t i = 0; i < sent.size(); i++) sent[i] = (char)(i * 11 + i / 777);

    unsigned           data = 0, lost = 0, sacks = 0, most_early = 0, again = 0, small = 0;
    std::set<uint32_t> seen;
    auto               lose = [&](int to, const std::vector<uint8_t> &f)
    {
        if(to == 1 && PayloadOf(f))
        {
            uint32_t seq = net_get32(f.data() + 14 + (f[14] & 15) * 4 + 4);

            if(!seen.insert(seq).second) again++;

            if(PayloadOf(f) < 1460 && seq + PayloadOf(f) != A()->tcp[client].iss + 1 + sent.size()) small++;

            if(++data == 20 && !lost++) return true;  // The 20th segment, once.
        }

        // B's ACKs meanwhile say what came after the gap: two NOPs, then the SACK option.
        if(to == 0 && !PayloadOf(f))
        {
            const uint8_t *t = f.data() + 14 + (f[14] & 15) * 4;

            if((t[12] >> 4) * 4 > 20 && t[20] == 1 && t[21] == 1 && t[22] == 5)
            {
                // B may have taken the segment sent again since it sent this ACK, which was on the wire behind it.
                sacks++;
                EXPECT_LE((int32_t)(net_get32(t + 8) - B()->tcp[server].rcv_nxt), 0);
                EXPECT_TRUE((int32_t)(net_get32(t + 24) - net_get32(t + 8)) > 0);
            }
        }

        if(B()->tcp[server].early_count > most_early) most_early = B()->tcp[server].early_count;

        return false;
    };

    size_t at = 0;

    for(int round = 0; round < 2000 && net_tcp_readable(B(), server) < sent.size(); round++)
    {
        if(at < sent.size())
        {
            int n = net_tcp_send(A(), client, sent.data() + at, sent.size() - at);

            ASSERT_GE(n, 0);
            at += (size_t)n;
        }

        Pump(lose);
        Advance(NET_TICK_MS, lose);
    }

    // What came after the gap was kept, as one run, and told; only the lost segment went twice, not all those after
    // it. And no segment but the last went short of the MSS while others were on their way (RFC 1122, 4.2.3.4).
    EXPECT_EQ(1u, lost);
    EXPECT_EQ(1u, most_early);
    EXPECT_GT(sacks, 0u);
    EXPECT_EQ(1u, again);
    EXPECT_EQ(0u, small);
    EXPECT_EQ((sent.size() + 1459) / 1460 + 1, data);
    EXPECT_EQ(0, B()->tcp[server].early_count);
    EXPECT_EQ(sent, Read(B(), server));
}

TEST_F(Tcp, SackSendsAgainOnlyTheLostSegment)
{
    int client, server;

    Connect(client, server);

    net_tcp_conn  &c = A()->tcp[client];
    const uint32_t M = c.mss, first = SendWindow(client, 20);
    auto           S = [&](uint32_t i) { return first + i * M; };

    // Segment 3 is lost. The first three came; the next three come, each ACK a duplicate in RFC 6675's sense.
    Ack(client, S(3));
    EXPECT_TRUE(TakeSent().empty());
    Ack(client, S(3),
        {
            {S(4), S(5)}
    });
    Ack(client, S(3),
        {
            {S(4), S(6)}
    });
    EXPECT_TRUE(TakeSent().empty());
    EXPECT_FALSE(c.recovering);
    EXPECT_EQ(2, c.dupacks);

    // The third: fast retransmit of segment 3 alone, and the recovery, to HighData, with half of the 17 segments.
    Ack(client, S(3),
        {
            {S(4), S(7)}
    });

    auto sent = TakeSent();

    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ(S(3), sent[0].first);
    EXPECT_EQ(M, sent[0].second);
    EXPECT_TRUE(c.recovering);
    EXPECT_EQ(S(20), c.recover);
    EXPECT_EQ(17 * M / 2, c.ssthresh);
    EXPECT_EQ(c.ssthresh, c.cwnd);

    // The rest comes: nothing else is lost, and nothing else goes.
    for(uint32_t i = 8; i <= 20; i++)
        Ack(client, S(3),
            {
                {S(4), S(i)}
        });

    EXPECT_TRUE(TakeSent().empty());

    // Segment 3 comes: a full ACK ends the recovery, with the window at ssthresh.
    Ack(client, S(20));
    EXPECT_FALSE(c.recovering);
    EXPECT_EQ(17 * M / 2, c.cwnd);
    EXPECT_EQ(0, c.sacked.count);
    EXPECT_TRUE(TakeSent().empty());
    EXPECT_EQ(0u, c.send_length);
}

TEST_F(Tcp, SackFillsSeveralHolesAsThePipeAllows)
{
    int client, server;

    Connect(client, server);

    net_tcp_conn  &c = A()->tcp[client];
    const uint32_t M = c.mss, first = SendWindow(client, 20);
    auto           S      = [&](uint32_t i) { return first + i * M; };
    auto           expect = [&](std::vector<uint32_t> segments)
    {
        auto sent = TakeSent();

        ASSERT_EQ(segments.size(), sent.size());

        for(size_t i = 0; i < sent.size(); i++)
        {
            EXPECT_EQ(S(segments[i]), sent[i].first);
            EXPECT_EQ(M, sent[i].second);
        }
    };

    // Segments 3, 7 and 12 are lost. Three duplicate ACKs: segment 3 goes again, and the window is 8.5 segments.
    Ack(client, S(3));
    Ack(client, S(3),
        {
            {S(4), S(5)}
    });
    Ack(client, S(3),
        {
            {S(4), S(6)}
    });
    Ack(client, S(3),
        {
            {S(4), S(7)}
    });
    expect({3});
    ASSERT_EQ(17 * M / 2, c.cwnd);

    // Segments 8 to 11: 7 is deemed lost once three are SACKed above it, but the pipe is still too full.
    Ack(client, S(3),
        {
            {S(8), S(9)},
            {S(4), S(7)}
    });
    Ack(client, S(3),
        {
            {S(8), S(10)},
            {S(4),  S(7)}
    });
    Ack(client, S(3),
        {
            {S(8), S(11)},
            {S(4),  S(7)}
    });
    Ack(client, S(3),
        {
            {S(8), S(12)},
            {S(4),  S(7)}
    });
    expect({});
    EXPECT_EQ(9 * M, tcp_sack_pipe(&c.sacked, c.snd_una, c.snd_max, c.high_rxt, M));

    // Segment 13: a pipe of 8 segments. Segment 14: of 7, which leaves room for 7, the lost hole (rule 1).
    Ack(client, S(3),
        {
            {S(13), S(14)},
            { S(8), S(12)},
            { S(4),  S(7)}
    });
    expect({});
    Ack(client, S(3),
        {
            {S(13), S(15)},
            { S(8), S(12)},
            { S(4),  S(7)}
    });
    expect({7});
    EXPECT_EQ(S(8), c.high_rxt);

    // Segment 15: 12 is deemed lost, and goes; then nothing: no new data, no hole below the highest run, and no rescue
    // before the cumulative ACK passes the first segment sent again.
    Ack(client, S(3),
        {
            {S(13), S(16)},
            { S(8), S(12)},
            { S(4),  S(7)}
    });
    expect({12});

    for(uint32_t i = 17; i <= 20; i++)
        Ack(client, S(3),
            {
                {S(13),  S(i)},
                { S(8), S(12)},
                { S(4),  S(7)}
        });

    expect({});

    // Segment 3 comes: a partial ACK, with nothing to send. Then 7 and 12: the full ACK.
    Ack(client, S(7),
        {
            {S(13), S(20)},
            { S(8), S(12)}
    });
    expect({});
    EXPECT_TRUE(c.recovering);
    Ack(client, S(12),
        {
            {S(13), S(20)}
    });
    expect({});
    Ack(client, S(20));
    expect({});
    EXPECT_FALSE(c.recovering);
    EXPECT_EQ(0u, c.send_length);
}

TEST_F(Tcp, SackSendsNewDataWithinThePipeDuringRecovery)
{
    int client, server;

    Connect(client, server);

    net_tcp_conn  &c = A()->tcp[client];
    const uint32_t M = c.mss, first = SendWindow(client, 20);
    auto           S = [&](uint32_t i) { return first + i * M; };

    // 40 segments more to send: the window of 20 holds them back.
    std::string more(40 * M, 'n');

    ASSERT_EQ((int)more.size(), net_tcp_send(A(), client, more.data(), more.size()));
    ASSERT_TRUE(TakeSent().empty());

    // Segment 0 is lost. The first two duplicate ACKs each let Limited Transmit send a new segment, as SACKed bytes
    // have left the pipe (RFC 6675, 5, step 3). The third begins the recovery with a window of half of the 20 sent
    // before them, and sends segment 0 again. The pipe is then 19 segments: segment 0 sent again and 18 not SACKed.
    // Each ACK takes one off; once it has come down to 9, each ACK sends a new segment.
    for(uint32_t i = 2; i <= 20; i++)
    {
        Ack(client, S(0),
            {
                {S(1), S(i)}
        });

        auto sent = TakeSent();

        if(i == 2 || i == 3)
        {
            ASSERT_EQ(1u, sent.size());
            EXPECT_EQ(S(20 + i - 2), sent[0].first);
            EXPECT_FALSE(c.recovering);
        }
        else if(i == 4)
        {
            ASSERT_EQ(1u, sent.size());
            EXPECT_EQ(S(0), sent[0].first);
            EXPECT_TRUE(c.recovering);
            EXPECT_EQ(10 * M, c.cwnd);
            EXPECT_EQ(19 * M, tcp_sack_pipe(&c.sacked, c.snd_una, c.snd_max, c.high_rxt, M));
        }
        else if(i < 14)
            EXPECT_TRUE(sent.empty());
        else
        {
            ASSERT_EQ(1u, sent.size());
            EXPECT_EQ(S(22 + i - 14), sent[0].first);
            EXPECT_EQ(10 * M, tcp_sack_pipe(&c.sacked, c.snd_una, c.snd_max, c.high_rxt, M));
        }
    }

    // Segment 0 comes, and the ACK reaches segment 20: short of RecoveryPoint, 22, as Limited Transmit sent 20 and
    // 21 before the recovery began. Once all is acknowledged it ends, and the window of 10 segments sends 10.
    Ack(client, S(20),
        {
            {S(21), S(23)}
    });
    EXPECT_TRUE(c.recovering);
    Ack(client, S(29));
    EXPECT_FALSE(c.recovering);
    EXPECT_EQ(10u, TakeSent().size());
}

TEST_F(Tcp, NewRenoSendsTheNextHoleOnEachPartialAck)
{
    int client, server;

    ConnectWithoutSack(client, server);

    net_tcp_conn  &c = A()->tcp[client];
    const uint32_t M = c.mss, first = SendWindow(client, 20);
    auto           S = [&](uint32_t i) { return first + i * M; };

    // Segments 3, 7 and 12 are lost. The third duplicate ACK sends 3 again: ssthresh is half of the 17 segments on
    // their way, and the window is that and the three segments the duplicate ACKs tell have left (RFC 6582, 3.2).
    Ack(client, S(3));

    for(int i = 0; i < 3; i++) Ack(client, S(3));

    auto sent = TakeSent();

    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ(S(3), sent[0].first);
    EXPECT_EQ(M, sent[0].second);
    EXPECT_TRUE(c.recovering);
    EXPECT_EQ(S(20), c.recover);
    EXPECT_EQ(17 * M / 2, c.ssthresh);
    EXPECT_EQ(17 * M / 2 + 3 * M, c.cwnd);

    // Segments 8 to 11 and 13 to 19: each duplicate ACK grows the window by a segment; there is no new data to send.
    for(int i = 0; i < 11; i++) Ack(client, S(3));

    EXPECT_TRUE(TakeSent().empty());
    EXPECT_EQ(17 * M / 2 + 14 * M, c.cwnd);

    // Segment 3 comes: a partial ACK, of 4 segments. Segment 7 goes at once, the recovery goes on, the window comes
    // down by 4 segments and up by one, and the timer starts again.
    clock += 10;
    Ack(client, S(7));
    sent = TakeSent();
    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ(S(7), sent[0].first);
    EXPECT_TRUE(c.recovering);
    EXPECT_EQ(17 * M / 2 + 11 * M, c.cwnd);
    EXPECT_EQ(clock + c.rto, c.rto_at);

    // Segment 7 comes: the second partial ACK sends 12, and leaves the timer as it was.
    uint64_t timer = c.rto_at;

    clock += 10;
    Ack(client, S(12));
    sent = TakeSent();
    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ(S(12), sent[0].first);
    EXPECT_TRUE(c.recovering);
    EXPECT_EQ(17 * M / 2 + 7 * M, c.cwnd);
    EXPECT_EQ(timer, c.rto_at);

    // Segment 12 comes: the full ACK ends the recovery; with nothing on its way, the window is two segments.
    Ack(client, S(20));
    EXPECT_FALSE(c.recovering);
    EXPECT_EQ(2 * M, c.cwnd);
    EXPECT_TRUE(TakeSent().empty());
    EXPECT_EQ(0u, c.rto_at);

    // Three duplicate ACKs of what was sent before the recovery's end do not begin another (RFC 6582, 3.2, step 2).
    std::string more(M, 'm');

    ASSERT_EQ((int)M, net_tcp_send(A(), client, more.data(), more.size()));
    ASSERT_EQ(1u, TakeSent().size());

    for(int i = 0; i < 3; i++) Ack(client, S(20));

    EXPECT_FALSE(c.recovering);
    EXPECT_TRUE(TakeSent().empty());
}

TEST_F(Tcp, SackDoesNotSendAgainWhatCameOutOfOrder)
{
    int client, server;

    Connect(client, server);

    net_tcp_conn  &c = A()->tcp[client];
    const uint32_t M = c.mss, first = SendWindow(client, 10);
    auto           S = [&](uint32_t i) { return first + i * M; };

    // Segment 3 comes after 4 and 5: two duplicate ACKs, two segments SACKed above it, which is not a loss.
    Ack(client, S(3));
    Ack(client, S(3),
        {
            {S(4), S(5)}
    });
    Ack(client, S(3),
        {
            {S(4), S(6)}
    });
    EXPECT_FALSE(c.recovering);
    Ack(client, S(6));
    Ack(client, S(10));
    EXPECT_FALSE(c.recovering);
    EXPECT_TRUE(TakeSent().empty());
    EXPECT_EQ(0u, c.send_length);
    EXPECT_EQ(0, c.sacked.count);
}

TEST_F(Tcp, SackEntersRecoveryOnBytesSackedBeforeThreeDuplicates)
{
    int client, server;

    Connect(client, server);

    net_tcp_conn  &c = A()->tcp[client];
    const uint32_t M = c.mss, first = SendWindow(client, 10);
    auto           S = [&](uint32_t i) { return first + i * M; };

    // One ACK, the delayed answer to three segments past a hole, SACKs them all: IsLost(HighACK + 1) is true.
    Ack(client, S(0),
        {
            {S(1), S(4)}
    });

    auto sent = TakeSent();

    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ(S(0), sent[0].first);
    EXPECT_TRUE(c.recovering);
    EXPECT_EQ(1, c.dupacks);
}

TEST_F(Tcp, ForgetsWhatWasSackedOnATimeoutAndSkipsItGoingBack)
{
    int client, server;

    Connect(client, server);

    net_tcp_conn  &c = A()->tcp[client];
    const uint32_t M = c.mss, first = SendWindow(client, 20);
    auto           S = [&](uint32_t i) { return first + i * M; };

    // Segment 3 is lost, and so is its fast retransmission.
    Ack(client, S(3));
    Ack(client, S(3),
        {
            {S(4), S(5)}
    });
    Ack(client, S(3),
        {
            {S(4), S(6)}
    });
    Ack(client, S(3),
        {
            {S(4), S(7)}
    });
    ASSERT_EQ(1u, TakeSent().size());
    ASSERT_TRUE(c.recovering);

    uint32_t ssthresh = c.ssthresh;

    // The timer: the recovery ends, the scoreboard is forgotten (RFC 2018, 8), RecoveryPoint is HighData, ssthresh
    // stays as the recovery left it (RFC 5681: FlightSize is still 17 segments), and segment 3 goes once more.
    for(int guard = 0; guard < 100 && c.retries == 0; guard++)
    {
        clock += NET_TICK_MS;
        net_tcp_tick(A());
    }

    auto sent = TakeSent();

    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ(S(3), sent[0].first);
    EXPECT_FALSE(c.recovering);
    EXPECT_EQ(0, c.sacked.count);
    EXPECT_EQ(S(20), c.recover);
    EXPECT_EQ(ssthresh, c.ssthresh);
    EXPECT_EQ(M, c.cwnd);

    // Duplicate ACKs that SACK what the receiver still holds do not begin a recovery before the cumulative ACK
    // reaches RecoveryPoint (RFC 6675, 5.1); going back, what they SACK is skipped.
    Ack(client, S(3),
        {
            {S(4), S(7)}
    });
    Ack(client, S(3),
        {
            {S(4), S(8)}
    });
    Ack(client, S(3),
        {
            {S(4), S(9)}
    });
    EXPECT_FALSE(c.recovering);
    EXPECT_TRUE(TakeSent().empty());

    // Segment 3 comes, and the ACK SACKs 10 and 11 past a hole at 9: with its window of two segments, A sends 9, skips
    // what was SACKed, and sends 12.
    Ack(client, S(9),
        {
            {S(10), S(12)}
    });
    sent = TakeSent();
    ASSERT_EQ(2u, sent.size());
    EXPECT_EQ(S(9), sent[0].first);
    EXPECT_EQ(S(12), sent[1].first);
    EXPECT_FALSE(c.recovering);

    // The rest comes: the window grows, and only what was never SACKed goes.
    Ack(client, S(13));
    sent = TakeSent();
    ASSERT_EQ(3u, sent.size());
    EXPECT_EQ(S(13), sent[0].first);
    EXPECT_EQ(S(15), sent[2].first);
}

TEST_F(Tcp, SackRescuesALostTailWithoutATimeout)
{
    int client, server;

    Connect(client, server);

    net_tcp_conn  &c = A()->tcp[client];
    const uint32_t M = c.mss, first = SendWindow(client, 10);
    auto           S = [&](uint32_t i) { return first + i * M; };

    // Segments 0 and 9, the last, are lost: 0 goes again at the third duplicate ACK, and nothing tells of 9.
    Ack(client, S(0),
        {
            {S(1), S(2)}
    });
    Ack(client, S(0),
        {
            {S(1), S(3)}
    });
    Ack(client, S(0),
        {
            {S(1), S(4)}
    });

    auto sent = TakeSent();

    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ(S(0), sent[0].first);

    for(uint32_t i = 5; i <= 9; i++)
        Ack(client, S(0),
            {
                {S(1), S(i)}
        });

    EXPECT_TRUE(TakeSent().empty());

    // Segment 0 comes: the partial ACK passes RescueRxt, and with no hole below a run and no new data, the rescue
    // retransmission sends the last segment (RFC 6675, NextSeg's rule 4), once.
    Ack(client, S(9));
    sent = TakeSent();
    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ(S(9), sent[0].first);
    EXPECT_EQ(M, sent[0].second);
    EXPECT_EQ(S(10), c.rescue_end);
    Ack(client, S(9));
    EXPECT_TRUE(TakeSent().empty());
    Ack(client, S(10));
    EXPECT_FALSE(c.recovering);
    EXPECT_EQ(0u, c.send_length);
}

TEST_F(Tcp, RecoversFromSeveralLossesInAWindowWithoutATimeout)
{
    for(bool sack : {true, false})
    {
        SCOPED_TRACE(sack ? "SACK" : "NewReno");
        TearDown();
        wire.clear();
        SetUp();

        int client, server;

        if(sack)
            Connect(client, server);
        else
            ConnectWithoutSack(client, server);

        std::string sent(200000, '\0');

        for(size_t i = 0; i < sent.size(); i++) sent[i] = (char)(i * 7 + i / 1000);

        // Four segments of a window are lost, three of them apart, the first time they go; and later a lone one.
        std::set<uint32_t> lost, seen;
        unsigned           again = 0, timeouts = 0;
        uint32_t           base = A()->tcp[client].snd_nxt;
        const uint32_t     M    = A()->tcp[client].mss;
        auto               lose = [&](int to, const std::vector<uint8_t> &f)
        {
            if(A()->tcp[client].retries) timeouts++;

            if(to != 1 || !PayloadOf(f)) return false;

            uint32_t seq = net_get32(f.data() + 14 + (f[14] & 15) * 4 + 4), segment = (seq - base) / M;

            if(!seen.insert(seq).second)
            {
                again++;
                return false;
            }

            if(segment == 40 || segment == 44 || segment == 45 || segment == 51 || segment == 120)
            {
                lost.insert(seq);
                return true;
            }

            return false;
        };

        size_t at = 0;

        for(int round = 0; round < 3000 && net_tcp_readable(B(), server) < sent.size(); round++)
        {
            if(at < sent.size())
            {
                int n = net_tcp_send(A(), client, sent.data() + at, sent.size() - at);

                ASSERT_GE(n, 0);
                at += (size_t)n;
            }

            Pump(lose);
            Advance(NET_TICK_MS, lose);
        }

        // Each lost segment went once more, and nothing else; the timer never ran out.
        EXPECT_EQ(5u, lost.size());
        EXPECT_EQ(lost.size(), again);
        EXPECT_EQ(0u, timeouts);
        EXPECT_FALSE(A()->tcp[client].recovering);
        EXPECT_TRUE(sent == Read(B(), server));
    }
}

TEST_F(Tcp, GivesUpOpeningAtOnceWhenARouterSaysTheHostCannotBeReached)
{
    int  client;
    auto syn = SynLost(client);

    ASSERT_FALSE(syn.empty());
    ASSERT_EQ(TCP_SYN_SENT, A()->tcp[client].state);
    ToA(IcmpError(syn, NET_ICMP_UNREACHABLE, NET_ICMP_NET_UNREACHABLE));
    EXPECT_EQ(TCP_CLOSED, A()->tcp[client].state);
    EXPECT_EQ(TCP_ERROR_NO_ROUTE, A()->tcp[client].error);

    // The time to live running out on the way says the same.
    syn = SynLost(client);
    ToA(IcmpError(syn, NET_ICMP_TIME_EXCEEDED, 0));
    EXPECT_EQ(TCP_ERROR_NO_ROUTE, A()->tcp[client].error);
}

TEST_F(Tcp, IsRefusedWhenThePeerSaysThePortOrProtocolIsNotThere)
{
    int  client;
    auto syn = SynLost(client);

    ToA(IcmpError(syn, NET_ICMP_UNREACHABLE, NET_ICMP_PORT_UNREACHABLE, 0, kIpB));
    EXPECT_EQ(TCP_CLOSED, A()->tcp[client].state);
    EXPECT_EQ(TCP_ERROR_REFUSED, A()->tcp[client].error);

    syn = SynLost(client);
    ToA(IcmpError(syn, NET_ICMP_UNREACHABLE, NET_ICMP_PROTOCOL_UNREACHABLE, 0, kIpB));
    EXPECT_EQ(TCP_ERROR_REFUSED, A()->tcp[client].error);
}

TEST_F(Tcp, IgnoresErrorsNotAboutWhatItSent)
{
    int  client;
    auto syn = SynLost(client);

    // Another sequence number than the SYN's: forged, or old.
    auto     other = syn;
    uint8_t *t     = other.data() + 14 + 20;

    net_put32(t + 4, net_get32(t + 4) + 1000);
    ToA(IcmpError(other, NET_ICMP_UNREACHABLE, NET_ICMP_HOST_UNREACHABLE));

    // Another port.
    other = syn;
    t     = other.data() + 14 + 20;
    net_put16(t, (uint16_t)(net_get16(t) + 1));
    ToA(IcmpError(other, NET_ICMP_UNREACHABLE, NET_ICMP_HOST_UNREACHABLE));

    // Another peer.
    other = syn;
    net_put32(other.data() + 14 + 16, kRouter);
    ToA(IcmpError(other, NET_ICMP_UNREACHABLE, NET_ICMP_HOST_UNREACHABLE));

    // Sent to a broadcast address.
    ToA(IcmpError(syn, NET_ICMP_UNREACHABLE, NET_ICMP_HOST_UNREACHABLE, 0, kRouter, 0x0A0000FF));

    // A bad checksum.
    auto bad = IcmpError(syn, NET_ICMP_UNREACHABLE, NET_ICMP_HOST_UNREACHABLE);

    bad[14 + 20 + 2] ^= 1;
    ToA(bad);

    EXPECT_EQ(TCP_SYN_SENT, A()->tcp[client].state);
}

TEST_F(Tcp, KeepsAnOpenConnectionAndTellsTheErrorWhenItTimesOut)
{
    int client, server;

    Connect(client, server);

    std::vector<uint8_t> segment;
    auto                 lose = [&](int to, const std::vector<uint8_t> &f)
    {
        if(to != 1 || net_get16(f.data() + 12) != NET_TYPE_IPV4) return false;

        if(segment.empty() && PayloadOf(f)) segment = f;

        return true;
    };

    ASSERT_EQ(5, net_tcp_send(A(), client, "hello", 5));
    Pump(lose);
    ASSERT_FALSE(segment.empty());

    // Even a hard error leaves an open connection be (RFC 5927): the peer may be reached again.
    ToA(IcmpError(segment, NET_ICMP_UNREACHABLE, NET_ICMP_PORT_UNREACHABLE));
    ToA(IcmpError(segment, NET_ICMP_UNREACHABLE, NET_ICMP_HOST_UNREACHABLE));
    EXPECT_EQ(TCP_ESTABLISHED, A()->tcp[client].state);

    Advance(600000, lose);
    EXPECT_EQ(TCP_CLOSED, A()->tcp[client].state);
    EXPECT_EQ(TCP_ERROR_NO_ROUTE, A()->tcp[client].error);
}

TEST_F(Tcp, ForgetsAnErrorOnceThePeerAnswers)
{
    int client, server;

    Connect(client, server);

    std::vector<uint8_t> segment;
    auto                 first = [&](int to, const std::vector<uint8_t> &f)
    {
        if(to != 1 || !PayloadOf(f) || !segment.empty()) return false;

        segment = f;
        return true;
    };

    ASSERT_EQ(5, net_tcp_send(A(), client, "hello", 5));
    Pump(first);
    ToA(IcmpError(segment, NET_ICMP_UNREACHABLE, NET_ICMP_HOST_UNREACHABLE));
    EXPECT_EQ(TCP_ERROR_NO_ROUTE, A()->tcp[client].soft_error);

    // The segment goes again, and its ACK comes.
    Advance(3000);
    EXPECT_EQ("hello", Read(B(), server));
    EXPECT_EQ(TCP_ERROR_NONE, A()->tcp[client].soft_error);
}

TEST_F(Tcp, SendsSmallerSegmentsWhenThePathNeedsThem)
{
    int client, server;

    Connect(client, server);
    ASSERT_EQ(1460, A()->tcp[client].mss);

    // A router on the way takes no more than 576 bytes, and says so.
    size_t errors = 0, largest = 0;
    auto   path = [&](int to, const std::vector<uint8_t> &f)
    {
        if(to != 1 || !PayloadOf(f)) return false;

        if(net_get16(f.data() + 14 + 2) > 576)
        {
            errors++;
            wire.push_back({0, IcmpError(f, NET_ICMP_UNREACHABLE, NET_ICMP_NEEDS_FRAGMENTING, 576)});
            return true;
        }

        largest = std::max(largest, PayloadOf(f));
        return false;
    };

    std::string data(20000, 'x');

    for(size_t i = 0; i < data.size(); i++) data[i] = (char)('a' + i % 26);

    ASSERT_EQ((int)data.size(), net_tcp_send(A(), client, data.data(), data.size()));
    Pump(path);
    EXPECT_EQ(536, A()->tcp[client].mss);
    EXPECT_GT(errors, 0u);
    EXPECT_EQ(536u, largest);

    // All of it came at once, without waiting for a timeout.
    EXPECT_EQ(data, Read(B(), server));
    EXPECT_EQ(0, A()->tcp[client].retries);
}

TEST_F(Tcp, GuessesThePathsMtuFromAnOldRouter)
{
    int client, server;

    Connect(client, server);

    std::vector<uint8_t> segment;
    auto                 big = [&](int to, const std::vector<uint8_t> &f)
    {
        if(to != 1 || PayloadOf(f) != 1460 || !segment.empty()) return false;

        segment = f;
        return true;
    };

    std::string data(3000, 'y');

    net_tcp_send(A(), client, data.data(), data.size());
    Pump(big);
    ASSERT_FALSE(segment.empty());

    // No MTU in the error: the plateau under 1500 bytes, 1492 (RFC 1191).
    ToA(IcmpError(segment, NET_ICMP_UNREACHABLE, NET_ICMP_NEEDS_FRAGMENTING));
    EXPECT_EQ(1452, A()->tcp[client].mss);
    Pump();
    EXPECT_EQ(data, Read(B(), server));
}