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
 * @file tcp_tests.cpp
 * @brief Tests of the network's TCP: two stacks talking through a wire that can lose frames.
 */

#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "net/stack.h"

namespace
{
const uint8_t  kMacA[6] = {0x52, 0x54, 0x00, 0x00, 0x00, 0x0A};
const uint8_t  kMacB[6] = {0x52, 0x54, 0x00, 0x00, 0x00, 0x0B};
const uint32_t kIpA     = 0x0A000001;
const uint32_t kIpB     = 0x0A000002;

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

    std::string Read(net_stack *stack, int index)
    {
        std::string text;
        char        buffer[4096];
        int         n;

        while((n = net_tcp_receive(stack, index, buffer, sizeof(buffer))) > 0) text.append(buffer, (size_t)n);

        return text;
    }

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
                sacks++;
                EXPECT_EQ(net_get32(t + 8), B()->tcp[server].rcv_nxt);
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