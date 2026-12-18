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
 * @file ftp_tests.cpp
 * @brief Tests of the FTP client's parts that need no network (apps/ftp/protocol.c).
 */

extern "C"
{
#include "protocol.h"
}

#include <gtest/gtest.h>
#include <string>

TEST(FtpReply, OneLine)
{
    ftp_reply reply;

    ftp_reply_start(&reply);
    EXPECT_TRUE(ftp_reply_line(&reply, "220 Welcome"));
    EXPECT_EQ(reply.code, 220);
    EXPECT_STREQ(reply.first, "220 Welcome");
}

TEST(FtpReply, MultipleLines)
{
    ftp_reply reply;

    ftp_reply_start(&reply);
    EXPECT_FALSE(ftp_reply_line(&reply, "211-Features:"));
    EXPECT_FALSE(ftp_reply_line(&reply, " EPSV"));
    EXPECT_FALSE(ftp_reply_line(&reply, "200 not the end, another code"));
    EXPECT_FALSE(ftp_reply_line(&reply, "211-still going"));
    EXPECT_TRUE(ftp_reply_line(&reply, "211 End"));
    EXPECT_EQ(reply.code, 211);
    EXPECT_TRUE(reply.multiple);
    EXPECT_STREQ(reply.last, "211 End");

    ftp_reply_start(&reply);
    EXPECT_FALSE(ftp_reply_line(&reply, "230-Hello"));
    EXPECT_TRUE(ftp_reply_line(&reply, "230"));
}

TEST(FtpReply, NoCode)
{
    ftp_reply reply;

    ftp_reply_start(&reply);
    EXPECT_TRUE(ftp_reply_line(&reply, "garbage"));
    EXPECT_EQ(reply.code, 0);
}

TEST(FtpPassive, Pasv)
{
    uint32_t address;
    uint16_t port;

    ASSERT_TRUE(ftp_parse_pasv("227 Entering Passive Mode (127,0,0,1,117,49).", &address, &port));
    EXPECT_EQ(address, 0x7F000001u);
    EXPECT_EQ(port, 117 * 256 + 49);

    ASSERT_TRUE(ftp_parse_pasv("227 =10,0,2,2,4,1", &address, &port));
    EXPECT_EQ(address, 0x0A000202u);
    EXPECT_EQ(port, 1025);

    EXPECT_FALSE(ftp_parse_pasv("227 Entering Passive Mode", &address, &port));
    EXPECT_FALSE(ftp_parse_pasv("227 (300,0,0,1,1,1)", &address, &port));
}

TEST(FtpPassive, Epsv)
{
    uint16_t port;

    ASSERT_TRUE(ftp_parse_epsv("229 Entering Extended Passive Mode (|||30001|)", &port));
    EXPECT_EQ(port, 30001);
    ASSERT_TRUE(ftp_parse_epsv("229 ok (!!!21!)", &port));
    EXPECT_EQ(port, 21);
    EXPECT_FALSE(ftp_parse_epsv("229 (|||70000|)", &port));
    EXPECT_FALSE(ftp_parse_epsv("229 (||1|1|)", &port));
    EXPECT_FALSE(ftp_parse_epsv("229 nothing", &port));
}

TEST(FtpSplit, WordsAndQuotes)
{
    char  line[] = "  get  \"my file.txt\"  C:\\LOCAL.TXT ";
    char *words[4];

    ASSERT_EQ(ftp_split(line, words, 4), 3);
    EXPECT_STREQ(words[0], "get");
    EXPECT_STREQ(words[1], "my file.txt");
    EXPECT_STREQ(words[2], "C:\\LOCAL.TXT");

    char  many[] = "a b c d e";
    char *two[2];

    EXPECT_EQ(ftp_split(many, two, 2), 2);
    EXPECT_STREQ(two[1], "b");

    char empty[] = "   ";
    EXPECT_EQ(ftp_split(empty, words, 4), 0);
}