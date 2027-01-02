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
 * @file multicast_tests.cpp
 * @brief Tests of IPv4 multicast and IGMPv2: one stack, whose frames are looked at.
 */

#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <vector>

#include "net/stack.h"

namespace
{
const uint8_t  kMac[6]      = {0x52, 0x54, 0x00, 0x00, 0x00, 0x0A};
const uint8_t  kPeer[6]     = {0x52, 0x54, 0x00, 0x00, 0x00, 0x0B};
const uint32_t kIp          = 0x0A000001;
const uint32_t kPeerIp      = 0x0A000002;
const uint32_t kGroup       = 0xE1010203;  ///< 225.1.2.3
const uint8_t  kGroupMac[6] = {0x01, 0x00, 0x5E, 0x01, 0x02, 0x03};

class Multicast : public ::testing::Test
{
protected:
    void SetUp() override
    {
        net_platform platform = {Transmit, Milliseconds, this, Allocate, Release};

        net_init(&stack, &platform);
        net_udp_init(&stack);
        net_igmp_init(&stack);
        ASSERT_NE(net_udp_bind(&stack, 9000, Datagram, this), 0);
    }

    void Card()
    {
        ASSERT_EQ(net_interface_add(&stack, 1, kMac, 1500), 0);
        net_interface_set_ipv4(&stack, 0, kIp, 0xFFFFFF00, 0);
        frames.clear();
    }

    static bool Transmit(void *context, int, const void *frame, size_t length)
    {
        auto *f = static_cast<const uint8_t *>(frame);

        static_cast<Multicast *>(context)->frames.emplace_back(f, f + length);
        return true;
    }

    static uint64_t Milliseconds(void *context) { return static_cast<Multicast *>(context)->clock; }

    static void *Allocate(void *, size_t bytes) { return std::calloc(1, bytes); }

    static void Release(void *, void *block) { std::free(block); }

    static void Datagram(net_stack *, void *context, const net_udp_datagram *d)
    { static_cast<Multicast *>(context)->received.push_back(*d); }

    void Advance(uint64_t ms)
    {
        for(uint64_t t = 0; t < ms; t += NET_TICK_MS)
        {
            clock += NET_TICK_MS;
            net_tick(&stack);
        }
    }

    /** The IGMP messages sent since the last call: their types and groups. */
    std::vector<std::pair<int, uint32_t>> Igmp()
    {
        std::vector<std::pair<int, uint32_t>> found;

        for(auto &f : frames)
            if(net_get16(f.data() + 12) == NET_TYPE_IPV4 && f[14 + 9] == NET_PROTOCOL_IGMP)
            {
                const uint8_t *ip = f.data() + 14;

                EXPECT_EQ(ip[0], 0x46) << "the Router Alert option";
                EXPECT_EQ(ip[8], 1);
                EXPECT_EQ(net_checksum(ip, 24), 0);
                EXPECT_EQ(net_checksum(ip + 24, 8), 0);
                found.emplace_back(ip[24], net_get32(ip + 28));
            }

        frames.clear();
        return found;
    }

    /** A frame from the peer to @p destination. */
    void Arrives(uint32_t source, uint32_t destination, uint8_t protocol, const std::vector<uint8_t> &payload)
    {
        std::vector<uint8_t> f(14 + 20 + payload.size());

        std::memcpy(f.data(), destination == kIp ? kMac : kGroupMac, 6);
        std::memcpy(f.data() + 6, kPeer, 6);
        net_put16(f.data() + 12, NET_TYPE_IPV4);

        uint8_t *ip = f.data() + 14;

        ip[0] = 0x45;
        net_put16(ip + 2, (uint16_t)(20 + payload.size()));
        ip[8] = 1;
        ip[9] = protocol;
        net_put32(ip + 12, source);
        net_put32(ip + 16, destination);
        net_put16(ip + 10, net_checksum(ip, 20));
        std::memcpy(ip + 20, payload.data(), payload.size());
        net_input(&stack, 1, f.data(), f.size());
    }

    void Udp(uint32_t source, uint32_t destination)
    {
        std::vector<uint8_t> d(12);

        net_put16(d.data(), 5000);
        net_put16(d.data() + 2, 9000);
        net_put16(d.data() + 4, 12);
        Arrives(source, destination, NET_PROTOCOL_UDP, d);
    }

    void Igmp(uint8_t type, uint8_t most, uint32_t group, uint32_t destination)
    {
        std::vector<uint8_t> m(8);

        m[0] = type;
        m[1] = most;
        net_put32(m.data() + 4, group);
        net_put16(m.data() + 2, net_checksum(m.data(), 8));
        Arrives(kPeerIp, destination, NET_PROTOCOL_IGMP, m);
    }

