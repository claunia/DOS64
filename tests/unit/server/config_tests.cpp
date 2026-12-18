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
 * @file config_tests.cpp
 * @brief Tests of SERVER.INI's reading (apps/server/config.c).
 */

extern "C"
{
#include "server.h"
}

#include <gtest/gtest.h>
#include <cstring>
#include <string>

namespace
{
bool parse(const std::string &text, server_config *config, unsigned *line)
{ return server_config_parse(text.data(), text.size(), config, line); }
}  // namespace

TEST(ServerConfig, DefaultsWithoutAnything)
{
    server_config config;
    unsigned      line;

    ASSERT_TRUE(parse("", &config, &line));
    EXPECT_STREQ(config.name, "DOS64");
    EXPECT_STREQ(config.workgroup, "WORKGROUP");
    EXPECT_EQ(config.port, 445);
    EXPECT_EQ(config.share_count, 0u);
}

TEST(ServerConfig, SharesRemarksAndAccounts)
{
    server_config config;
    unsigned      line;

    ASSERT_TRUE(parse("; a comment\r\n[server]\r\nname = NAS\r\nport=4450\r\n\r\n[Shares]\r\nDocs = C:\\DOCS\\\r\n"
                      "ROOT=D:\\\r\n[remarks]\r\ndocs=My documents\r\n# another\r\n[users]\r\n"
                      "Alice=A4F49C406510BDCAB6824EE7C30FD852\r\n",
                      &config, &line));
    EXPECT_STREQ(config.name, "NAS");
    EXPECT_EQ(config.port, 4450);
    ASSERT_EQ(config.share_count, 2u);

    const server_share *docs = server_config_share(&config, "DOCS");

    ASSERT_NE(docs, nullptr);
    EXPECT_STREQ(docs->name, "Docs");
    EXPECT_STREQ(docs->path, "C:\\DOCS");
    EXPECT_STREQ(docs->remark, "My documents");
    EXPECT_STREQ(server_config_share(&config, "root")->path, "D:\\");
    EXPECT_EQ(server_config_share(&config, "missing"), nullptr);

    const server_account *alice = server_config_account(&config, "ALICE");

    ASSERT_NE(alice, nullptr);
    EXPECT_EQ(alice->hash[0], 0xA4);
    EXPECT_EQ(alice->hash[15], 0x52);
}

TEST(ServerConfig, BadLinesAreNamed)
{
    server_config config;
    unsigned      line;

    EXPECT_FALSE(parse("[shares]\nDOCS=C:\\DOCS\nDOCS=C:\\OTHER\n", &config, &line));
    EXPECT_EQ(line, 3u);
    EXPECT_FALSE(parse("[users]\nbob=12345\n", &config, &line));
    EXPECT_EQ(line, 2u);
    EXPECT_FALSE(parse("[shares]\nIPC$=C:\\\n", &config, &line));
    EXPECT_FALSE(parse("[server]\nport=70000\n", &config, &line));
    EXPECT_FALSE(parse("[remarks]\nNONE=x\n", &config, &line));
    EXPECT_FALSE(parse("[other]\nx=y\n", &config, &line));
    EXPECT_FALSE(parse("no equals sign\n", &config, &line));
}

TEST(ServerConfig, Encryption)
{
    server_config config;
    unsigned      line;

    ASSERT_TRUE(parse("[server]\nencrypt=yes\n[shares]\nA=C:\\A\nB=C:\\B\n[encrypt]\nb=on\na=no\n", &config, &line));
    EXPECT_TRUE(config.encrypt);
    EXPECT_FALSE(server_config_share(&config, "A")->encrypt);
    EXPECT_TRUE(server_config_share(&config, "B")->encrypt);

    ASSERT_TRUE(parse("[shares]\nA=C:\\A\n", &config, &line));
    EXPECT_FALSE(config.encrypt);
    EXPECT_FALSE(parse("[server]\nencrypt=maybe\n", &config, &line));
    EXPECT_FALSE(parse("[encrypt]\nNONE=yes\n", &config, &line));
}

namespace
{
std::string set(const std::string &text, const char *section, const char *key, const char *value)
{
    char   out[4096];
    size_t n = server_ini_set(text.data(), text.size(), section, key, value, out, sizeof(out));

    return std::string(out, n);
}
}  // namespace

TEST(ServerIni, ReplacesAKeyInItsPlace)
{
    std::string text = "; mine\r\n[shares]\r\nA = C:\\A\r\nb=C:\\B\r\n\r\n[users]\r\nx=y\r\n";

    EXPECT_EQ(set(text, "SHARES", "B", "D:\\NEW"),
              "; mine\r\n[shares]\r\nA = C:\\A\r\nB=D:\\NEW\r\n\r\n[users]\r\nx=y\r\n");
}

TEST(ServerIni, AddsAfterTheSectionsLastKey)
{
    std::string text = "[shares]\r\nA=C:\\A\r\n; a comment\r\n\r\n[users]\r\nx=y\r\n";

    EXPECT_EQ(set(text, "shares", "C", "C:\\C"),
              "[shares]\r\nA=C:\\A\r\n; a comment\r\nC=C:\\C\r\n\r\n[users]\r\nx=y\r\n");

    // A section of nothing but its header.
    EXPECT_EQ(set("[remarks]\r\n[users]\r\n", "remarks", "A", "text"), "[remarks]\r\nA=text\r\n[users]\r\n");
}

TEST(ServerIni, AddsAMissingSectionAtTheEnd)
{
    EXPECT_EQ(set("[server]\r\nname=X\r\n", "encrypt", "A", "yes"), "[server]\r\nname=X\r\n\r\n[encrypt]\r\nA=yes\r\n");
    EXPECT_EQ(set("[server]\r\nname=X", "shares", "A", "C:\\A"), "[server]\r\nname=X\r\n\r\n[shares]\r\nA=C:\\A\r\n");
    EXPECT_EQ(set("", "shares", "A", "C:\\A"), "[shares]\r\nA=C:\\A\r\n");
}

TEST(ServerIni, RemovesAKeyAndLeavesTheRest)
{
    std::string text = "[shares]\r\nA=C:\\A\r\nB=C:\\B\r\n[remarks]\r\nB=b\r\n";

    EXPECT_EQ(set(text, "shares", "b", nullptr), "[shares]\r\nA=C:\\A\r\n[remarks]\r\nB=b\r\n");
    EXPECT_EQ(set(text, "shares", "Z", nullptr), text);

    // The same key in another section is another key.
    EXPECT_EQ(set(text, "remarks", "A", nullptr), text);
}

TEST(ServerIni, ARewrittenFileParses)
{
    server_config config;
    unsigned      line;
    std::string   text = set("[server]\r\nname=NAS\r\n", "shares", "DOCS", "C:\\DOCS");

    text = set(text, "remarks", "DOCS", "Documents");
    text = set(text, "encrypt", "DOCS", "yes");
    ASSERT_TRUE(parse(text, &config, &line));
    ASSERT_NE(server_config_share(&config, "DOCS"), nullptr);
    EXPECT_STREQ(server_config_share(&config, "DOCS")->remark, "Documents");
    EXPECT_TRUE(server_config_share(&config, "DOCS")->encrypt);
}