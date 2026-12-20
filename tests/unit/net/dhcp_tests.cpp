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
 * @file dhcp_tests.cpp
 * @brief Tests of the network's DHCP client against a scripted server.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <map>
#include <vector>

#include "net/dhcp.h"

namespace
{
const uint8_t  kMac[6]       = {0x52, 0x54, 0x00, 0x12, 0x34, 0x56};
const uint8_t  kServerMac[6] = {0x52, 0x55, 0x0A, 0x00, 0x02, 0x02};
const uint32_t kServer       = 0x0A000202;
const uint32_t kOffered      = 0x0A00020F;

/** A DHCP message the client sent. */
struct Message
{
    uint32_t                                to;
    uint32_t                                xid, ciaddr;
    uint16_t                                flags;
    std::map<uint8_t, std::vector<uint8_t>> options;
    uint64_t                                when = 0;

    uint8_t Type() const { return options.at(53)[0]; }
};

class Dhcp : public ::testing::Test
{
protected:
    void SetUp() override
    {
        net_platform platform = {Transmit, Milliseconds, this};

        net_init(&stack, &platform);
        net_udp_init(&stack);
        slot = net_interface_add(&stack, 1, kMac, 1500);
    }

    static bool Transmit(void *context, int, const void *frame, size_t length)
    {
        auto          *self = static_cast<Dhcp *>(context);
        const uint8_t *f    = static_cast<const uint8_t *>(frame);

        // Only DHCP is looked at.
        if(net_get16(f + 12) != NET_TYPE_IPV4) return true;

        const uint8_t *ip = f + 14;
        const uint8_t *u  = ip + 20;
        const uint8_t *m  = u + 8;

        if(ip[9] != NET_PROTOCOL_UDP || net_get16(u + 2) != 67) return true;

        Message msg = {net_get32(ip + 16), net_get32(m + 4), net_get32(m + 12), net_get16(m + 10), {}};

        EXPECT_EQ(0x63825363u, net_get32(m + 236));
        EXPECT_EQ(0, std::memcmp(m + 28, kMac, 6));

        for(size_t at = 240; at < length - 14 - 28 && m[at] != 255;)
        {
            if(m[at] == 0)
            {
                at++;
                continue;
            }

            msg.options[m[at]] = std::vector<uint8_t>(m + at + 2, m + at + 2 + m[at + 1]);
            at += 2 + m[at + 1];
        }

        (void)length;
        msg.when = self->clock;
        self->messages.push_back(msg);
        return true;
    }

    static uint64_t Milliseconds(void *context) { return static_cast<Dhcp *>(context)->clock; }

    static void Changed(void *context, const net_dhcp *d)
    { static_cast<Dhcp *>(context)->changes.push_back(d->address); }

    /** The server's reply of @p type to transaction @p xid. */
    void Reply(uint8_t type, uint32_t xid, uint32_t yiaddr, std::vector<uint8_t> extra = {})
    {
        std::vector<uint8_t> m(240);

        m[0] = 2;
        m[1] = 1;
        m[2] = 6;
        net_put32(m.data() + 4, xid);
        net_put32(m.data() + 16, yiaddr);
        std::memcpy(m.data() + 28, kMac, 6);
        net_put32(m.data() + 236, 0x63825363);

        std::vector<uint8_t> options = {53, 1, type, 54, 4, 10, 0, 2, 2};

        options.insert(options.end(), extra.begin(), extra.end());
        options.push_back(255);
        m.insert(m.end(), options.begin(), options.end());

        std::vector<uint8_t> f(14 + 20 + 8 + m.size());

        std::memset(f.data(), 0xFF, 6);
        std::memcpy(f.data() + 6, kServerMac, 6);
        net_put16(f.data() + 12, NET_TYPE_IPV4);

        uint8_t *ip = f.data() + 14;

        ip[0] = 0x45;
        net_put16(ip + 2, (uint16_t)(20 + 8 + m.size()));
        ip[8] = 64;
        ip[9] = NET_PROTOCOL_UDP;
        net_put32(ip + 12, kServer);
        net_put32(ip + 16, NET_IPV4_BROADCAST);
        net_put16(ip + 10, net_checksum(ip, 20));

        uint8_t *u = ip + 20;

        net_put16(u, 67);
        net_put16(u + 2, 68);
        net_put16(u + 4, (uint16_t)(8 + m.size()));
        std::memcpy(u + 8, m.data(), m.size());
        net_input(&stack, 1, f.data(), f.size());
    }

