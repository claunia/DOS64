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
 * @brief Tests of the network's NET.CFG parser.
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
    EXPECT_TRUE(config.every_card);
    ASSERT_EQ(1, config.tcpip_count);
    EXPECT_TRUE(config.tcpip[0].dhcp);
    EXPECT_EQ(0, config.link_count);
    EXPECT_EQ(nullptr, netcfg_find_link(&config, "VIRTIO"));
}

TEST(NetCfg, EmptyFileIsTheDefault)
{
    netcfg config;

    EXPECT_TRUE(Parse("", config).empty());
    EXPECT_TRUE(config.every_card);
    EXPECT_TRUE(config.tcpip[0].dhcp);
    EXPECT_TRUE(Parse("; nothing but a comment\r\n\r\n", config).empty());
    EXPECT_TRUE(Parse("# a comment too\r\n   # and this one\r\n", config).empty());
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
    EXPECT_FALSE(config.tcpip[0].dhcp);
    EXPECT_EQ(0x0A00020Fu, config.tcpip[0].address);
    EXPECT_EQ(0xFFFFFF00u, config.tcpip[0].netmask);
    EXPECT_EQ(0x0A000202u, config.tcpip[0].router);
    ASSERT_EQ(2, config.tcpip[0].dns_count);
    EXPECT_EQ(0x0A000203u, config.tcpip[0].dns[0]);
    EXPECT_EQ(0x08080808u, config.tcpip[0].dns[1]);
    EXPECT_STREQ("Example.org", config.tcpip[0].domain);
    EXPECT_STREQ("DOS64", config.tcpip[0].host_name);
    EXPECT_STREQ("VIRTIO", config.tcpip[0].bind);
    EXPECT_EQ(1, config.tcpip[0].bind_number);
    EXPECT_FALSE(config.every_card);
    EXPECT_EQ(1, config.tcpip_count);
}

