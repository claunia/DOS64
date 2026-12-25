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
 * @file stack_tests.cpp
 * @brief Tests of the network's stack: checksums, ARP and IPv4.
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <vector>

#include "net/stack.h"

namespace
{
const uint8_t  kOurMac[6]  = {0x52, 0x54, 0x00, 0x12, 0x34, 0x56};
const uint8_t  kPeerMac[6] = {0x52, 0x55, 0x0A, 0x00, 0x02, 0x02};
const uint32_t kOurIp      = 0x0A00020F;  // 10.0.2.15
const uint32_t kPeerIp     = 0x0A000202;  // 10.0.2.2, also the router
const uint32_t kFarIp      = 0x08080808;

struct Received
{
    uint32_t             source, destination;
    uint8_t              protocol, ttl;
    std::vector<uint8_t> payload;
    bool                 broadcast;
};

class Stack : public ::testing::Test
{
protected:
    void SetUp() override
    {
        net_platform platform = {Transmit, Milliseconds, this};

        net_init(&stack, &platform);
        slot = net_interface_add(&stack, 7, kOurMac, 1500);
        ASSERT_EQ(0, slot);
    }

    static bool Transmit(void *context, int index, const void *frame, size_t length)
    {
        auto *self = static_cast<Stack *>(context);

        EXPECT_EQ(7, index);
        self->sent.emplace_back(static_cast<const uint8_t *>(frame), static_cast<const uint8_t *>(frame) + length);
        return true;
    }

    static uint64_t Milliseconds(void *context) { return static_cast<Stack *>(context)->clock; }

    static void Handler(net_stack *, void *context, const net_ipv4_packet *p)
    {
        static_cast<Stack *>(context)->received.push_back({
            p->source, p->destination, p->protocol, p->ttl, {p->payload, p->payload + p->length},
                p->broadcast
        });
    }

    void Configure() { net_interface_set_ipv4(&stack, slot, kOurIp, 0xFFFFFF00, kPeerIp), sent.clear(); }

    std::vector<uint8_t> Arp(uint16_t operation, const uint8_t *sender_mac, uint32_t sender, const uint8_t *to_mac,
                             uint32_t target)
    {
        std::vector<uint8_t> f(NET_ETHER_HEADER + NET_ARP_SIZE);

        std::memcpy(f.data(), operation == NET_ARP_REQUEST ? std::vector<uint8_t>(6, 0xFF).data() : to_mac, 6);
        std::memcpy(f.data() + 6, sender_mac, 6);
        net_put16(f.data() + 12, NET_TYPE_ARP);
        uint8_t *a = f.data() + 14;
        net_put16(a, 1);
        net_put16(a + 2, NET_TYPE_IPV4);
        a[4] = 6;
        a[5] = 4;
        net_put16(a + 6, operation);
        std::memcpy(a + 8, sender_mac, 6);
        net_put32(a + 14, sender);
        if(to_mac) std::memcpy(a + 18, to_mac, 6);
        net_put32(a + 24, target);
        return f;
    }

    std::vector<uint8_t> Ipv4(uint32_t source, uint32_t destination, uint8_t protocol, std::vector<uint8_t> payload,
                              uint16_t fragment = 0)
    {
        std::vector<uint8_t> f(NET_ETHER_HEADER + NET_IPV4_HEADER + payload.size());

        std::memcpy(f.data(), kOurMac, 6);
        std::memcpy(f.data() + 6, kPeerMac, 6);
        net_put16(f.data() + 12, NET_TYPE_IPV4);
        uint8_t *h = f.data() + 14;
        h[0]       = 0x45;
        net_put16(h + 2, (uint16_t)(NET_IPV4_HEADER + payload.size()));
        net_put16(h + 6, fragment);
        h[8] = 64;
        h[9] = protocol;
        net_put32(h + 12, source);
        net_put32(h + 16, destination);
        net_put16(h + 10, net_checksum(h, NET_IPV4_HEADER));
        std::memcpy(h + NET_IPV4_HEADER, payload.data(), payload.size());
        return f;
    }

    void Input(const std::vector<uint8_t> &f) { net_input(&stack, 7, f.data(), f.size()); }

    net_stack                         stack;
    int                               slot  = -1;
    uint64_t                          clock = 1000;
    std::vector<std::vector<uint8_t>> sent;
    std::vector<Received>             received;
    std::vector<net_icmp_event>       events;
    std::vector<std::vector<uint8_t>> event_data;

    static void Icmp(void *context, const net_icmp_event *e)
    {
        auto *self = static_cast<Stack *>(context);

        self->events.push_back(*e);
        self->event_data.emplace_back(e->data, e->data + e->length);
    }

    /** Learns the peer's address, so that what is sent to it goes at once. */
    void KnowPeer()
    {
        Input(Arp(NET_ARP_REQUEST, kPeerMac, kPeerIp, nullptr, kOurIp));
        sent.clear();
    }

