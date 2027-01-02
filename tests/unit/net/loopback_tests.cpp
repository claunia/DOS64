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
 * @file loopback_tests.cpp
 * @brief Tests of the network's loopback interface: one stack talking to itself.
 */

#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "net/dns.h"
#include "net/stack.h"

namespace
{
const uint8_t  kMac[6]   = {0x52, 0x54, 0x00, 0x00, 0x00, 0x0A};
const uint32_t kCard     = 0x0A000001;
const uint32_t kLoopback = 0x7F000001;

class Loopback : public ::testing::Test
{
protected:
    void SetUp() override
    {
        net_platform platform = {Transmit, Milliseconds, this, Allocate, Release, Looped};

        net_init(&stack, &platform);
        net_udp_init(&stack);
        net_tcp_init(&stack);
        net_icmp_init(&stack, Icmp, this);
    }

    void TearDown() override
    {
        Run();

        for(int i = 0; i < NET_TCP_CONNECTIONS; i++)
            if(stack.tcp[i].used) net_tcp_abort(&stack, i);

        Run();
    }

    static bool Transmit(void *context, int, const void *, size_t)
    {
        static_cast<Loopback *>(context)->frames++;
        return true;
    }

    static uint64_t Milliseconds(void *context) { return static_cast<Loopback *>(context)->clock; }

    static void *Allocate(void *, size_t bytes) { return std::calloc(1, bytes); }

    static void Release(void *, void *block) { std::free(block); }

    static void Looped(void *context) { static_cast<Loopback *>(context)->waits++; }

    static void Icmp(void *context, const net_icmp_event *event)
    {
        if(event->type == NET_ICMP_ECHO_REPLY) static_cast<Loopback *>(context)->replies.push_back(event->from);
    }

    static void Datagram(net_stack *, void *context, const net_udp_datagram *d)
    { static_cast<Loopback *>(context)->datagrams.push_back(*d), static_cast<Loopback *>(context)->bytes = d->length; }

    /** Delivers what waits on the loopback interface until nothing does. */
    void Run()
    {
        for(int guard = 0; guard < 10000 && stack.loop_first; guard++) net_loopback_run(&stack);
    }

    /** Opens a connection to a listener at @p address, sends more than a window and reads it at the other end. */
    void Stream(uint32_t address, uint16_t port)
    {
        int listener = net_tcp_listen(&stack, port, 4);

        ASSERT_GE(listener, 0);

        int client = net_tcp_connect(&stack, address, port);

        ASSERT_GE(client, 0);
        Run();

        int server = net_tcp_accept(&stack, listener);

        ASSERT_GE(server, 0);
        EXPECT_EQ(stack.tcp[client].state, TCP_ESTABLISHED);
        EXPECT_EQ(stack.tcp[client].local, address);
        EXPECT_EQ(stack.tcp[server].remote, address);

        std::vector<uint8_t> sent(600000), got;

        for(size_t i = 0; i < sent.size(); i++) sent[i] = (uint8_t)(i * 31 >> 3);

        size_t done = 0;

        for(int guard = 0; guard < 10000 && got.size() < sent.size(); guard++)
        {
            if(done < sent.size())
            {
                int n = net_tcp_send(&stack, client, sent.data() + done, sent.size() - done);

                if(n > 0) done += (size_t)n;
            }

            Run();

            uint8_t piece[4096];
            int     n;

            while((n = net_tcp_receive(&stack, server, piece, sizeof(piece))) > 0)
                got.insert(got.end(), piece, piece + n);

            clock += NET_TICK_MS;
            net_tcp_tick(&stack);
        }

        EXPECT_EQ(got, sent);
        net_tcp_close(&stack, client);
        net_tcp_close(&stack, server);
        net_tcp_close(&stack, listener);
        Run();
    }

