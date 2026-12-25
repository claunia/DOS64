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
 * @file afpsrv_tests.cpp
 * @brief Tests of FPGetSrvrInfo's reply, read from Netatalk's, and of the choice of version and UAM.
 */

#include <gtest/gtest.h>

#include <cstring>

#include "afpproto.h"
#include "afpsrv.h"
#include "fake_transport.h"
#include "netatalk_exchanges.h"

// DSIGetStatus as Netatalk answered it: its name, machine, versions (AFP3.4 not among AFP.IFS's), UAMs and signature.
namespace
{
/** Apple's UAMs, every one Netatalk offers. */
uint32_t Apples()
{
    return 1u << AFP_UAM_GUEST | 1u << AFP_UAM_CLEARTEXT | 1u << AFP_UAM_RANDNUM | 1u << AFP_UAM_TWO_WAY |
           1u << AFP_UAM_DHCAST128 | 1u << AFP_UAM_DHX2;
}
}  // namespace

TEST(ServerInfo, NetatalksStatus)
{
    FakeTransport fake;
    uint8_t       buffer[1024];
    dsi_session   session;

    fake.Give(status_received);
    dsi_init(&session, &fake.transport, buffer, sizeof(buffer), 0);
    ASSERT_EQ(DSI_OK, dsi_get_status(&session));
    EXPECT_EQ(std::vector<uint8_t>(status_sent, status_sent + sizeof(status_sent)), fake.sent);

    afp_server_info info;

    ASSERT_TRUE(afp_parse_server_info(buffer, session.length, &info));
    EXPECT_STREQ("DOS64Test", info.name);
    EXPECT_STREQ("DOS64Test", info.utf8_name);
    EXPECT_STREQ("Netatalk4.6.2", info.machine);
    EXPECT_EQ(0x8F79, info.flags);
    EXPECT_TRUE(info.flags & AFP_SRVR_TCP);
    EXPECT_FALSE(info.flags & AFP_SRVR_CHANGE_PASSWORD);
    EXPECT_EQ(6, info.version_count);
    EXPECT_EQ(1u << AFP_VERSION_2_2 | 1u << AFP_VERSION_3_0 | 1u << AFP_VERSION_3_1 | 1u << AFP_VERSION_3_2 |
                  1u << AFP_VERSION_3_3,
              info.versions);
    EXPECT_EQ(AFP_VERSION_3_3, afp_choose_version(info.versions));
    EXPECT_EQ(6, info.uam_count);
    EXPECT_EQ(Apples(), info.uams);
    EXPECT_STREQ("2-Way Randnum exchange", info.uam_names[AFP_UAM_TWO_WAY]);
    EXPECT_STREQ("Randnum exchange", info.uam_names[AFP_UAM_RANDNUM]);
    EXPECT_STREQ("DHX2", info.uam_names[AFP_UAM_DHX2]);

    const uint8_t signature[16] = {0x09, 0xA3, 0x13, 0x2F, 0xD7, 0x52, 0x39, 0xC4,
                                   0x61, 0x9A, 0x1D, 0x28, 0x56, 0x59, 0xA8, 0xC6};

    EXPECT_EQ(0, std::memcmp(signature, info.signature, 16));
}

TEST(ServerInfo, BrokenRepliesAreRefused)
{
    afp_server_info info;
    const uint8_t   short_reply[4] = {0, 0, 0, 0};

    EXPECT_FALSE(afp_parse_server_info(short_reply, sizeof(short_reply), &info));

    // The UAM list's offset past the end.
    uint8_t reply[16] = {0, 12, 0, 14, 0, 200, 0, 0, 0, 0, 1, 'S', 1, 'M', 0, 0};

    EXPECT_FALSE(afp_parse_server_info(reply, sizeof(reply), &info));

    reply[5] = 15;
    EXPECT_TRUE(afp_parse_server_info(reply, sizeof(reply), &info));
    EXPECT_STREQ("S", info.name);
    EXPECT_EQ(0u, info.versions);
}