    static std::vector<uint8_t> Icmp(uint8_t type, uint8_t code, uint16_t id, uint16_t sequence,
                                     std::vector<uint8_t> data)
    {
        std::vector<uint8_t> m(NET_ICMP_HEADER + data.size());

        m[0] = type;
        m[1] = code;
        net_put16(m.data() + 4, id);
        net_put16(m.data() + 6, sequence);
        std::memcpy(m.data() + 8, data.data(), data.size());
        net_put16(m.data() + 2, net_checksum(m.data(), m.size()));
        return m;
    }
};
}  // namespace

TEST(NetChecksum, MatchesRfc1071)
{
    // RFC 1071's example: the sum of 0001 F203 F4F5 F6F7 is DDF2, so the checksum is 220D.
    const uint8_t data[] = {0x00, 0x01, 0xF2, 0x03, 0xF4, 0xF5, 0xF6, 0xF7};

    EXPECT_EQ(0x220D, net_checksum(data, sizeof(data)));

    const uint8_t odd[] = {0x01, 0x02, 0x03};  // 0102 + 0300 = 0402.

    EXPECT_EQ((uint16_t)~0x0402, net_checksum(odd, sizeof(odd)));
}

TEST(NetChecksum, AddsInPieces)
{
    std::vector<uint8_t> data(1000);

    for(size_t i = 0; i < data.size(); i++) data[i] = (uint8_t)(i * 7);

    uint32_t sum = net_checksum_add(0, data.data(), 400);

    sum = net_checksum_add(sum, data.data() + 400, 600);
    EXPECT_EQ(net_checksum(data.data(), data.size()), net_checksum_finish(sum));
}

TEST(NetClass, Netmasks)
{
    EXPECT_EQ(0xFF000000u, net_class_netmask(0x0A000001));
    EXPECT_EQ(0xFFFF0000u, net_class_netmask(0xAC100001));
    EXPECT_EQ(0xFFFFFF00u, net_class_netmask(0xC0A80001));
}

TEST_F(Stack, AnswersArpRequestsForItsAddress)
{
    Configure();
    Input(Arp(NET_ARP_REQUEST, kPeerMac, kPeerIp, nullptr, kOurIp));

    ASSERT_EQ(1u, sent.size());
    const auto &r = sent[0];
    ASSERT_EQ(60u, r.size());  // Padded to the minimum.
    EXPECT_EQ(0, std::memcmp(r.data(), kPeerMac, 6));
    EXPECT_EQ(NET_TYPE_ARP, net_get16(r.data() + 12));
    EXPECT_EQ(NET_ARP_REPLY, net_get16(r.data() + 20));
    EXPECT_EQ(0, std::memcmp(r.data() + 22, kOurMac, 6));
    EXPECT_EQ(kOurIp, net_get32(r.data() + 28));
    EXPECT_EQ(kPeerIp, net_get32(r.data() + 38));

    // Requests for other hosts are not answered.
    Input(Arp(NET_ARP_REQUEST, kPeerMac, kPeerIp, nullptr, 0x0A000209));
    EXPECT_EQ(1u, sent.size());
}

TEST_F(Stack, AnnouncesItsAddress)
{
    net_interface_set_ipv4(&stack, slot, kOurIp, 0, 0);
    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ(NET_ARP_REQUEST, net_get16(sent[0].data() + 20));
    EXPECT_EQ(kOurIp, net_get32(sent[0].data() + 38));
    EXPECT_EQ(0xFF000000u, stack.interfaces[slot].netmask);  // Class A's.
}

TEST_F(Stack, ResolvesThenSendsWhatWaited)
{
    Configure();
    const uint8_t payload[] = {1, 2, 3, 4};

    EXPECT_EQ(NET_QUEUED, net_ipv4_send(&stack, -1, 0, kPeerIp, NET_PROTOCOL_UDP, 0, payload, sizeof(payload)));
    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ(NET_TYPE_ARP, net_get16(sent[0].data() + 12));
    EXPECT_EQ(kPeerIp, net_get32(sent[0].data() + 38));

    Input(Arp(NET_ARP_REPLY, kPeerMac, kPeerIp, kOurMac, kOurIp));
    ASSERT_EQ(2u, sent.size());

    const auto &p = sent[1];
    EXPECT_EQ(0, std::memcmp(p.data(), kPeerMac, 6));
    EXPECT_EQ(0, std::memcmp(p.data() + 6, kOurMac, 6));
    EXPECT_EQ(NET_TYPE_IPV4, net_get16(p.data() + 12));

    const uint8_t *h = p.data() + 14;
    EXPECT_EQ(0x45, h[0]);
    EXPECT_EQ(24, net_get16(h + 2));
    EXPECT_EQ(0x4000, net_get16(h + 6));
    EXPECT_EQ(64, h[8]);
    EXPECT_EQ(NET_PROTOCOL_UDP, h[9]);
    EXPECT_EQ(0, net_checksum(h, NET_IPV4_HEADER));
    EXPECT_EQ(kOurIp, net_get32(h + 12));
    EXPECT_EQ(kPeerIp, net_get32(h + 16));
    EXPECT_EQ(0, std::memcmp(h + 20, payload, 4));

    // Now known: the next goes at once.
    EXPECT_EQ(NET_OK, net_ipv4_send(&stack, -1, 0, kPeerIp, NET_PROTOCOL_UDP, 0, payload, sizeof(payload)));
    EXPECT_EQ(3u, sent.size());
}