    /** Lease options: a mask of /24, the router, two DNS servers, the domain, a lease of @p lease seconds. */
    static std::vector<uint8_t> Lease(uint32_t lease)
    {
        return {1,
                4,
                255,
                255,
                255,
                0,
                3,
                4,
                10,
                0,
                2,
                2,
                6,
                8,
                10,
                0,
                2,
                3,
                8,
                8,
                8,
                8,
                15,
                7,
                'e',
                'x',
                'a',
                'm',
                'p',
                'l',
                'e',
                42,
                8,
                10,
                0,
                2,
                4,
                192,
                168,
                1,
                123,
                51,
                4,
                (uint8_t)(lease >> 24),
                (uint8_t)(lease >> 16),
                (uint8_t)(lease >> 8),
                (uint8_t)lease};
    }

    /** An ARP request from the server, so that unicasts to it go out at once. */
    void KnowServer()
    {
        std::vector<uint8_t> f(14 + 28);

        std::memset(f.data(), 0xFF, 6);
        std::memcpy(f.data() + 6, kServerMac, 6);
        net_put16(f.data() + 12, NET_TYPE_ARP);

        uint8_t *a = f.data() + 14;

        net_put16(a, 1);
        net_put16(a + 2, NET_TYPE_IPV4);
        a[4] = 6;
        a[5] = 4;
        net_put16(a + 6, NET_ARP_REQUEST);
        std::memcpy(a + 8, kServerMac, 6);
        net_put32(a + 14, kServer);
        net_put32(a + 24, kOffered);
        net_input(&stack, 1, f.data(), f.size());
    }

    void Advance(uint64_t ms)
    {
        for(uint64_t t = 0; t < ms; t += 100)
        {
            clock += 100;
            net_tick(&stack);
            net_dhcp_tick(&stack, &dhcp);
        }
    }

    void Bind(uint32_t lease = 3600)
    {
        net_dhcp_start(&stack, &dhcp, slot, "DOS64", Changed, this);
        Reply(2, messages.back().xid, kOffered);
        Reply(5, messages.back().xid, kOffered, Lease(lease));
        KnowServer();
        messages.clear();
    }

    net_stack             stack;
    net_dhcp              dhcp;
    int                   slot  = -1;
    uint64_t              clock = 5000;
    std::vector<Message>  messages;
    std::vector<uint32_t> changes;
    bool                  arp_asked = false;
};
}  // namespace

TEST_F(Dhcp, DiscoversThenRequestsTheOffer)
{
    net_dhcp_start(&stack, &dhcp, slot, "DOS64", Changed, this);

    ASSERT_EQ(1u, messages.size());
    EXPECT_EQ(1, messages[0].Type());
    EXPECT_EQ(NET_IPV4_BROADCAST, messages[0].to);
    EXPECT_EQ(0x8000, messages[0].flags);
    EXPECT_EQ((std::vector<uint8_t>{'D', 'O', 'S', '6', '4'}), messages[0].options.at(12));
    EXPECT_EQ((std::vector<uint8_t>{1, 0x52, 0x54, 0, 0x12, 0x34, 0x56}), messages[0].options.at(61));
    EXPECT_TRUE(messages[0].options.count(55));

    Reply(2, messages[0].xid ^ 1, kOffered);  // Another transaction's.
    EXPECT_EQ(1u, messages.size());

    Reply(2, messages[0].xid, kOffered);
    ASSERT_EQ(2u, messages.size());
    EXPECT_EQ(3, messages[1].Type());
    EXPECT_EQ((std::vector<uint8_t>{10, 0, 2, 15}), messages[1].options.at(50));
    EXPECT_EQ((std::vector<uint8_t>{10, 0, 2, 2}), messages[1].options.at(54));
    EXPECT_EQ(DHCP_REQUESTING, dhcp.state);

    Reply(5, messages[1].xid, kOffered, Lease(3600));
    EXPECT_EQ(DHCP_BOUND, dhcp.state);
    EXPECT_EQ(kOffered, stack.interfaces[slot].address);
    EXPECT_EQ(0xFFFFFF00u, stack.interfaces[slot].netmask);
    EXPECT_EQ(kServer, stack.interfaces[slot].router);
    EXPECT_EQ(2, dhcp.dns_count);
    EXPECT_EQ(0x08080808u, dhcp.dns[1]);
    EXPECT_STREQ("example", dhcp.domain);
    EXPECT_EQ(2, dhcp.ntp_count) << "option 42's time servers";
    EXPECT_EQ(0x0A000204u, dhcp.ntp[0]);
    EXPECT_EQ(0xC0A8017Bu, dhcp.ntp[1]);
    EXPECT_EQ(0u, dhcp.ntp[2]);
    EXPECT_NE(std::string::npos,
              std::string(messages[1].options.at(55).begin(), messages[1].options.at(55).end()).find('\x2A'))
        << "the request asks for them";
    EXPECT_EQ(1800u, dhcp.t1);
    EXPECT_EQ(3150u, dhcp.t2);
    EXPECT_EQ((std::vector<uint32_t>{kOffered}), changes);
}

