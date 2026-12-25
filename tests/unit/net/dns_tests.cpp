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
 * @file dns_tests.cpp
 * @brief Tests of the network's DNS resolver: its messages, and lookups against scripted servers.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "net/dns.h"

namespace
{
const uint8_t  kMac[6]       = {0x52, 0x54, 0x00, 0x12, 0x34, 0x56};
const uint8_t  kRouterMac[6] = {0x52, 0x55, 0x0A, 0x00, 0x02, 0x02};
const uint32_t kOurIp        = 0x0A00020F;
const uint32_t kRouter       = 0x0A000202;
const uint32_t kDns1         = 0x0A000203;
const uint32_t kDns2         = 0x08080808;

struct Query
{
    uint32_t    server;
    uint16_t    port, id;
    std::string name;
};

/** A response to @p id: the question for @p name, then @p answers already encoded. */
std::vector<uint8_t> Response(uint16_t id, uint8_t rcode, const std::string &name, uint16_t count,
                              const std::vector<uint8_t> &answers)
{
    std::vector<uint8_t> m(12);

    net_put16(m.data(), id);
    net_put16(m.data() + 2, (uint16_t)(0x8180 | rcode));
    net_put16(m.data() + 4, 1);
    net_put16(m.data() + 6, count);

    std::vector<uint8_t> q(512);
    size_t               n = net_dns_query(q.data(), q.size(), id, name.c_str());

    m.insert(m.end(), q.begin() + 12, q.begin() + (long)n);
    m.insert(m.end(), answers.begin(), answers.end());
    return m;
}

/** An answer pointing back at the question's name (offset 12), of @p type. */
std::vector<uint8_t> Answer(uint16_t type, uint32_t ttl, std::vector<uint8_t> data)
{
    std::vector<uint8_t> a = {0xC0,
                              12,
                              (uint8_t)(type >> 8),
                              (uint8_t)type,
                              0,
                              1,
                              (uint8_t)(ttl >> 24),
                              (uint8_t)(ttl >> 16),
                              (uint8_t)(ttl >> 8),
                              (uint8_t)ttl,
                              (uint8_t)(data.size() >> 8),
                              (uint8_t)data.size()};

    a.insert(a.end(), data.begin(), data.end());
    return a;
}

class Dns : public ::testing::Test
{
protected:
    void SetUp() override
    {
        net_platform platform = {Transmit, Milliseconds, this};

        net_init(&stack, &platform);
        net_udp_init(&stack);
        net_icmp_init(&stack, nullptr, nullptr);
        slot = net_interface_add(&stack, 1, kMac, 1500);
        net_interface_set_ipv4(&stack, slot, kOurIp, 0xFFFFFF00, kRouter);
        net_dns_init(&dns);
        Learn(kRouter);
        Learn(kDns1);
        queries.clear();
    }

    static bool Transmit(void *context, int, const void *frame, size_t)
    {
        auto          *self = static_cast<Dns *>(context);
        const uint8_t *f    = static_cast<const uint8_t *>(frame);

        if(net_get16(f + 12) != NET_TYPE_IPV4) return true;

        const uint8_t *ip = f + 14;
        const uint8_t *u  = ip + 20;
        const uint8_t *m  = u + 8;
        std::string    name;

        for(size_t at = 12; m[at]; at += 1 + m[at])
            name += (name.empty() ? "" : ".") + std::string((const char *)m + at + 1, m[at]);

        self->queries.push_back({net_get32(ip + 16), net_get16(u), net_get16(m), name});
        return true;
    }

    static uint64_t Milliseconds(void *context) { return static_cast<Dns *>(context)->clock; }

    /** An ARP request from @p address, so that what is sent to it goes at once. */
    void Learn(uint32_t address)
    {
        std::vector<uint8_t> f(14 + 28);

        std::memset(f.data(), 0xFF, 6);
        std::memcpy(f.data() + 6, kRouterMac, 6);
        net_put16(f.data() + 12, NET_TYPE_ARP);

        uint8_t *a = f.data() + 14;

        net_put16(a, 1);
        net_put16(a + 2, NET_TYPE_IPV4);
        a[4] = 6;
        a[5] = 4;
        net_put16(a + 6, NET_ARP_REQUEST);
        std::memcpy(a + 8, kRouterMac, 6);
        net_put32(a + 14, address);
        net_put32(a + 24, kOurIp);
        net_input(&stack, 1, f.data(), f.size());
    }