TEST_F(Stack, SendsOffLinkThroughTheRouter)
{
    Configure();
    const uint8_t payload[] = {9};

    EXPECT_EQ(NET_QUEUED, net_ipv4_send(&stack, -1, 0, kFarIp, NET_PROTOCOL_UDP, 0, payload, 1));
    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ(kPeerIp, net_get32(sent[0].data() + 38));  // ARP for the router,

    Input(Arp(NET_ARP_REPLY, kPeerMac, kPeerIp, kOurMac, kOurIp));
    ASSERT_EQ(2u, sent.size());
    EXPECT_EQ(0, std::memcmp(sent[1].data(), kPeerMac, 6));  // to its address,
    EXPECT_EQ(kFarIp, net_get32(sent[1].data() + 14 + 16));  // for the far host.
}

TEST_F(Stack, RetriesArpThenGivesUp)
{
    Configure();
    const uint8_t payload[] = {9};

    net_ipv4_send(&stack, -1, 0, 0x0A000209, NET_PROTOCOL_UDP, 0, payload, 1);
    EXPECT_EQ(1u, sent.size());
    clock += 500;
    net_tick(&stack);
    EXPECT_EQ(1u, sent.size());

    for(int i = 0; i < NET_ARP_TRIES; i++)
    {
        clock += NET_ARP_RETRY_MS;
        net_tick(&stack);
    }

    EXPECT_EQ((size_t)NET_ARP_TRIES, sent.size());

    for(const auto &entry : stack.arp) EXPECT_EQ(ARP_FREE, entry.state);
}

TEST_F(Stack, ForgetsOldEntries)
{
    Configure();
    Input(Arp(NET_ARP_REQUEST, kPeerMac, kPeerIp, nullptr, kOurIp));
    sent.clear();
    clock += NET_ARP_LIFE_MS;
    net_tick(&stack);

    const uint8_t payload[] = {9};

    EXPECT_EQ(NET_QUEUED, net_ipv4_send(&stack, -1, 0, kPeerIp, NET_PROTOCOL_UDP, 0, payload, 1));
}

TEST_F(Stack, RefusesWhatItCannotSend)
{
    const uint8_t payload[] = {9};

    EXPECT_EQ(NET_NO_ROUTE, net_ipv4_send(&stack, -1, 0, kPeerIp, NET_PROTOCOL_UDP, 0, payload, 1));
    Configure();

    // More than an IPv4 datagram holds, with its header.
    std::vector<uint8_t> big(NET_IPV4_MAX - NET_IPV4_HEADER + 1);

    EXPECT_EQ(NET_TOO_BIG, net_ipv4_send(&stack, -1, 0, kPeerIp, NET_PROTOCOL_UDP, 0, big.data(), big.size()));
}

TEST_F(Stack, BroadcastsWithoutAnAddress)
{
    const uint8_t payload[] = {1, 2};

    EXPECT_EQ(NET_OK, net_ipv4_send(&stack, -1, 0, NET_IPV4_BROADCAST, NET_PROTOCOL_UDP, 0, payload, 2));
    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ(std::vector<uint8_t>(6, 0xFF), std::vector<uint8_t>(sent[0].begin(), sent[0].begin() + 6));
    EXPECT_EQ(0u, net_get32(sent[0].data() + 14 + 12));
}

TEST_F(Stack, HandsPacketsToTheirProtocol)
{
    Configure();
    ASSERT_TRUE(net_set_protocol(&stack, NET_PROTOCOL_UDP, Handler, this));

    auto f = Ipv4(kPeerIp, kOurIp, NET_PROTOCOL_UDP, {5, 6, 7});

    f.resize(f.size() + 20);  // Ethernet padding is ignored.
    Input(f);
    ASSERT_EQ(1u, received.size());
    EXPECT_EQ(kPeerIp, received[0].source);
    EXPECT_EQ(64, received[0].ttl);
    EXPECT_EQ((std::vector<uint8_t>{5, 6, 7}), received[0].payload);
    EXPECT_FALSE(received[0].broadcast);

    Input(Ipv4(kPeerIp, 0x0A0002FF, NET_PROTOCOL_UDP, {1}));  // The network's broadcast.
    ASSERT_EQ(2u, received.size());
    EXPECT_TRUE(received[1].broadcast);

    Input(Ipv4(kPeerIp, kOurIp, NET_PROTOCOL_TCP, {1}));  // No handler.
    EXPECT_EQ(2u, received.size());
}