    net_stack                         stack = {};
    uint64_t                          clock = 1000;
    std::vector<std::vector<uint8_t>> frames;
    std::vector<net_udp_datagram>     received;
};

using Messages = std::vector<std::pair<int, uint32_t>>;

TEST_F(Multicast, ReportsAGroupTwiceAndTellsOfLeavingIt)
{
    Card();
    ASSERT_TRUE(net_multicast_join(&stack, kGroup));
    EXPECT_EQ(Igmp(), (Messages{
                          {0x16, kGroup}
    }));
    Advance(1100);
    EXPECT_EQ(Igmp(), (Messages{
                          {0x16, kGroup}
    }));
    ASSERT_TRUE(net_multicast_join(&stack, kGroup));
    net_multicast_leave(&stack, kGroup);
    EXPECT_EQ(Igmp(), Messages{}) << "one member is left";
    net_multicast_leave(&stack, kGroup);
    EXPECT_EQ(Igmp(), (Messages{
                          {0x17, kGroup}
    }));
    EXPECT_FALSE(net_multicast_member(&stack, kGroup));
}

TEST_F(Multicast, ReportsAGroupOnceACardHasAnAddress)
{
    ASSERT_TRUE(net_multicast_join(&stack, kGroup));
    EXPECT_TRUE(frames.empty());
    ASSERT_EQ(net_interface_add(&stack, 1, kMac, 1500), 0);
    net_interface_set_ipv4(&stack, 0, kIp, 0xFFFFFF00, 0);
    EXPECT_EQ(Igmp(), (Messages{
                          {0x16, kGroup}
    }));
}

TEST_F(Multicast, AnswersQueriesUnlessAnotherHostDoes)
{
    Card();
    ASSERT_TRUE(net_multicast_join(&stack, kGroup));
    Advance(1100);
    frames.clear();

    Igmp(0x11, 100, 0, NET_ALL_HOSTS);
    Advance(10100);
    EXPECT_EQ(Igmp(), (Messages{
                          {0x16, kGroup}
    }));

    Igmp(0x11, 100, kGroup, kGroup);
    Igmp(0x16, 0, kGroup, kGroup);
    Advance(10100);
    EXPECT_EQ(Igmp(), Messages{});

    // A querier of IGMPv1 says no time, gets its own reports and is told of no leaving.
    Igmp(0x11, 0, 0, NET_ALL_HOSTS);
    Advance(10100);
    EXPECT_EQ(Igmp(), (Messages{
                          {0x12, kGroup}
    }));
    net_multicast_leave(&stack, kGroup);
    EXPECT_EQ(Igmp(), Messages{});
}

TEST_F(Multicast, TakesOnlyTheGroupsJoined)
{
    Card();
    Udp(kPeerIp, kGroup);
    EXPECT_TRUE(received.empty());
    Udp(kPeerIp, NET_ALL_HOSTS);
    EXPECT_EQ(received.size(), 1u) << "every host is in 224.0.0.1";
    ASSERT_TRUE(net_multicast_join(&stack, kGroup));
    Udp(kPeerIp, kGroup);
    ASSERT_EQ(received.size(), 2u);
    EXPECT_EQ(received[1].destination, kGroup);
    Udp(kIp, kGroup);
    EXPECT_EQ(received.size(), 2u) << "its own, given back by the network, is not taken twice";
}

TEST_F(Multicast, SendsToAGroupsOwnAddressWithoutArp)
{
    Card();
    ASSERT_EQ(net_udp_send_group(&stack, 5000, kGroup, 9000, "abc", 3, 1, true), NET_OK);
    ASSERT_EQ(frames.size(), 1u);
    EXPECT_EQ(std::memcmp(frames[0].data(), kGroupMac, 6), 0);
    EXPECT_EQ(frames[0][14 + 8], 1);
    EXPECT_EQ(stack.loop_first, nullptr) << "nobody here is in the group";

    ASSERT_TRUE(net_multicast_join(&stack, kGroup));
    frames.clear();
    ASSERT_EQ(net_udp_send_group(&stack, 5000, kGroup, 9000, "abc", 3, 4, true), NET_OK);
    net_loopback_run(&stack);
    ASSERT_EQ(received.size(), 1u);
    EXPECT_EQ(received[0].source, kIp);
    ASSERT_EQ(frames.size(), 1u);
    EXPECT_EQ(frames[0][14 + 8], 4);

    frames.clear();
    ASSERT_EQ(net_udp_send_group(&stack, 5000, kGroup, 9000, "abc", 3, 0, true), NET_OK);
    EXPECT_TRUE(frames.empty()) << "a TTL of 0 stays in the computer";
    ASSERT_EQ(net_udp_send_group(&stack, 5000, kGroup, 9000, "abc", 3, 1, false), NET_OK);
    net_loopback_run(&stack);
    EXPECT_EQ(received.size(), 2u);
}

TEST_F(Multicast, LoopsWithoutACard)
{
    EXPECT_EQ(net_udp_send_group(&stack, 5000, kGroup, 9000, "abc", 3, 1, false), NET_NO_ROUTE);
    ASSERT_TRUE(net_multicast_join(&stack, kGroup));
    ASSERT_EQ(net_udp_send_group(&stack, 5000, kGroup, 9000, "abc", 3, 1, true), NET_OK);
    net_loopback_run(&stack);
    ASSERT_EQ(received.size(), 1u);
    EXPECT_EQ(received[0].source, NET_IPV4_LOOPBACK);
}

TEST_F(Multicast, HasNoConnectionToAGroup)
{
    Card();
    net_tcp_init(&stack);
    EXPECT_LT(net_tcp_connect(&stack, kGroup, 80), 0);
    EXPECT_FALSE(net_multicast_join(&stack, kIp));
}
}  // namespace