TEST(ServerInfo, VersionsAndUams)
{
    EXPECT_EQ(AFP_VERSION_NONE, afp_choose_version(0));
    EXPECT_EQ(AFP_VERSION_2_1, afp_choose_version(1u << AFP_VERSION_2_1));
    EXPECT_STREQ("AFPX03", afp_version_string(AFP_VERSION_3_0));
    EXPECT_STREQ("AFPVersion 2.1", afp_version_string(AFP_VERSION_2_1));

    EXPECT_EQ(AFP_UAM_DHX2, afp_uam_from_name("dhx2", 4));
    EXPECT_EQ(AFP_UAM_TWO_WAY, afp_uam_from_name("2-Way Randnum", 13));
    EXPECT_EQ(AFP_UAM_TWO_WAY, afp_uam_from_name("2-way randnum EXCHANGE", 22));
    EXPECT_EQ(AFP_UAM_RANDNUM, afp_uam_from_name("Randnum exchange", 16));
    EXPECT_EQ(AFP_UAM_NONE, afp_uam_from_name("Client Krb v2", 13));
    EXPECT_EQ(AFP_UAM_MS1, afp_uam_from_name("Microsoft V1.0", 14));
    EXPECT_EQ(AFP_UAM_MS2, afp_uam_from_name("MS2.0", 5));
    EXPECT_EQ(AFP_UAM_MS3, afp_uam_from_name("ms3.0", 5));
    EXPECT_EQ(14u, afp_uam_password_max(AFP_UAM_MS1));
    EXPECT_EQ(64u, afp_uam_password_max(AFP_UAM_MS3));
}

// The strongest UAM offered, its password limit met; the guest's alone without a user; Cleartxt Passwrd last.
TEST(ServerInfo, UamChoice)
{
    uint32_t all = Apples();

    EXPECT_EQ(AFP_UAM_DHX2, afp_choose_uam(all, 0, true, 8));
    EXPECT_EQ(AFP_UAM_DHCAST128, afp_choose_uam(all, 1u << AFP_UAM_DHX2, true, 8));
    EXPECT_EQ(AFP_UAM_DHX2, afp_choose_uam(all, 0, true, 100));
    EXPECT_EQ(AFP_UAM_NONE, afp_choose_uam(all & ~(1u << AFP_UAM_DHX2), 0, true, 100));
    EXPECT_EQ(AFP_UAM_TWO_WAY, afp_choose_uam(1u << AFP_UAM_TWO_WAY | 1u << AFP_UAM_CLEARTEXT, 0, true, 8));
    EXPECT_EQ(AFP_UAM_CLEARTEXT, afp_choose_uam(1u << AFP_UAM_CLEARTEXT | 1u << AFP_UAM_GUEST, 0, true, 3));
    EXPECT_EQ(AFP_UAM_GUEST, afp_choose_uam(all, 0, false, 0));
    EXPECT_EQ(AFP_UAM_NONE, afp_choose_uam(all & ~(1u << AFP_UAM_GUEST), 0, false, 0));
}

// Services for Macintosh's UAMs: Microsoft's, the newest first, before Apple's Randnums; Microsoft V1.0 to 14 bytes.
TEST(ServerInfo, MicrosoftUamChoice)
{
    uint32_t w2003 = 1u << AFP_UAM_MS1 | 1u << AFP_UAM_MS2 | 1u << AFP_UAM_MS3 | 1u << AFP_UAM_RANDNUM;
    uint32_t w2000 = w2003 & ~(1u << AFP_UAM_MS3);

    EXPECT_EQ(AFP_UAM_MS3, afp_choose_uam(w2003, 0, true, 8));
    EXPECT_EQ(AFP_UAM_MS2, afp_choose_uam(w2000, 0, true, 8));
    EXPECT_EQ(AFP_UAM_MS1, afp_choose_uam(w2000, 1u << AFP_UAM_MS2, true, 14));
    EXPECT_EQ(AFP_UAM_NONE, afp_choose_uam(w2000, 1u << AFP_UAM_MS2, true, 15));
    EXPECT_EQ(AFP_UAM_RANDNUM, afp_choose_uam(w2000, 1u << AFP_UAM_MS2 | 1u << AFP_UAM_MS1, true, 8));
    EXPECT_EQ(AFP_UAM_MS1, afp_choose_uam(1u << AFP_UAM_MS1 | 1u << AFP_UAM_TWO_WAY, 0, true, 8));
    EXPECT_EQ(AFP_UAM_DHX2, afp_choose_uam(w2003 | 1u << AFP_UAM_DHX2, 0, true, 8));
}