TEST_F(Stack, DropsBadPackets)
{
    Configure();
    net_set_protocol(&stack, NET_PROTOCOL_UDP, Handler, this);

    auto bad = Ipv4(kPeerIp, kOurIp, NET_PROTOCOL_UDP, {1});

    bad[14 + 10] ^= 1;  // The checksum.
    Input(bad);
    Input(Ipv4(kPeerIp, 0x0A000209, NET_PROTOCOL_UDP, {1}));      // Another host's.
    Input(Ipv4(kPeerIp, kOurIp, NET_PROTOCOL_UDP, {1}, 0x2000));  // A first fragment,
    Input(Ipv4(kPeerIp, kOurIp, NET_PROTOCOL_UDP, {1}, 0x0010));  // a later one.

    EXPECT_TRUE(received.empty());
    EXPECT_EQ(1u, stack.interfaces[slot].counters.ipv4_bad);
    EXPECT_EQ(1u, stack.interfaces[slot].counters.ipv4_not_ours);
    EXPECT_EQ(2u, stack.interfaces[slot].counters.ipv4_fragments);

    // Frames for another card's address are not looked at.
    auto other = Ipv4(kPeerIp, kOurIp, NET_PROTOCOL_UDP, {1});

    other[5] ^= 1;
    Input(other);
    EXPECT_TRUE(received.empty());
}

TEST_F(Stack, TakesAnythingBeforeItHasAnAddress)
{
    net_set_protocol(&stack, NET_PROTOCOL_UDP, Handler, this);
    Input(Ipv4(kPeerIp, kOurIp, NET_PROTOCOL_UDP, {1}));
    EXPECT_EQ(1u, received.size());
}

TEST_F(Stack, AnswersEchoRequests)
{
    Configure();
    net_icmp_init(&stack, nullptr, nullptr);
    KnowPeer();
    Input(Ipv4(kPeerIp, kOurIp, NET_PROTOCOL_ICMP, Icmp(NET_ICMP_ECHO_REQUEST, 0, 0x1234, 7, {'a', 'b', 'c'})));

    ASSERT_EQ(1u, sent.size());

    const uint8_t *h = sent[0].data() + 14;
    const uint8_t *m = h + NET_IPV4_HEADER;

    EXPECT_EQ(NET_PROTOCOL_ICMP, h[9]);
    EXPECT_EQ(kPeerIp, net_get32(h + 16));
    EXPECT_EQ(NET_ICMP_ECHO_REPLY, m[0]);
    EXPECT_EQ(0x1234, net_get16(m + 4));
    EXPECT_EQ(7, net_get16(m + 6));
    EXPECT_EQ(0, std::memcmp(m + 8, "abc", 3));
    EXPECT_EQ(0, net_checksum(m, NET_ICMP_HEADER + 3));

    // Not to broadcasts, nor with a bad checksum.
    Input(Ipv4(kPeerIp, 0x0A0002FF, NET_PROTOCOL_ICMP, Icmp(NET_ICMP_ECHO_REQUEST, 0, 1, 1, {})));
    auto bad = Icmp(NET_ICMP_ECHO_REQUEST, 0, 1, 1, {1});

    bad[8] ^= 1;
    Input(Ipv4(kPeerIp, kOurIp, NET_PROTOCOL_ICMP, bad));
    EXPECT_EQ(1u, sent.size());
}

TEST_F(Stack, SendsEchoRequestsAndHandsOverReplies)
{
    Configure();
    net_icmp_init(&stack, Icmp, this);
    KnowPeer();

    const uint8_t data[] = {1, 2, 3, 4, 5};

    EXPECT_EQ(NET_OK, net_icmp_echo(&stack, kPeerIp, 0x99, 3, 10, data, sizeof(data)));
    ASSERT_EQ(1u, sent.size());

    const uint8_t *h = sent[0].data() + 14;
    const uint8_t *m = h + NET_IPV4_HEADER;

    EXPECT_EQ(10, h[8]);
    EXPECT_EQ(NET_ICMP_ECHO_REQUEST, m[0]);
    EXPECT_EQ(0, net_checksum(m, NET_ICMP_HEADER + sizeof(data)));

    Input(Ipv4(kPeerIp, kOurIp, NET_PROTOCOL_ICMP, Icmp(NET_ICMP_ECHO_REPLY, 0, 0x99, 3, {1, 2, 3, 4, 5})));
    ASSERT_EQ(1u, events.size());
    EXPECT_EQ(NET_ICMP_ECHO_REPLY, events[0].type);
    EXPECT_EQ(kPeerIp, events[0].from);
    EXPECT_EQ(0x99, events[0].id);
    EXPECT_EQ(3, events[0].sequence);
    EXPECT_EQ(64, events[0].ttl);
    EXPECT_EQ((std::vector<uint8_t>{1, 2, 3, 4, 5}), event_data[0]);
}

TEST_F(Stack, ReportsErrorsAboutEchoRequests)
{
    Configure();
    net_icmp_init(&stack, Icmp, this);

    // A router's time exceeded, quoting our echo request to the far host.
    auto request = Ipv4(kOurIp, kFarIp, NET_PROTOCOL_ICMP, Icmp(NET_ICMP_ECHO_REQUEST, 0, 0x42, 9, {1, 2}));
    std::vector<uint8_t> quoted(request.begin() + 14, request.begin() + 14 + NET_IPV4_HEADER + 8);
    std::vector<uint8_t> error(NET_ICMP_HEADER + quoted.size());

    error[0] = NET_ICMP_TIME_EXCEEDED;
    std::memcpy(error.data() + 8, quoted.data(), quoted.size());
    net_put16(error.data() + 2, net_checksum(error.data(), error.size()));
    Input(Ipv4(kPeerIp, kOurIp, NET_PROTOCOL_ICMP, error));

    ASSERT_EQ(1u, events.size());
    EXPECT_EQ(NET_ICMP_TIME_EXCEEDED, events[0].type);
    EXPECT_EQ(kPeerIp, events[0].from);
    EXPECT_EQ(0x42, events[0].id);
    EXPECT_EQ(9, events[0].sequence);
}

