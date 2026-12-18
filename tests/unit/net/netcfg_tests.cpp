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
 * @file netcfg_tests.cpp
 * @brief Tests of lib/net's NET.CFG parser.
 */

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "net/netcfg.h"

namespace
{
struct Error
{
    unsigned    line;
    std::string message;
};

void Collect(void *context, unsigned line, const char *message)
{ static_cast<std::vector<Error> *>(context)->push_back({line, message}); }

std::vector<Error> Parse(const std::string &text, netcfg &config)
{
    std::vector<Error> errors;
    unsigned           count = netcfg_parse(text.data(), text.size(), &config, Collect, &errors);

    EXPECT_EQ(errors.size(), count);
    return errors;
}
}  // namespace

TEST(NetCfg, DefaultIsDhcpOnEveryCard)
{
    netcfg config;

    netcfg_default(&config);
    EXPECT_TRUE(config.has_tcpip);
    EXPECT_TRUE(config.tcpip.dhcp);
    EXPECT_EQ(0, config.link_count);
    EXPECT_EQ(nullptr, netcfg_find_link(&config, "VIRTIO"));
}

TEST(NetCfg, EmptyFileIsTheDefault)
{
    netcfg config;

    EXPECT_TRUE(Parse("", config).empty());
    EXPECT_TRUE(config.tcpip.dhcp);
    EXPECT_TRUE(Parse("; nothing but a comment\r\n\r\n", config).empty());
}

TEST(NetCfg, ReadsAFullConfiguration)
{
    netcfg config;
    auto   errors = Parse("; DOS64's network\r\n"
                            "Link Driver virtio\r\n"
                            "    Frame Ethernet_II\r\n"
                            "    Node Address 52:54:00:12:34:56\r\n"
                            "\tMTU 1400\r\n"
                            "Protocol TCPIP\r\n"
                            "    ip_address 10.0.2.15   ; static\r\n"
                            "    IP_NETMASK = 255.255.255.0\r\n"
                            "    ip_router 10.0.2.2\r\n"
                            "    dns_server 10.0.2.3\r\n"
                            "    DNS_Server 8.8.8.8\r\n"
                            "    domain_name Example.org\r\n"
                            "    host_name DOS64\r\n"
                            "    bind Virtio\r\n",
                            config);

    EXPECT_TRUE(errors.empty());
    ASSERT_EQ(1, config.link_count);
    EXPECT_STREQ("VIRTIO", config.links[0].driver);
    EXPECT_TRUE(config.links[0].node_address_set);
    EXPECT_EQ(0x56, config.links[0].node_address[5]);
    EXPECT_EQ(1400, config.links[0].mtu);
    EXPECT_FALSE(config.tcpip.dhcp);
    EXPECT_EQ(0x0A00020Fu, config.tcpip.address);
    EXPECT_EQ(0xFFFFFF00u, config.tcpip.netmask);
    EXPECT_EQ(0x0A000202u, config.tcpip.router);
    ASSERT_EQ(2, config.tcpip.dns_count);
    EXPECT_EQ(0x0A000203u, config.tcpip.dns[0]);
    EXPECT_EQ(0x08080808u, config.tcpip.dns[1]);
    EXPECT_STREQ("Example.org", config.tcpip.domain);
    EXPECT_STREQ("DOS64", config.tcpip.host_name);
    EXPECT_STREQ("VIRTIO", config.tcpip.bind);
}

TEST(NetCfg, DhcpByName)
{
    netcfg config;

    EXPECT_TRUE(Parse("Protocol TCPIP\n  IP_Address 10.1.2.3\n  IP_Address dhcp\n", config).empty());
    EXPECT_TRUE(config.tcpip.dhcp);
}

TEST(NetCfg, FindsLinksByNameThenAuto)
{
    netcfg config;

    EXPECT_TRUE(Parse("Link Driver AUTO\n  MTU 1000\nLink Driver E1000\n  MTU 1200\n", config).empty());
    ASSERT_NE(nullptr, netcfg_find_link(&config, "e1000"));
    EXPECT_EQ(1200, netcfg_find_link(&config, "e1000")->mtu);
    ASSERT_NE(nullptr, netcfg_find_link(&config, "VIRTIO"));
    EXPECT_EQ(1000, netcfg_find_link(&config, "VIRTIO")->mtu);
}

TEST(NetCfg, ReportsBadLinesAndGoesOn)
{
    netcfg config;
    auto   errors = Parse("  MTU 1500\n"                // 1: outside a section
                            "Link Driver RTL8139\n"
                            "  Frame Ethernet_802.3\n"  // 3
                            "  Node Address 01:00:5E:00:00:01\n"  // 4: a group address
                            "  MTU 100\n"                // 5
                            "  Speed 100\n"              // 6
                            "Protocol IPX\n"             // 7
                            "  Anything goes\n"
                            "Protocol TCPIP\n"
                            "  IP_Address 10.0.2\n"      // 10
                            "  IP_Netmask 255.0.255.0\n"  // 11
                            "  DNS_Server 1.1.1.1\n"
                            "  DNS_Server 1.1.1.2\n"
                            "  DNS_Server 1.1.1.3\n"
                            "  DNS_Server 1.1.1.4\n"     // 15
                            "  Host_Name DOS64\n",
                            config);

    std::vector<unsigned> lines;

    for(const Error &e : errors) lines.push_back(e.line);

    EXPECT_EQ((std::vector<unsigned>{1, 3, 4, 5, 6, 7, 10, 11, 15}), lines);
    EXPECT_FALSE(config.links[0].node_address_set);
    EXPECT_EQ(0, config.links[0].mtu);
    EXPECT_TRUE(config.tcpip.dhcp);
    EXPECT_EQ(3, config.tcpip.dns_count);
    EXPECT_STREQ("DOS64", config.tcpip.host_name);
}

TEST(NetCfg, LimitsLinkDrivers)
{
    netcfg      config;
    std::string text;

    for(int i = 0; i < NETCFG_MAX_LINKS + 1; i++) text += "Link Driver CARD" + std::to_string(i) + "\n  MTU 1500\n";

    auto errors = Parse(text, config);

    ASSERT_EQ(1u, errors.size());
    EXPECT_EQ(NETCFG_MAX_LINKS, config.link_count);
}