    void Deliver(uint32_t from, uint16_t to_port, const std::vector<uint8_t> &message)
    {
        std::vector<uint8_t> f(14 + 20 + 8 + message.size());

        std::memcpy(f.data(), kMac, 6);
        std::memcpy(f.data() + 6, kRouterMac, 6);
        net_put16(f.data() + 12, NET_TYPE_IPV4);

        uint8_t *ip = f.data() + 14;

        ip[0] = 0x45;
        net_put16(ip + 2, (uint16_t)(28 + message.size()));
        ip[8] = 64;
        ip[9] = NET_PROTOCOL_UDP;
        net_put32(ip + 12, from);
        net_put32(ip + 16, kOurIp);
        net_put16(ip + 10, net_checksum(ip, 20));

        uint8_t *u = ip + 20;

        net_put16(u, 53);
        net_put16(u + 2, to_port);
        net_put16(u + 4, (uint16_t)(8 + message.size()));
        std::memcpy(u + 8, message.data(), message.size());
        net_input(&stack, 1, f.data(), f.size());
    }

    /** An ICMP destination unreachable from @p from, about a query to @p server from @p port. */
    void Unreachable(uint32_t from, uint32_t server, uint16_t port, uint8_t code, uint16_t server_port = 53)
    {
        std::vector<uint8_t> f(14 + 20 + 8 + 20 + 8);

        std::memcpy(f.data(), kMac, 6);
        std::memcpy(f.data() + 6, kRouterMac, 6);
        net_put16(f.data() + 12, NET_TYPE_IPV4);

        uint8_t *ip = f.data() + 14;

        ip[0] = 0x45;
        net_put16(ip + 2, 20 + 8 + 20 + 8);
        ip[8] = 64;
        ip[9] = NET_PROTOCOL_ICMP;
        net_put32(ip + 12, from);
        net_put32(ip + 16, kOurIp);
        net_put16(ip + 10, net_checksum(ip, 20));

        uint8_t *m = ip + 20;
        uint8_t *q = m + 8;

        m[0] = NET_ICMP_UNREACHABLE;
        m[1] = code;
        q[0] = 0x45;
        q[8] = 64;
        q[9] = NET_PROTOCOL_UDP;
        net_put16(q + 2, 20 + 8 + 30);
        net_put32(q + 12, kOurIp);
        net_put32(q + 16, server);
        net_put16(q + 20, port);
        net_put16(q + 22, server_port);
        net_put16(q + 24, 8 + 30);
        net_put16(m + 2, net_checksum(m, 8 + 28));
        net_input(&stack, 1, f.data(), f.size());
    }

    void Advance(uint64_t ms)
    {
        for(uint64_t t = 0; t < ms; t += 100)
        {
            clock += 100;
            net_dns_tick(&stack, &dns);
        }
    }

    net_stack          stack;
    net_dns            dns;
    int                slot  = -1;
    uint64_t           clock = 1000;
    std::vector<Query> queries;
    uint32_t           servers[2] = {kDns1, kDns2};
};
}  // namespace

TEST(DnsMessage, EncodesAQuery)
{
    uint8_t m[512];
    size_t  n = net_dns_query(m, sizeof(m), 0xBEEF, "www.example.org.");

    const uint8_t expected[] = {0xBE, 0xEF, 0x01, 0x00, 0,   1,   0,   0, 0,   0,   0,   0, 3, 'w', 'w', 'w', 7,
                                'e',  'x',  'a',  'm',  'p', 'l', 'e', 3, 'o', 'r', 'g', 0, 0, 1,   0,   1};

    ASSERT_EQ(sizeof(expected), n);
    EXPECT_EQ(0, std::memcmp(expected, m, n));

    EXPECT_EQ(0u, net_dns_query(m, sizeof(m), 1, "a..b"));
    EXPECT_EQ(0u, net_dns_query(m, sizeof(m), 1, std::string(64, 'x').c_str()));
    EXPECT_EQ(0u, net_dns_query(m, sizeof(m), 1, ""));
}

TEST(DnsMessage, ReadsAnswersThroughACname)
{
    // www.example.org is a CNAME for example.org's name at offset 12 + 4, then two A records for it.
    std::vector<uint8_t> answers = Answer(5, 300, {0xC0, 16});
    std::vector<uint8_t> a1      = {0xC0, 16, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, 93, 184, 216, 34};
    std::vector<uint8_t> a2      = {0xC0, 16, 0, 1, 0, 1, 0, 0, 1, 0, 0, 4, 93, 184, 216, 35};

    answers.insert(answers.end(), a1.begin(), a1.end());
    answers.insert(answers.end(), a2.begin(), a2.end());

    auto     m = Response(7, 0, "www.example.org", 3, answers);
    uint32_t addresses[8], ttl;
    uint8_t  count;

    EXPECT_EQ(0, net_dns_answers(m.data(), m.size(), 7, addresses, &count, &ttl));
    ASSERT_EQ(2, count);
    EXPECT_EQ(0x5DB8D822u, addresses[0]);
    EXPECT_EQ(0x5DB8D823u, addresses[1]);
    EXPECT_EQ(60u, ttl);

    EXPECT_EQ(-1, net_dns_answers(m.data(), m.size(), 8, addresses, &count, &ttl));      // Another query's.
    EXPECT_EQ(-1, net_dns_answers(m.data(), m.size() - 3, 7, addresses, &count, &ttl));  // Cut short.
}