namespace
{
/** A UDP datagram with its checksum, from the peer to us. */
std::vector<uint8_t> Udp(uint32_t source, uint32_t destination, uint16_t from, uint16_t to, std::vector<uint8_t> data,
                         bool checksum = true)
{
    std::vector<uint8_t> d(NET_UDP_HEADER + data.size());

    net_put16(d.data(), from);
    net_put16(d.data() + 2, to);
    net_put16(d.data() + 4, (uint16_t)d.size());
    std::memcpy(d.data() + 8, data.data(), data.size());

    if(checksum)
    {
        uint8_t pseudo[12];

        net_put32(pseudo, source);
        net_put32(pseudo + 4, destination);
        pseudo[8] = 0;
        pseudo[9] = NET_PROTOCOL_UDP;
        net_put16(pseudo + 10, (uint16_t)d.size());
        net_put16(d.data() + 6,
                  net_checksum_finish(net_checksum_add(net_checksum_add(0, pseudo, 12), d.data(), d.size())));
    }

    return d;
}

struct Datagram
{
    uint32_t             source;
    uint16_t             from, to;
    std::vector<uint8_t> data;
};

void Collect(net_stack *, void *context, const net_udp_datagram *d)
{
    static_cast<std::vector<Datagram> *>(context)->push_back({
        d->source, d->source_port, d->destination_port, {d->data, d->data + d->length}
    });
}
}  // namespace

TEST_F(Stack, SendsUdpWithItsChecksum)
{
    Configure();
    net_udp_init(&stack);
    KnowPeer();

    const uint8_t data[] = {'h', 'i'};

    EXPECT_EQ(NET_OK, net_udp_send(&stack, -1, 0, 1234, kPeerIp, 53, data, sizeof(data)));
    ASSERT_EQ(1u, sent.size());

    const uint8_t *h = sent[0].data() + 14;
    const uint8_t *u = h + NET_IPV4_HEADER;

    EXPECT_EQ(NET_PROTOCOL_UDP, h[9]);
    EXPECT_EQ(1234, net_get16(u));
    EXPECT_EQ(53, net_get16(u + 2));
    EXPECT_EQ(10, net_get16(u + 4));

    auto expected = Udp(kOurIp, kPeerIp, 1234, 53, {'h', 'i'});

    EXPECT_EQ(net_get16(expected.data() + 6), net_get16(u + 6));
}

TEST_F(Stack, DeliversUdpToItsPort)
{
    Configure();
    net_udp_init(&stack);

    std::vector<Datagram> got;

    ASSERT_EQ(68, net_udp_bind(&stack, 68, Collect, &got));
    EXPECT_EQ(0, net_udp_bind(&stack, 68, Collect, &got));  // Taken.

    Input(Ipv4(kPeerIp, kOurIp, NET_PROTOCOL_UDP, Udp(kPeerIp, kOurIp, 67, 68, {1, 2, 3})));
    Input(Ipv4(kPeerIp, kOurIp, NET_PROTOCOL_UDP, Udp(kPeerIp, kOurIp, 67, 68, {4}, false)));  // No checksum.
    Input(Ipv4(kPeerIp, kOurIp, NET_PROTOCOL_UDP, Udp(kPeerIp, kOurIp, 67, 69, {5})));         // Nobody's port.

    auto bad = Udp(kPeerIp, kOurIp, 67, 68, {6});

    bad[8] ^= 1;
    Input(Ipv4(kPeerIp, kOurIp, NET_PROTOCOL_UDP, bad));

    ASSERT_EQ(2u, got.size());
    EXPECT_EQ(kPeerIp, got[0].source);
    EXPECT_EQ(67, got[0].from);
    EXPECT_EQ((std::vector<uint8_t>{1, 2, 3}), got[0].data);
    EXPECT_EQ((std::vector<uint8_t>{4}), got[1].data);
    EXPECT_EQ(1u, stack.udp_no_port);

    net_udp_unbind(&stack, 68);
    Input(Ipv4(kPeerIp, kOurIp, NET_PROTOCOL_UDP, Udp(kPeerIp, kOurIp, 67, 68, {1})));
    EXPECT_EQ(2u, got.size());
}

namespace
{
struct UdpError
{
    uint8_t  type, code;
    uint32_t from, destination;
    uint16_t source_port, destination_port;
};

void CollectError(net_stack *, void *context, const net_icmp_error *e)
{
    static_cast<std::vector<UdpError> *>(context)->push_back(
        {e->type, e->code, e->from, e->destination, e->source_port, e->destination_port});
}
}  // namespace

