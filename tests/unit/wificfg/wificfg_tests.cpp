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
 * @file wificfg_tests.cpp
 * @brief Tests of NET.CFG's Wi-Fi sections: the quoting of names and passphrases, and the edits NET and CONFIGURE make.
 */

#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "wificfg/wificfg.h"

namespace
{
wificfg_network Network(const std::string &ssid, const std::string &passphrase = "")
{
    wificfg_network n{};

    std::memcpy(n.ssid, ssid.data(), ssid.size());
    n.ssid_length = static_cast<uint8_t>(ssid.size());
    std::memcpy(n.passphrase, passphrase.data(), passphrase.size());
    n.passphrase_length = static_cast<uint8_t>(passphrase.size());
    return n;
}

std::string Ssid(const wificfg_network &n)
{ return std::string(reinterpret_cast<const char *>(n.ssid), n.ssid_length); }

std::string Passphrase(const wificfg_network &n) { return std::string(n.passphrase, n.passphrase_length); }

/** Parses a line as the kernel does: its content, then the Network line. */
const char *Parse(const std::string &line, wificfg_network &n)
{ return wificfg_parse_network(line.data(), wificfg_content(line.data(), line.size()), &n); }

std::string Format(const wificfg_network &n)
{
    char   line[WIFICFG_LINE];
    size_t length = wificfg_format_network(&n, line, sizeof(line));

    EXPECT_EQ(std::strlen(line), length);
    return std::string(line, length);
}

/** An edit's text, freed. */
std::string Text(char *text, size_t length)
{
    EXPECT_NE(nullptr, text);

    if(!text) return "";

    std::string s(text, length);

    std::free(text);
    return s;
}

std::string Save(const std::string &text, const wificfg_network &n, const char *driver = nullptr, unsigned number = 1)
{
    size_t length = 0;

    return Text(wificfg_save(text.data(), text.size(), driver, number, &n, &length), length);
}

std::string Forget(const std::string &text, const std::string &ssid, unsigned *removed)
{
    size_t length = 0;

    return Text(wificfg_forget(text.data(), text.size(), reinterpret_cast<const uint8_t *>(ssid.data()), ssid.size(),
                               removed, &length),
                length);
}

std::vector<wificfg_network> List(const std::string &text, const char *driver = nullptr, unsigned number = 1)
{
    wificfg_network networks[16];
    unsigned        count = wificfg_list(text.data(), text.size(), driver, number, networks, 16);

    return std::vector<wificfg_network>(networks, networks + (count < 16 ? count : 16));
}
}  // namespace

TEST(WifiCfg, CommentsEndOutsideQuotesOnly)
{
    std::string line = "    Network \"a;b\" Passphrase \"x\" ; a comment\r";

    EXPECT_EQ(std::string("    Network \"a;b\" Passphrase \"x\""),
              line.substr(0, wificfg_content(line.data(), line.size())));
    EXPECT_EQ(0u, wificfg_content("  # all a comment", 17));
    EXPECT_EQ(4u, wificfg_content("Bind  ;x", 8));
    EXPECT_EQ(7u, wificfg_content("Bind #2", 7));
}

TEST(WifiCfg, ReadsSections)
{
    EXPECT_TRUE(wificfg_is_section("Wi-Fi", 5));
    EXPECT_TRUE(wificfg_is_section("WI-FI", 5));
    EXPECT_FALSE(wificfg_is_section("  Wi-Fi", 7));
    EXPECT_FALSE(wificfg_is_section("Wi-Fi x", 7));
    EXPECT_FALSE(wificfg_is_section("WiFi", 4));
}

TEST(WifiCfg, ReadsNetworkLines)
{
    wificfg_network n;

    EXPECT_EQ(nullptr, Parse("    Network \"Claunia.com\" Passphrase \"correct horse\"", n));
    EXPECT_EQ("Claunia.com", Ssid(n));
    EXPECT_EQ("correct horse", Passphrase(n));

    EXPECT_EQ(nullptr, Parse("\tnetwork Cafe passphrase s3cret;comment", n));
    EXPECT_EQ("Cafe", Ssid(n));
    EXPECT_EQ("s3cret", Passphrase(n));

    EXPECT_EQ(nullptr, Parse("  NETWORK \"Open Guest\"", n));
    EXPECT_EQ("Open Guest", Ssid(n));
    EXPECT_EQ(0, n.passphrase_length);

    // A quote within is doubled; a semicolon, blanks and bytes of 80h and up are kept as they are.
    EXPECT_EQ(nullptr, Parse("  Network \"Cafe \"\"Central\"\"\" Passphrase \"a\"\"b;c d\"", n));
    EXPECT_EQ("Cafe \"Central\"", Ssid(n));
    EXPECT_EQ("a\"b;c d", Passphrase(n));

    EXPECT_EQ(nullptr, Parse("  Network \"Caf\xC3\xA9 \xFF\" Passphrase \"\xE2\x82\xAC\"", n));
    EXPECT_EQ("Caf\xC3\xA9 \xFF", Ssid(n));
    EXPECT_EQ("\xE2\x82\xAC", Passphrase(n));

    EXPECT_EQ(nullptr, Parse("  Network \"\"\"\"", n));
    EXPECT_EQ("\"", Ssid(n));
}