    net_stack                     stack  = {};
    uint64_t                      clock  = 1000;
    int                           frames = 0, waits = 0;
    std::vector<uint32_t>         replies;
    std::vector<net_udp_datagram> datagrams;
    size_t                        bytes = 0;
};

TEST_F(Loopback, CarriesAStreamWithoutACard)
{
    Stream(kLoopback, 7000);
    EXPECT_EQ(frames, 0);
}

TEST_F(Loopback, CarriesAStreamToTheCardsOwnAddress)
{
    ASSERT_EQ(net_interface_add(&stack, 1, kMac, 1500), 0);
    net_interface_set_ipv4(&stack, 0, kCard, 0xFFFFFF00, 0);

    int announced = frames;

    Stream(kCard, 7000);
    EXPECT_EQ(frames, announced) << "nothing for this computer goes on the wire";
}

TEST_F(Loopback, CarriesDatagramsOfAnySizeWhole)
{
    ASSERT_NE(net_udp_bind(&stack, 9000, Datagram, this), 0);

    std::vector<uint8_t> data(65507, 7);

    ASSERT_EQ(net_udp_send(&stack, -1, 0, 9001, kLoopback, 9000, data.data(), data.size()), NET_OK);
    EXPECT_EQ(waits, 1);
    EXPECT_TRUE(datagrams.empty()) << "delivery waits for net_loopback_run()";
    Run();
    ASSERT_EQ(datagrams.size(), 1u);
    EXPECT_EQ(datagrams[0].source, kLoopback);
    EXPECT_EQ(datagrams[0].source_port, 9001);
    EXPECT_EQ(bytes, data.size());
    EXPECT_EQ(stack.interfaces[NET_LOOPBACK].counters.ipv4_fragments, 0u);
}

TEST_F(Loopback, AnswersEchoesOfThe127Network)
{
    ASSERT_EQ(net_icmp_echo(&stack, 0x7F010203, 1, 1, 0, "ping", 4), NET_OK);
    Run();
    ASSERT_EQ(replies.size(), 1u);
    EXPECT_EQ(replies[0], 0x7F010203u);
}

TEST_F(Loopback, DropsWhatItsQueueHasNoRoomFor)
{
    std::vector<uint8_t> data(65507, 7);
    int                  sent = 0;

    while(net_udp_send(&stack, -1, 0, 9001, kLoopback, 9000, data.data(), data.size()) == NET_OK && sent < 100) sent++;

    EXPECT_EQ(sent, NET_LOOPBACK_QUEUE / 65535);
    Run();
    EXPECT_EQ(stack.loop_bytes, 0u);
}

TEST_F(Loopback, IgnoresThe127NetworkFromACard)
{
    ASSERT_EQ(net_interface_add(&stack, 1, kMac, 1500), 0);
    ASSERT_NE(net_udp_bind(&stack, 9000, Datagram, this), 0);

    // An interface without an address takes any destination, but not these.
    uint8_t frame[60] = {};

    std::memcpy(frame, kMac, 6);
    net_put16(frame + 12, NET_TYPE_IPV4);

    uint8_t *ip = frame + NET_ETHER_HEADER;

    ip[0] = 0x45;
    net_put16(ip + 2, NET_IPV4_HEADER + NET_UDP_HEADER);
    ip[8] = 64;
    ip[9] = NET_PROTOCOL_UDP;
    net_put32(ip + 12, 0x0A000002);
    net_put32(ip + 16, kLoopback);
    net_put16(ip + 10, net_checksum(ip, NET_IPV4_HEADER));
    net_put16(ip + NET_IPV4_HEADER, 5);
    net_put16(ip + NET_IPV4_HEADER + 2, 9000);
    net_put16(ip + NET_IPV4_HEADER + 4, NET_UDP_HEADER);
    net_input(&stack, 1, frame, sizeof(frame));
    EXPECT_TRUE(datagrams.empty());
    EXPECT_EQ(stack.interfaces[0].counters.ipv4_bad, 1u);
}

TEST_F(Loopback, NamesItLocalhost)
{
    net_dns dns;

    net_dns_init(&dns);
    ASSERT_EQ(net_dns_lookup(&stack, &dns, "LocalHost", nullptr, 0, "example.org"), DNS_DONE);
    EXPECT_EQ(dns.addresses[0], kLoopback);
}
}  // namespace