TEST_F(Stack, HandsErrorsAboutUdpToThePortThatSent)
{
    Configure();
    net_udp_init(&stack);
    net_icmp_init(&stack, nullptr, nullptr);

    std::vector<Datagram> got;
    std::vector<UdpError> errors;

    // An ICMP error from the peer, about a UDP datagram from source to destination's port 53.
    auto UdpErrorAbout = [&](uint32_t source, uint32_t destination, uint16_t from, uint8_t type, uint8_t code)
    {
        auto datagram = Ipv4(source, destination, NET_PROTOCOL_UDP, Udp(source, destination, from, 53, {1}));
        std::vector<uint8_t> error(NET_ICMP_HEADER + NET_IPV4_HEADER + 8);

        error[0] = type;
        error[1] = code;
        std::memcpy(error.data() + 8, datagram.data() + 14, NET_IPV4_HEADER + 8);
        net_put16(error.data() + 2, net_checksum(error.data(), error.size()));
        return Ipv4(kPeerIp, kOurIp, NET_PROTOCOL_ICMP, error);
    };

    ASSERT_EQ(1234, net_udp_bind(&stack, 1234, Collect, &errors));
    Input(UdpErrorAbout(kOurIp, kFarIp, 1234, NET_ICMP_UNREACHABLE, NET_ICMP_PORT_UNREACHABLE));
    EXPECT_TRUE(errors.empty());  // No error handler yet.

    net_udp_set_error_handler(&stack, 1234, CollectError);
    Input(UdpErrorAbout(kOurIp, kFarIp, 1234, NET_ICMP_UNREACHABLE, NET_ICMP_PORT_UNREACHABLE));
    Input(UdpErrorAbout(kOurIp, kFarIp, 1235, NET_ICMP_UNREACHABLE, NET_ICMP_PORT_UNREACHABLE));   // Not its port.
    Input(UdpErrorAbout(kFarIp, kPeerIp, 1234, NET_ICMP_UNREACHABLE, NET_ICMP_PORT_UNREACHABLE));  // Not ours.

    ASSERT_EQ(1u, errors.size());
    EXPECT_EQ(NET_ICMP_UNREACHABLE, errors[0].type);
    EXPECT_EQ(NET_ICMP_PORT_UNREACHABLE, errors[0].code);
    EXPECT_EQ(kPeerIp, errors[0].from);
    EXPECT_EQ(kFarIp, errors[0].destination);
    EXPECT_EQ(1234, errors[0].source_port);
    EXPECT_EQ(53, errors[0].destination_port);

    // Binding the port again forgets the handler.
    net_udp_unbind(&stack, 1234);
    ASSERT_EQ(1234, net_udp_bind(&stack, 1234, Collect, &got));
    Input(UdpErrorAbout(kOurIp, kFarIp, 1234, NET_ICMP_UNREACHABLE, NET_ICMP_PORT_UNREACHABLE));
    EXPECT_EQ(1u, errors.size());
}

TEST_F(Stack, ChoosesEphemeralPorts)
{
    net_udp_init(&stack);

    std::vector<Datagram> got;
    uint16_t              a = net_udp_bind(&stack, 0, Collect, &got);
    uint16_t              b = net_udp_bind(&stack, 0, Collect, &got);

    EXPECT_GE(a, 49152);
    EXPECT_GE(b, 49152);
    EXPECT_NE(a, b);
}

namespace
{
/** @p payload cut into fragments of @p piece bytes, as frames from @p source to us. */
template <typename F>
std::vector<std::vector<uint8_t>> Pieces(F ipv4, uint32_t source, uint8_t protocol, const std::vector<uint8_t> &payload,
                                         size_t piece)
{
    std::vector<std::vector<uint8_t>> frames;

    for(size_t at = 0; at < payload.size(); at += piece)
    {
        size_t size = std::min(piece, payload.size() - at);

        frames.push_back(ipv4(source, protocol, std::vector<uint8_t>(payload.begin() + at, payload.begin() + at + size),
                              (uint16_t)((at + size < payload.size() ? 0x2000 : 0) | at / 8)));
    }

    return frames;
}

std::vector<uint8_t> Pattern(size_t size, unsigned seed)
{
    std::vector<uint8_t> data(size);

    for(size_t i = 0; i < size; i++) data[i] = (uint8_t)(i * 7 + i / 251 + seed);

    return data;
}
}  // namespace