TEST(WifiCfg, RefusesBadNetworkLines)
{
    wificfg_network n;

    EXPECT_NE(nullptr, Parse("  Network", n));
    EXPECT_NE(nullptr, Parse("  Network \"\"", n));
    EXPECT_NE(nullptr, Parse("  Network \"not ended", n));
    EXPECT_NE(nullptr, Parse("  Network \"a\"b", n));
    EXPECT_NE(nullptr, Parse("  Network a\"b", n));
    EXPECT_NE(nullptr, Parse("  Network \"" + std::string(33, 'x') + "\"", n));
    EXPECT_EQ(nullptr, Parse("  Network \"" + std::string(32, 'x') + "\"", n));
    EXPECT_NE(nullptr, Parse("  Network \"tab\there\"", n));
    EXPECT_NE(nullptr, Parse("  Network \"x\" Password \"y\"", n));
    EXPECT_NE(nullptr, Parse("  Network \"x\" Passphrase", n));
    EXPECT_NE(nullptr, Parse("  Network \"x\" Passphrase \"\"", n));
    EXPECT_NE(nullptr, Parse("  Network \"x\" Passphrase \"" + std::string(65, 'p') + "\"", n));
    EXPECT_EQ(nullptr, Parse("  Network \"x\" Passphrase \"" + std::string(64, 'p') + "\"", n));
    EXPECT_NE(nullptr, Parse("  Network \"x\" Passphrase \"y\" more", n));
    EXPECT_NE(nullptr, Parse("  Bind RTL8XXXU", n));

    // A line that is wrong leaves nothing of a passphrase behind.
    EXPECT_NE(nullptr, Parse("  Network \"x\" Passphrase \"secret\" more", n));
    EXPECT_EQ(0, n.passphrase_length);
    EXPECT_EQ('\0', n.passphrase[0]);
}

TEST(WifiCfg, ReadsBind)
{
    char    driver[WIFICFG_DRIVER];
    uint8_t number = 0;

    EXPECT_EQ(nullptr, wificfg_parse_bind("  Bind rtl8xxxu", 15, driver, &number));
    EXPECT_STREQ("RTL8XXXU", driver);
    EXPECT_EQ(1, number);
    EXPECT_EQ(nullptr, wificfg_parse_bind("  BIND IWX #2", 13, driver, &number));
    EXPECT_STREQ("IWX", driver);
    EXPECT_EQ(2, number);
    EXPECT_NE(nullptr, wificfg_parse_bind("  Bind IWX #0", 13, driver, &number));
    EXPECT_NE(nullptr, wificfg_parse_bind("  Bind IWX #256", 15, driver, &number));
    EXPECT_NE(nullptr, wificfg_parse_bind("  Bind IWX 2", 12, driver, &number));
    EXPECT_NE(nullptr, wificfg_parse_bind("  Bind", 6, driver, &number));
    EXPECT_NE(nullptr, wificfg_parse_bind("  Bind ABCDEFGHIJKLMNOPQ", 24, driver, &number));
}

TEST(WifiCfg, WritesQuotedLines)
{
    EXPECT_EQ("    Network \"Home\" Passphrase \"correct horse\"", Format(Network("Home", "correct horse")));
    EXPECT_EQ("    Network \"Open Guest\"", Format(Network("Open Guest")));
    EXPECT_EQ("    Network \"say \"\"hi\"\"\" Passphrase \"\"\"\"", Format(Network("say \"hi\"", "\"")));
    EXPECT_EQ("    Network \"a;b\"", Format(Network("a;b")));

    // What cannot be written is refused.
    char            line[WIFICFG_LINE];
    wificfg_network tab = Network("tab\there"), newline = Network("x", "new\nline"), empty = Network(""),
                    home = Network("Home", "pw");

    EXPECT_EQ(0u, wificfg_format_network(&tab, line, sizeof(line)));
    EXPECT_EQ(0u, wificfg_format_network(&newline, line, sizeof(line)));
    EXPECT_EQ(0u, wificfg_format_network(&empty, line, sizeof(line)));
    EXPECT_EQ(0u, wificfg_format_network(&home, line, 12));
    EXPECT_FALSE(wificfg_writable("a\x7F", 2));
    EXPECT_TRUE(wificfg_writable("\x80\xFF", 2));
}