TEST_F(Dhcp, SendsAgainWithBackoff)
{
    net_dhcp_start(&stack, &dhcp, slot, nullptr, Changed, this);
    EXPECT_FALSE(messages[0].options.count(12));
    Advance(3900);
    EXPECT_EQ(1u, messages.size());
    Advance(200);
    EXPECT_EQ(2u, messages.size());  // After 4 s,
    EXPECT_EQ(9000u, messages[1].when);
    Advance(7800);
    EXPECT_EQ(2u, messages.size());
    Advance(200);
    ASSERT_EQ(3u, messages.size());  // then 8 s.
    EXPECT_EQ(17000u, messages[2].when);
}

TEST_F(Dhcp, RenewsAtT1WithTheServerThenRebindsAtT2)
{
    Bind(1000);
    Advance(499000);
    EXPECT_TRUE(messages.empty());
    Advance(1100);
    ASSERT_EQ(1u, messages.size());
    EXPECT_EQ(DHCP_RENEWING, dhcp.state);
    EXPECT_EQ(3, messages[0].Type());
    EXPECT_EQ(kServer, messages[0].to);
    EXPECT_EQ(kOffered, messages[0].ciaddr);
    EXPECT_FALSE(messages[0].options.count(50));

    Advance(376000);  // Past T2, 875 s.
    EXPECT_EQ(DHCP_REBINDING, dhcp.state);
    EXPECT_EQ(NET_IPV4_BROADCAST, messages.back().to);

    Reply(5, messages.back().xid, kOffered, Lease(1000));
    EXPECT_EQ(DHCP_BOUND, dhcp.state);
    EXPECT_EQ(kOffered, stack.interfaces[slot].address);
}

TEST_F(Dhcp, StartsOverWhenTheLeaseRunsOut)
{
    Bind(100);
    Advance(100100);
    EXPECT_EQ(DHCP_SELECTING, dhcp.state);
    EXPECT_EQ(0u, stack.interfaces[slot].address);
    EXPECT_EQ((std::vector<uint32_t>{kOffered, 0}), changes);
    EXPECT_EQ(1, messages.back().Type());
}

TEST_F(Dhcp, StartsOverOnNak)
{
    net_dhcp_start(&stack, &dhcp, slot, "DOS64", Changed, this);
    Reply(2, messages.back().xid, kOffered);
    Reply(6, messages.back().xid, 0);
    EXPECT_EQ(DHCP_SELECTING, dhcp.state);
    EXPECT_EQ(1, messages.back().Type());
}

TEST_F(Dhcp, ReleasesWhenStopped)
{
    Bind();
    net_dhcp_stop(&stack, &dhcp);
    ASSERT_EQ(1u, messages.size());
    EXPECT_EQ(7, messages[0].Type());
    EXPECT_EQ(kServer, messages[0].to);
    EXPECT_EQ(0u, stack.interfaces[slot].address);
    EXPECT_EQ(DHCP_OFF, dhcp.state);
}