TEST(NetCfg, DhcpByName)
{
    netcfg config;

    EXPECT_TRUE(Parse("Protocol TCPIP\n  IP_Address 10.1.2.3\n  IP_Address dhcp\n", config).empty());
    EXPECT_TRUE(config.tcpip[0].dhcp);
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
    auto   errors = Parse("  MTU 1500\n"  // 1: outside a section
                          "Link Driver RTL8139\n"
                          "  Frame Ethernet_802.3\n"            // 3
                          "  Node Address 01:00:5E:00:00:01\n"  // 4: a group address
                          "  MTU 100\n"                         // 5
                          "  Speed 100\n"                       // 6
                          "Protocol IPX\n"                      // 7
                          "  Anything goes\n"
                          "Protocol TCPIP\n"
                          "  IP_Address 10.0.2\n"       // 10
                          "  IP_Netmask 255.0.255.0\n"  // 11
                          "  DNS_Server 1.1.1.1\n"
                          "  DNS_Server 1.1.1.2\n"
                          "  DNS_Server 1.1.1.3\n"
                          "  DNS_Server 1.1.1.4\n"  // 15
                          "  Host_Name DOS64\n",
                          config);

    std::vector<unsigned> lines;

    for(const Error &e : errors) lines.push_back(e.line);

    EXPECT_EQ((std::vector<unsigned>{1, 3, 4, 5, 6, 7, 10, 11, 15}), lines);
    EXPECT_FALSE(config.links[0].node_address_set);
    EXPECT_EQ(0, config.links[0].mtu);
    EXPECT_TRUE(config.tcpip[0].dhcp);
    EXPECT_EQ(3, config.tcpip[0].dns_count);
    EXPECT_STREQ("DOS64", config.tcpip[0].host_name);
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

TEST(NetCfg, ReadsSeveralTcpipSections)
{
    netcfg config;
    auto   errors = Parse("Protocol TCPIP\n"
                          "  IP_Address 192.168.1.10\n"
                          "  Bind NE2000 #2\n"
                          "Protocol TCPIP\n"
                          "  Bind ne2000\n"
                          "Protocol TCPIP\n"
                          "  IP_Address 10.0.0.5\n"
                          "  Bind E1000 #0\n"  // 8: no card 0
                          "  Bind E1000 2\n",  // 9: no '#'
                          config);

    ASSERT_EQ(2u, errors.size());
    EXPECT_EQ(8u, errors[0].line);
    EXPECT_EQ(9u, errors[1].line);
    EXPECT_FALSE(config.every_card);
    ASSERT_EQ(3, config.tcpip_count);
    EXPECT_FALSE(config.tcpip[0].dhcp);
    EXPECT_STREQ("NE2000", config.tcpip[0].bind);
    EXPECT_EQ(2, config.tcpip[0].bind_number);
    EXPECT_TRUE(config.tcpip[1].dhcp);
    EXPECT_EQ(1, config.tcpip[1].bind_number);
    EXPECT_STREQ("", config.tcpip[2].bind);
}

TEST(NetCfg, LimitsTcpipSections)
{
    netcfg      config;
    std::string text;

    for(int i = 0; i < NETCFG_MAX_TCPIP + 1; i++) text += "Protocol TCPIP\n  IP_Address DHCP\n";

    auto errors = Parse(text, config);

    ASSERT_EQ(1u, errors.size());
    EXPECT_EQ(NETCFG_MAX_TCPIP, config.tcpip_count);
}

TEST(NetCfg, EveryCardByDefault)
{
    netcfg            config;
    const char *const cards[] = {"VIRTIO", nullptr, "E1000"};

    netcfg_default(&config);
    EXPECT_EQ(&config.tcpip[0], netcfg_find_tcpip(&config, cards, 3, 0));
    EXPECT_EQ(nullptr, netcfg_find_tcpip(&config, cards, 3, 1));
    EXPECT_EQ(&config.tcpip[0], netcfg_find_tcpip(&config, cards, 3, 2));
    EXPECT_EQ(nullptr, netcfg_find_tcpip(&config, cards, 3, 3));
}

TEST(NetCfg, OneSectionConfiguresTheFirstCard)
{
    netcfg            config;
    const char *const cards[] = {"VIRTIO", "E1000"};

    EXPECT_TRUE(Parse("Protocol TCPIP\n  IP_Address 10.0.2.15\n", config).empty());
    EXPECT_EQ(&config.tcpip[0], netcfg_find_tcpip(&config, cards, 2, 0));
    EXPECT_EQ(nullptr, netcfg_find_tcpip(&config, cards, 2, 1));
}

TEST(NetCfg, BindTellsTwoCardsOfADriverApart)
{
    netcfg            config;
    const char *const cards[] = {"NE2000", "VIRTIO", "NE2000"};

    EXPECT_TRUE(Parse("Protocol TCPIP\n  Bind NE2000 #2\nProtocol TCPIP\n  Bind NE2000 #1\n", config).empty());
    EXPECT_EQ(&config.tcpip[1], netcfg_find_tcpip(&config, cards, 3, 0));
    EXPECT_EQ(nullptr, netcfg_find_tcpip(&config, cards, 3, 1));
    EXPECT_EQ(&config.tcpip[0], netcfg_find_tcpip(&config, cards, 3, 2));
}

TEST(NetCfg, UnboundSectionsTakeTheCardsNoBindNames)
{
    netcfg            config;
    const char *const cards[] = {"E1000", "VIRTIO", "RTL8139", "PCNET"};

    // The first section takes the first card BIND leaves, the third the next: VIRTIO is named by the second.
    EXPECT_TRUE(Parse("Protocol TCPIP\n  IP_Address 10.0.0.1\n"
                      "Protocol TCPIP\n  Bind virtio\n"
                      "Protocol TCPIP\n  IP_Address 10.0.1.1\n",
                      config)
                    .empty());
    EXPECT_EQ(&config.tcpip[0], netcfg_find_tcpip(&config, cards, 4, 0));
    EXPECT_EQ(&config.tcpip[1], netcfg_find_tcpip(&config, cards, 4, 1));
    EXPECT_EQ(&config.tcpip[2], netcfg_find_tcpip(&config, cards, 4, 2));
    EXPECT_EQ(nullptr, netcfg_find_tcpip(&config, cards, 4, 3));
}

TEST(NetCfg, BindOfAMissingCardConfiguresNothing)
{
    netcfg            config;
    const char *const cards[] = {"VIRTIO"};

    EXPECT_TRUE(Parse("Protocol TCPIP\n  Bind E1000\n", config).empty());
    EXPECT_EQ(nullptr, netcfg_find_tcpip(&config, cards, 1, 0));
}

TEST(NetCfg, ReadsWiFiSections)
{
    netcfg config;
    auto   errors = Parse("Protocol TCPIP\r\n"
                          "    IP_Address DHCP\r\n"
                          "wi-fi ; the networks to join\r\n"
                          "    Network \"Home; mine\" Passphrase \"a \"\"quoted\"\" one\" ; a comment\r\n"
                          "    network Office\r\n"
                          "Wi-Fi\r\n"
                          "    Bind iwx #2\r\n"
                          "    Network \"Caf\xC3\xA9\"\r\n",
                          config);

    EXPECT_TRUE(errors.empty());
    EXPECT_FALSE(config.every_card);
    ASSERT_EQ(2, config.wifi_section_count);
    EXPECT_STREQ("", config.wifi_sections[0].bind);
    EXPECT_STREQ("IWX", config.wifi_sections[1].bind);
    EXPECT_EQ(2, config.wifi_sections[1].bind_number);
    ASSERT_EQ(3, config.wifi_count);
    EXPECT_EQ(std::string("Home; mine"), std::string(reinterpret_cast<const char *>(config.wifi[0].network.ssid),
                                                     config.wifi[0].network.ssid_length));
    EXPECT_STREQ("a \"quoted\" one", config.wifi[0].network.passphrase);
    EXPECT_EQ(0, config.wifi[0].section);
    EXPECT_EQ(0, config.wifi[1].network.passphrase_length);
    EXPECT_EQ(1, config.wifi[2].section);
    EXPECT_EQ(5, config.wifi[2].network.ssid_length);

    EXPECT_EQ(1, netcfg_find_wifi(&config, "IWX", 2));
    EXPECT_EQ(0, netcfg_find_wifi(&config, "IWX", 1));
    EXPECT_EQ(0, netcfg_find_wifi(&config, "RTL8XXXU", 1));
}

TEST(NetCfg, WiFiSectionsBoundOnly)
{
    netcfg config;

    EXPECT_TRUE(Parse("Wi-Fi\n  Bind RTW88\n  Network A\n", config).empty());
    EXPECT_TRUE(config.every_card);
    EXPECT_EQ(0, netcfg_find_wifi(&config, "rtw88", 1));
    EXPECT_EQ(-1, netcfg_find_wifi(&config, "RTW88", 2));
    EXPECT_EQ(-1, netcfg_find_wifi(&config, "IWX", 1));

    netcfg_default(&config);
    EXPECT_EQ(-1, netcfg_find_wifi(&config, "IWX", 1));
}

TEST(NetCfg, ReportsBadWiFiLines)
{
    netcfg config;
    auto   errors = Parse("Wi-Fi\n"
                          "  Network \"not ended\n"            // 2
                          "  Network \"x\" Passphrase \"\"\n"  // 3
                          "  Network \"tab\there\"\n"          // 4
                          "  Bind IWX #0\n"                    // 5
                          "  Frame Ethernet_II\n"              // 6
                          "  Network \"Good\" Passphrase \"12345678\"\n",
                          config);

    ASSERT_EQ(5u, errors.size());
    EXPECT_EQ(2u, errors[0].line);
    EXPECT_EQ(3u, errors[1].line);
    EXPECT_EQ(4u, errors[2].line);
    EXPECT_EQ(5u, errors[3].line);
    EXPECT_EQ(6u, errors[4].line);
    ASSERT_EQ(1, config.wifi_count);
    EXPECT_STREQ("12345678", config.wifi[0].network.passphrase);
    EXPECT_STREQ("", config.wifi_sections[0].bind);
}

TEST(NetCfg, SemicolonsInQuotesAreNoCommentsElsewhereTheyAre)
{
    netcfg config;

    EXPECT_TRUE(Parse("Protocol TCPIP\n  Host_Name DOS64 ; \"quoted\n", config).empty());
    EXPECT_STREQ("DOS64", config.tcpip[0].host_name);
}