TEST(WifiCfg, WhatIsWrittenReadsBackTheSame)
{
    const std::vector<std::pair<std::string, std::string>> cases = {
        {"Home", "12345678"},
        {"Cafe Central", ""},
        {"\"", "\"\"\"\"\""},
        {"a;b # c=d ", " leading;\""},
        {"Caf\xC3\xA9 \xFF\x80", "p\xC3\xA4ssw\xC3\xB6rter \xE2\x82\xAC"},
        {std::string(32, '"'), std::string(64, '"')},
        {"  two blanks", "  "},
    };

    for(const auto &[ssid, passphrase] : cases)
    {
        wificfg_network n;
        std::string     line = Format(Network(ssid, passphrase));

        ASSERT_FALSE(line.empty()) << ssid;
        ASSERT_EQ(nullptr, Parse(line + " ; comment", n)) << line;
        EXPECT_EQ(ssid, Ssid(n));
        EXPECT_EQ(passphrase, Passphrase(n));
    }
}

TEST(WifiCfg, SavesInANewFile)
{
    EXPECT_EQ("Wi-Fi\r\n    Network \"Home\" Passphrase \"correct horse\"\r\n",
              Save("", Network("Home", "correct horse")));
}

TEST(WifiCfg, SavesAfterTheOtherSectionsKeepingThem)
{
    std::string text = "; my network\n"
                       "Protocol TCPIP\n"
                       "    IP_Address DHCP ; by DHCP\n"
                       "    Bind RTL8XXXU\n";

    EXPECT_EQ(text + "\nWi-Fi\n    Network \"Home\"\n", Save(text, Network("Home")));

    // Without a line end at the end, it stays without one.
    EXPECT_EQ("Link Driver AUTO\n\nWi-Fi\n    Network \"Home\"", Save("Link Driver AUTO", Network("Home")));
}

TEST(WifiCfg, SavesInTheSectionUpdatingTheNetworkOfTheName)
{
    std::string text = "Wi-Fi\r\n"
                       "    ; at home\r\n"
                       "    Network \"Home\" Passphrase \"old one\"\r\n"
                       "    Network \"Office\"\r\n"
                       "\r\n"
                       "Protocol TCPIP\r\n"
                       "    IP_Address DHCP\r\n";

    EXPECT_EQ("Wi-Fi\r\n"
              "    ; at home\r\n"
              "    Network \"Home\" Passphrase \"new one\"\r\n"
              "    Network \"Office\"\r\n"
              "\r\n"
              "Protocol TCPIP\r\n"
              "    IP_Address DHCP\r\n",
              Save(text, Network("Home", "new one")));

    // A new one goes after the last; names are told apart by case.
    EXPECT_EQ("Wi-Fi\r\n"
              "    ; at home\r\n"
              "    Network \"Home\" Passphrase \"old one\"\r\n"
              "    Network \"Office\"\r\n"
              "    Network \"home\"\r\n"
              "\r\n"
              "Protocol TCPIP\r\n"
              "    IP_Address DHCP\r\n",
              Save(text, Network("home")));
}

TEST(WifiCfg, SavesInTheSectionOfTheAdapter)
{
    std::string text = "Wi-Fi\n"
                       "    Bind IWX\n"
                       "    Network \"Laptop\"\n"
                       "Wi-Fi\n"
                       "    Network \"Any\"\n";

    EXPECT_EQ("Wi-Fi\n"
              "    Bind IWX\n"
              "    Network \"Laptop\"\n"
              "    Network \"New\"\n"
              "Wi-Fi\n"
              "    Network \"Any\"\n",
              Save(text, Network("New"), "iwx", 1));
    EXPECT_EQ("Wi-Fi\n"
              "    Bind IWX\n"
              "    Network \"Laptop\"\n"
              "Wi-Fi\n"
              "    Network \"Any\"\n"
              "    Network \"New\"\n",
              Save(text, Network("New"), "IWX", 2));
    EXPECT_EQ("Wi-Fi\n"
              "    Bind IWX\n"
              "    Network \"Laptop\"\n"
              "Wi-Fi\n"
              "    Network \"Any\"\n"
              "    Network \"New\"\n",
              Save(text, Network("New"), "RTL8XXXU", 1));

    // Bound to another adapter only: a section for every adapter is added.
    EXPECT_EQ("Wi-Fi\n    Bind IWX\n\nWi-Fi\n    Network \"New\"\n", Save("Wi-Fi\n    Bind IWX\n", Network("New")));
}