TEST_F(Dns, AnswersAddressesAtOnce)
{
    EXPECT_EQ(DNS_DONE, net_dns_lookup(&stack, &dns, "192.168.1.2", servers, 2, nullptr));
    EXPECT_EQ(0xC0A80102u, dns.addresses[0]);
    EXPECT_TRUE(queries.empty());
}

TEST_F(Dns, LooksUpThenCaches)
{
    ASSERT_EQ(DNS_PENDING, net_dns_lookup(&stack, &dns, "Host", servers, 2, "example.org"));
    ASSERT_EQ(1u, queries.size());
    EXPECT_EQ(kDns1, queries[0].server);
    EXPECT_EQ("Host.example.org", queries[0].name);

    Deliver(kDns1, queries[0].port, Response(queries[0].id, 0, "Host.example.org", 1, Answer(1, 600, {10, 0, 2, 99})));
    EXPECT_EQ(DNS_DONE, dns.state);
    EXPECT_EQ(0x0A000263u, dns.addresses[0]);

    EXPECT_EQ(DNS_DONE, net_dns_lookup(&stack, &dns, "HOST", servers, 2, "example.org"));
    EXPECT_EQ(1u, queries.size());

    clock += 601000;  // The TTL is over.
    EXPECT_EQ(DNS_PENDING, net_dns_lookup(&stack, &dns, "host", servers, 2, "example.org"));
}

TEST_F(Dns, TriesTheNextServerThenGivesUp)
{
    net_dns_lookup(&stack, &dns, "slow.example", servers, 2, nullptr);
    Advance(NET_DNS_TRY_MS);
    ASSERT_EQ(2u, queries.size());
    EXPECT_EQ(kDns2, queries[1].server);

    // A refusal from a server does not end the lookup.
    Deliver(kDns2, queries[1].port, Response(queries[1].id, 5, "slow.example", 0, {}));
    EXPECT_EQ(DNS_PENDING, dns.state);

    Advance(NET_DNS_TRY_MS * 3);
    EXPECT_EQ(4u, queries.size());
    EXPECT_EQ(DNS_FAILED, dns.state);
}

TEST_F(Dns, ReportsNamesThatDoNotExist)
{
    net_dns_lookup(&stack, &dns, "nothing.example", servers, 2, nullptr);
    Deliver(kDns1, queries[0].port, Response(queries[0].id, 3, "nothing.example", 0, {}));
    EXPECT_EQ(DNS_NOT_FOUND, dns.state);
}

TEST_F(Dns, IgnoresStrangers)
{
    net_dns_lookup(&stack, &dns, "a.example", servers, 2, nullptr);
    Deliver(0x01020304, queries[0].port, Response(queries[0].id, 0, "a.example", 1, Answer(1, 60, {6, 6, 6, 6})));
    Deliver(kDns1, queries[0].port, Response(queries[0].id + 1, 0, "a.example", 1, Answer(1, 60, {6, 6, 6, 6})));
    EXPECT_EQ(DNS_PENDING, dns.state);
}

TEST_F(Dns, FailsWithoutServers)
{ EXPECT_EQ(DNS_FAILED, net_dns_lookup(&stack, &dns, "a.example", servers, 0, nullptr)); }

TEST_F(Dns, AsksTheNextServerAtOnceThenFailsWhenNoneCanBeReached)
{
    net_dns_lookup(&stack, &dns, "far.example", servers, 2, nullptr);
    ASSERT_EQ(1u, queries.size());

    // An error about another port, or another server, changes nothing.
    Unreachable(kDns1, kDns1, queries[0].port, NET_ICMP_PORT_UNREACHABLE, 54);
    Unreachable(kRouter, 0x01020304, queries[0].port, NET_ICMP_HOST_UNREACHABLE);
    EXPECT_EQ(1u, queries.size());

    // The first server has no DNS: the second is asked without waiting.
    Unreachable(kDns1, kDns1, queries[0].port, NET_ICMP_PORT_UNREACHABLE);
    ASSERT_EQ(2u, queries.size());
    EXPECT_EQ(kDns2, queries[1].server);
    EXPECT_EQ(DNS_PENDING, dns.state);

    // The router cannot reach the second: none is left.
    Unreachable(kRouter, kDns2, queries[1].port, NET_ICMP_NET_UNREACHABLE);
    EXPECT_EQ(DNS_FAILED, dns.state);
    EXPECT_EQ(2u, queries.size());
}

TEST_F(Dns, DoesNotAskAgainAServerThatCannotBeReached)
{
    net_dns_lookup(&stack, &dns, "half.example", servers, 2, nullptr);
    Unreachable(kRouter, kDns2, queries[0].port, NET_ICMP_HOST_UNREACHABLE);  // About the next one, before it is asked.
    Advance(NET_DNS_TRY_MS);
    ASSERT_EQ(2u, queries.size());
    EXPECT_EQ(kDns1, queries[1].server);
}