TEST_F(Stack, PutsFragmentsTogether)
{
    Configure();
    net_udp_init(&stack);

    std::vector<Datagram> got;
    auto ipv4 = [this](uint32_t source, uint8_t protocol, std::vector<uint8_t> payload, uint16_t fragment)
    { return Ipv4(source, kOurIp, protocol, payload, fragment); };

    ASSERT_EQ(68, net_udp_bind(&stack, 68, Collect, &got));

    // 3000 bytes of UDP in three fragments: the last first, the first twice.
    auto data   = Pattern(3000, 1);
    auto pieces = Pieces(ipv4, kPeerIp, NET_PROTOCOL_UDP, Udp(kPeerIp, kOurIp, 67, 68, data), 1480);

    ASSERT_EQ(3u, pieces.size());
    Input(pieces[2]);
    Input(pieces[0]);
    Input(pieces[0]);
    EXPECT_TRUE(got.empty());
    Input(pieces[1]);
    ASSERT_EQ(1u, got.size());
    EXPECT_EQ(data, got[0].data);
    EXPECT_EQ(kPeerIp, got[0].source);
    EXPECT_EQ(4u, stack.interfaces[slot].counters.ipv4_fragments);
    EXPECT_EQ(1u, stack.interfaces[slot].counters.ipv4_reassembled);
    EXPECT_EQ(0u, stack.interfaces[slot].counters.ipv4_fragments_lost);

    // The largest datagram there is: 65507 bytes of data.
    auto most = Pattern(65507, 2);

    for(const auto &f : Pieces(ipv4, kPeerIp, NET_PROTOCOL_UDP, Udp(kPeerIp, kOurIp, 67, 68, most), 1480)) Input(f);

    ASSERT_EQ(2u, got.size());
    EXPECT_EQ(most, got[1].data);

    // A fragment with more to follow that does not end on a block of 8 bytes, and one past what a datagram holds.
    Input(Ipv4(kPeerIp, kOurIp, NET_PROTOCOL_UDP, std::vector<uint8_t>(13), 0x2000));
    Input(Ipv4(kPeerIp, kOurIp, NET_PROTOCOL_UDP, std::vector<uint8_t>(1480), 0x1FFF));
    EXPECT_EQ(2u, stack.interfaces[slot].counters.ipv4_fragments_lost);
    EXPECT_EQ(2u, got.size());
}

TEST_F(Stack, GivesUpFragmentsThatWaitTooLong)
{
    Configure();
    net_udp_init(&stack);

    std::vector<Datagram> got;
    auto ipv4 = [this](uint32_t source, uint8_t protocol, std::vector<uint8_t> payload, uint16_t fragment)
    { return Ipv4(source, kOurIp, protocol, payload, fragment); };

    ASSERT_EQ(68, net_udp_bind(&stack, 68, Collect, &got));

    auto data   = Pattern(2000, 3);
    auto pieces = Pieces(ipv4, kPeerIp, NET_PROTOCOL_UDP, Udp(kPeerIp, kOurIp, 67, 68, data), 1480);

    // The first fragment, and nothing more for 30 seconds: the second then starts another datagram, never whole.
    Input(pieces[0]);
    clock += NET_REASSEMBLY_MS;
    net_tick(&stack);
    EXPECT_EQ(1u, stack.interfaces[slot].counters.ipv4_fragments_lost);
    Input(pieces[1]);
    EXPECT_TRUE(got.empty());

    // Both, in time.
    Input(pieces[0]);
    ASSERT_EQ(1u, got.size());
    EXPECT_EQ(data, got[0].data);

    // Of more datagrams than are kept at a time, the oldest gives way: five senders' first fragments, a millisecond
    // apart, then the first sender's second fragment, and the fifth's.
    got.clear();

    for(uint32_t n = 0; n < NET_REASSEMBLIES + 1; n++)
    {
        uint32_t source = 0x0A000210 + n;

        Input(Pieces(ipv4, source, NET_PROTOCOL_UDP, Udp(source, kOurIp, 67, 68, data), 1480)[0]);
        clock++;
    }

    Input(Pieces(ipv4, 0x0A000210, NET_PROTOCOL_UDP, Udp(0x0A000210, kOurIp, 67, 68, data), 1480)[1]);
    EXPECT_TRUE(got.empty());

    uint32_t last = 0x0A000210 + NET_REASSEMBLIES;

    Input(Pieces(ipv4, last, NET_PROTOCOL_UDP, Udp(last, kOurIp, 67, 68, data), 1480)[1]);
    ASSERT_EQ(1u, got.size());
    EXPECT_EQ(last, got[0].source);
    EXPECT_EQ(data, got[0].data);
}