TEST(WifiCfg, ListsTheNetworksOfTheAdapter)
{
    std::string text = "Wi-Fi\n"
                       "    Network \"Any\" Passphrase \"12345678\"\n"
                       "    Network \"bad\n"
                       "    Network Second\n"
                       "Wi-Fi\n"
                       "    Bind RTW88 #2\n"
                       "    Network \"Bound\"\n";
    auto        any  = List(text);

    ASSERT_EQ(2u, any.size());
    EXPECT_EQ("Any", Ssid(any[0]));
    EXPECT_EQ("12345678", Passphrase(any[0]));
    EXPECT_EQ("Second", Ssid(any[1]));
    EXPECT_EQ(2u, List(text, "RTW88", 1).size());
    ASSERT_EQ(1u, List(text, "rtw88", 2).size());
    EXPECT_EQ("Bound", Ssid(List(text, "RTW88", 2)[0]));
    EXPECT_TRUE(List("Protocol TCPIP\n").empty());
}

TEST(WifiCfg, ForgetsFromEverySection)
{
    unsigned    removed = 0;
    std::string text    = "Protocol TCPIP\n"
                          "    IP_Address DHCP\n"
                          "\n"
                          "Wi-Fi\n"
                          "    Bind IWX\n"
                          "    Network \"Home\"\n"
                          "Wi-Fi\n"
                          "    Network \"Home\" Passphrase \"x\"\n"
                          "\n";

    EXPECT_EQ("Protocol TCPIP\n"
              "    IP_Address DHCP\n"
              "\n"
              "Wi-Fi\n"
              "    Bind IWX\n",
              Forget(text, "Home", &removed));
    EXPECT_EQ(2u, removed);

    EXPECT_EQ(text, Forget(text, "home", &removed));
    EXPECT_EQ(0u, removed);

    // A section that keeps a comment stays.
    EXPECT_EQ("Wi-Fi\n    ; mine\n", Forget("Wi-Fi\n    ; mine\n    Network \"Home\"\n", "Home", &removed));
    EXPECT_EQ(1u, removed);
}

TEST(WifiCfg, SetsTheNetworksInTheirOrder)
{
    std::string                  text  = "Wi-Fi\r\n"
                                         "    ; mine\r\n"
                                         "    Network \"A\"\r\n"
                                         "    Network \"B\" Passphrase \"bbbbbbbb\"\r\n"
                                         "    MTU 1500\r\n"
                                         "Protocol TCPIP\r\n";
    std::vector<wificfg_network> order = {Network("B", "bbbbbbbb"), Network("C"), Network("A")};
    size_t                       length;

    EXPECT_EQ("Wi-Fi\r\n"
              "    ; mine\r\n"
              "    Network \"B\" Passphrase \"bbbbbbbb\"\r\n"
              "    Network \"C\"\r\n"
              "    Network \"A\"\r\n"
              "    MTU 1500\r\n"
              "Protocol TCPIP\r\n",
              Text(wificfg_set_networks(text.data(), text.size(), order.data(), 3, &length), length));

    EXPECT_EQ("Wi-Fi\r\n"
              "    ; mine\r\n"
              "    MTU 1500\r\n"
              "Protocol TCPIP\r\n",
              Text(wificfg_set_networks(text.data(), text.size(), nullptr, 0, &length), length));

    std::string alone = "Wi-Fi\r\n    Network \"A\"\r\n\r\nProtocol TCPIP\r\n";

    EXPECT_EQ("Protocol TCPIP\r\n",
              Text(wificfg_set_networks(alone.data(), alone.size(), nullptr, 0, &length), length));
    EXPECT_EQ("Wi-Fi\r\n    Network \"C\"\r\n", Text(wificfg_set_networks("", 0, &order[1], 1, &length), length));
    EXPECT_EQ("", Text(wificfg_set_networks("", 0, nullptr, 0, &length), length));
}