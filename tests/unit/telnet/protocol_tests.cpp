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
 * @file protocol_tests.cpp
 * @brief Tests of the TELNET protocol's client side (apps/telnet/protocol.c).
 */

#include <gtest/gtest.h>
extern "C"
{
#include "protocol.h"
}
#include <string>

namespace
{
const char *const types[] = {"XTERM", "VT100", "ANSI"};

class Telnet : public ::testing::Test
{
protected:
    telnet t{};

    void SetUp() override { telnet_init(&t, types, 3, 80, 25); }

    /** Feeds @p in, returning the data, and leaves the answers in sent. */
    std::string feed(const std::string &in)
    {
        uint8_t data[512];
        size_t  n = telnet_receive(&t, (const uint8_t *)in.data(), in.size(), data);

        return std::string((const char *)data, n);
    }

    std::string sent()
    {
        uint8_t out[1024];
        size_t  n = telnet_take_output(&t, out, sizeof(out));

        return std::string((const char *)out, n);
    }
};

std::string cmd(int verb, int option) { return std::string{'\xff', (char)verb, (char)option}; }
}  // namespace

TEST_F(Telnet, DataPassesAndIacIsUndoubled)
{
    EXPECT_EQ(feed("abc\xff\xff"
                   "d"),
              "abc\xff"
              "d");
    EXPECT_EQ(sent(), "");
}

TEST_F(Telnet, CrNulIsCr) { EXPECT_EQ(feed(std::string("a\r\0b\r\nc", 7)), "a\rb\r\nc"); }

TEST_F(Telnet, AcceptsEchoAndRefusesTheUnknown)
{
    feed(cmd(TELNET_WILL, TELNET_ECHO) + cmd(TELNET_WILL, 99) + cmd(TELNET_DO, 99));
    EXPECT_EQ(sent(), cmd(TELNET_DO, TELNET_ECHO) + cmd(TELNET_DONT, 99) + cmd(TELNET_WONT, 99));
    EXPECT_TRUE(telnet_remote_echo(&t));

    // A repeated WILL is not answered again (no loops), and WONT turns it off.
    feed(cmd(TELNET_WILL, TELNET_ECHO));
    EXPECT_EQ(sent(), "");
    feed(cmd(TELNET_WONT, TELNET_ECHO));
    EXPECT_EQ(sent(), cmd(TELNET_DONT, TELNET_ECHO));
    EXPECT_FALSE(telnet_remote_echo(&t));
}

TEST_F(Telnet, NegotiatesAndTheAnswersCompleteIt)
{
    telnet_negotiate(&t);
    EXPECT_EQ(sent(), cmd(TELNET_DO, TELNET_SGA) + cmd(TELNET_DO, TELNET_ECHO) + cmd(TELNET_WILL, TELNET_TTYPE) +
                          cmd(TELNET_WILL, TELNET_NAWS));

    // The answers to requests are not answered; DO NAWS brings the size.
    feed(cmd(TELNET_WILL, TELNET_SGA) + cmd(TELNET_WILL, TELNET_ECHO) + cmd(TELNET_DO, TELNET_TTYPE) +
         cmd(TELNET_DO, TELNET_NAWS));
    EXPECT_EQ(sent(), std::string("\xff\xfa\x1f\x00\x50\x00\x19\xff\xf0", 9));
    EXPECT_TRUE(telnet_remote_echo(&t));
}

TEST_F(Telnet, TerminalTypesCycle)
{
    feed(cmd(TELNET_DO, TELNET_TTYPE));
    EXPECT_EQ(sent(), cmd(TELNET_WILL, TELNET_TTYPE));

    const std::string send("\xff\xfa\x18\x01\xff\xf0", 6);
    auto              is = [](const char *type) { return std::string("\xff\xfa\x18\x00", 4) + type + "\xff\xf0"; };

    feed(send);
    EXPECT_EQ(sent(), is("XTERM"));
    feed(send);
    EXPECT_EQ(sent(), is("VT100"));
    feed(send);
    EXPECT_EQ(sent(), is("ANSI"));
    feed(send);
    EXPECT_EQ(sent(), is("ANSI"));
}

TEST_F(Telnet, SizeEscapesIacAndFollowsResizes)
{
    telnet_resize(&t, 255, 50);
    EXPECT_EQ(sent(), "");  // NAWS is not on yet.

    feed(cmd(TELNET_DO, TELNET_NAWS));
    EXPECT_EQ(sent(), cmd(TELNET_WILL, TELNET_NAWS) + std::string("\xff\xfa\x1f\x00\xff\xff\x00\x32\xff\xf0", 10));
}

TEST_F(Telnet, CommandsInDataAndSubnegotiationsAreDropped)
{
    EXPECT_EQ(feed("a\xff\xf1"
                   "b\xff\xfa\x05x\xff\xff"
                   "y\xff\xf0"
                   "c"),
              "abc");
}

TEST_F(Telnet, SendingDoublesIacAndEnterFollowsBinary)
{
    telnet_send(&t,
                "a\xff"
                "b",
                3);
    telnet_send_enter(&t);
    EXPECT_EQ(sent(), "a\xff\xff"
                      "b\r\n");

    feed(cmd(TELNET_DO, TELNET_BINARY));
    EXPECT_EQ(sent(), cmd(TELNET_WILL, TELNET_BINARY));
    telnet_send_enter(&t);
    telnet_send_command(&t, TELNET_AYT);
    EXPECT_EQ(sent(), "\r\xff\xf6");
}