TEST_F(Stack, SendsWhatIsLargerThanTheMtuInFragments)
{
    Configure();
    net_udp_init(&stack);
    net_icmp_init(&stack, nullptr, nullptr);
    KnowPeer();

    // 4000 bytes of UDP: 4008 with its header, in fragments of 1480, 1480 and 1048 bytes with one identification.
    auto data = Pattern(4000, 4);

    EXPECT_EQ(NET_OK, net_udp_send(&stack, -1, 0, 1234, kPeerIp, 53, data.data(), data.size()));
    ASSERT_EQ(3u, sent.size());

    const size_t         sizes[]  = {1480, 1480, 1048};
    const uint16_t       fields[] = {0x2000, 0x2000 | 185, 370};
    std::vector<uint8_t> whole;

    for(int n = 0; n < 3; n++)
    {
        const uint8_t *h = sent[n].data() + 14;

        EXPECT_EQ(NET_IPV4_HEADER + sizes[n], net_get16(h + 2));
        EXPECT_EQ(net_get16(sent[0].data() + 14 + 4), net_get16(h + 4));
        EXPECT_EQ(fields[n], net_get16(h + 6));
        EXPECT_EQ(0, net_checksum(h, NET_IPV4_HEADER));
        whole.insert(whole.end(), sent[n].begin() + 14 + NET_IPV4_HEADER, sent[n].end());
    }

    // Together they are the datagram, with its checksum over all of it.
    EXPECT_EQ(Udp(kOurIp, kPeerIp, 1234, 53, data), whole);
    EXPECT_EQ(3u, stack.interfaces[slot].counters.ipv4_fragments_out);

    // What fits goes whole, and is not to be fragmented.
    sent.clear();
    EXPECT_EQ(NET_OK, net_udp_send(&stack, -1, 0, 1234, kPeerIp, 53, data.data(), 1472));
    ASSERT_EQ(1u, sent.size());
    EXPECT_EQ(0x4000, net_get16(sent[0].data() + 14 + 6));

    // More than a datagram holds is refused.
    std::vector<uint8_t> most(65508);

    EXPECT_EQ(NET_TOO_BIG, net_udp_send(&stack, -1, 0, 1234, kPeerIp, 53, most.data(), most.size()));

    // An echo request that came in fragments is answered in fragments, with its data.
    auto ipv4 = [this](uint32_t source, uint8_t protocol, std::vector<uint8_t> payload, uint16_t fragment)
    { return Ipv4(source, kOurIp, protocol, payload, fragment); };
    auto echo = Icmp(NET_ICMP_ECHO_REQUEST, 0, 0x1234, 7, Pattern(3000, 5));

    sent.clear();

    for(const auto &f : Pieces(ipv4, kPeerIp, NET_PROTOCOL_ICMP, echo, 1480)) Input(f);

    ASSERT_EQ(3u, sent.size());

    std::vector<uint8_t> reply;

    for(const auto &f : sent) reply.insert(reply.end(), f.begin() + 14 + NET_IPV4_HEADER, f.end());

    ASSERT_EQ(echo.size(), reply.size());
    EXPECT_EQ(NET_ICMP_ECHO_REPLY, reply[0]);
    EXPECT_EQ(0, net_checksum(reply.data(), reply.size()));
    EXPECT_TRUE(std::equal(echo.begin() + 8, echo.end(), reply.begin() + 8));
}

TEST_F(Stack, SendsLargeEchoRequestsInFragmentsAndTakesTheirReplies)
{
    Configure();
    net_icmp_init(&stack, Icmp, this);
    KnowPeer();

    auto ipv4 = [this](uint32_t source, uint8_t protocol, std::vector<uint8_t> payload, uint16_t fragment)
    { return Ipv4(source, kOurIp, protocol, payload, fragment); };

    // 1472 bytes fill a frame of 1500 and go whole; from 1473 bytes on, in fragments of 1480, up to the most there is.
    uint16_t sequence = 1;

    for(size_t size :
        {(size_t)1472, (size_t)1473, (size_t)4000, (size_t)8000, (size_t)65500, (size_t)NET_ICMP_ECHO_MAX})
    {
        auto data = Pattern(size, (unsigned)size);

        sent.clear();
        events.clear();
        event_data.clear();
        EXPECT_EQ(NET_OK, net_icmp_echo(&stack, kPeerIp, 0x99, sequence, 0, data.data(), data.size()));
        ASSERT_EQ((NET_ICMP_HEADER + size + 1479) / 1480, sent.size()) << size;

        std::vector<uint8_t> whole;

        for(const auto &f : sent)
        {
            const uint8_t *h = f.data() + 14;

            // A short last fragment's frame is padded to Ethernet's least: its header tells its length.
            EXPECT_EQ(net_get16(sent[0].data() + 14 + 4), net_get16(h + 4));
            whole.insert(whole.end(), h + NET_IPV4_HEADER, h + net_get16(h + 2));
        }

        EXPECT_EQ(sent.size() == 1 ? 0x4000 : 0x2000, net_get16(sent[0].data() + 14 + 6)) << size;
        ASSERT_EQ(NET_ICMP_HEADER + size, whole.size());
        EXPECT_EQ(NET_ICMP_ECHO_REQUEST, whole[0]);
        EXPECT_EQ(0x99, net_get16(whole.data() + 4));
        EXPECT_EQ(sequence, net_get16(whole.data() + 6));
        EXPECT_EQ(0, net_checksum(whole.data(), whole.size()));
        EXPECT_TRUE(std::equal(data.begin(), data.end(), whole.begin() + NET_ICMP_HEADER));

        // Its reply, in fragments too, is put together and handed over whole.
        for(const auto &f :
            Pieces(ipv4, kPeerIp, NET_PROTOCOL_ICMP, Icmp(NET_ICMP_ECHO_REPLY, 0, 0x99, sequence, data), 1480))
            Input(f);

        ASSERT_EQ(1u, events.size()) << size;
        EXPECT_EQ(NET_ICMP_ECHO_REPLY, events[0].type);
        EXPECT_EQ(sequence, events[0].sequence);
        EXPECT_EQ(data, event_data[0]);
        sequence++;
    }

    // More than a datagram holds is refused, and nothing is sent.
    std::vector<uint8_t> most(NET_ICMP_ECHO_MAX + 1);

    sent.clear();
    EXPECT_EQ(65507, NET_ICMP_ECHO_MAX);
    EXPECT_EQ(NET_TOO_BIG, net_icmp_echo(&stack, kPeerIp, 0x99, sequence, 0, most.data(), most.size()));
    EXPECT_TRUE(sent.empty());
}