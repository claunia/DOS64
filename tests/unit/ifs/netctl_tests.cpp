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
 * @file netctl_tests.cpp
 * @brief Unit tests of DOS64's network FS_FSCTL functions as the kernel passes them to a remote FSD (D392).
 *
 * A fake remote FSD records what it is given: the checks of the parameters, NET LOGON's logon put in them where they
 * name no user and never given back, the logon's password after NET PASSWORD, and NET TIME's server name.
 */

#include <cstring>
#include <string>

#include <gtest/gtest.h>

extern "C"
{
#include "core/netctl.h"
#include "core/redirect.h"
}

namespace
{
struct Logon
{ char user[64], password[128], domain[64]; } logon;

struct Seen
{
    int                calls = 0;
    unsigned short     type = 0, function = 0;
    dos64_net_use      use{};
    dos64_net_password change{};
    std::string        server;
    int                refuse      = 0;
    unsigned long      time_length = 8;
} seen;

int remote_fsctl(union argdat *, unsigned short type, unsigned short func, char *parm, unsigned long parm_length,
                 unsigned long *, char *data, unsigned long data_length, unsigned long *data_io)
{
    seen.calls++;
    seen.type     = type;
    seen.function = func;

    if(seen.refuse) return seen.refuse;

    switch(func)
    {
        case FSCTL_FUNC_NET_VIEW:
            std::memcpy(&seen.use, parm, sizeof(seen.use));
            std::memset(data, 'S', data_length);
            *data_io = 3 * sizeof(dos64_net_share);
            return 0;
        case FSCTL_FUNC_NET_PASSWORD:
            std::memcpy(&seen.change, parm, sizeof(seen.change));
            return 0;
        case FSCTL_FUNC_NET_SERVER_TIME:
        {
            seen.server.assign(parm, parm_length - 1);

            uint64_t time = 0x01DB123456789ABCull;

            std::memcpy(data, &time, sizeof(time));
            *data_io = seen.time_length;
            return 0;
        }
        default:
            return ERROR_NOT_SUPPORTED;
    }
}

ifs_fsd remote, local;

class Netctl : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        std::strcpy(remote.name, "NETF");
        remote.attribute = FSA_REMOTE | FSA_UNC | FSA_LARGEFILE | FSA_VERSION(DOS64_IFS_VERSION);
        remote.fsctl     = remote_fsctl;
        std::strcpy(local.name, "LOCF");
        local.attribute = FSA_LARGEFILE | FSA_VERSION(DOS64_IFS_VERSION);
        local.fsctl     = remote_fsctl;
    }

    void SetUp() override
    {
        seen  = Seen{};
        logon = Logon{};
    }

    static void log_on(const char *user, const char *password, const char *domain)
    {
        std::strcpy(logon.user, user);
        std::strcpy(logon.password, password);
        std::strcpy(logon.domain, domain);
    }
};

dos64_net_use use_of(const char *unc, const char *user = "", const char *password = "")
{
    dos64_net_use use{};

    use.size = sizeof(use);
    std::strcpy(use.unc, unc);
    std::strcpy(use.user, user);
    std::strcpy(use.password, password);
    return use;
}

dos64_net_password change_of(const char *user, const char *old_password, const char *new_password)
{
    dos64_net_password change{};

    change.size = sizeof(change);
    std::strcpy(change.server, "\\\\SERVER");
    std::strcpy(change.user, user);
    std::strcpy(change.old_password, old_password);
    std::strcpy(change.new_password, new_password);
    return change;
}
}  // namespace

// NET LOGON's logon, as redirect.c keeps it.

extern "C" void redirect_fill_logon(dos64_net_use *use)
{
    if(use->user[0] || !logon.user[0]) return;

    std::strcpy(use->user, logon.user);
    std::strcpy(use->domain, logon.domain);

    if(!use->password[0]) std::strcpy(use->password, logon.password);
}

extern "C" bool redirect_logon_user(char *user, char *domain)
{
    if(!logon.user[0]) return false;

    std::strcpy(user, logon.user);
    std::strcpy(domain, logon.domain);
    return true;
}

extern "C" bool redirect_is_logon_user(const char *user) { return logon.user[0] && !strcasecmp(user, logon.user); }

extern "C" void redirect_set_logon_password(const char *password)
{
    if(logon.user[0]) std::strcpy(logon.password, password);
}

TEST(NetctlRange, OnlyTheNetworksFunctionsArePrograms)
{
    EXPECT_FALSE(netctl_function(0x7FFF));
    EXPECT_FALSE(netctl_function(FSCTL_FUNC_CODEPAGE));
    EXPECT_FALSE(netctl_function(FSCTL_FUNC_DRDOS_PASSWORD));
    EXPECT_TRUE(netctl_function(FSCTL_FUNC_NET_VIEW));
    EXPECT_TRUE(netctl_function(FSCTL_FUNC_NET_SERVER_TIME));
    EXPECT_TRUE(netctl_function(0x81FF));
    EXPECT_FALSE(netctl_function(0x8200));
    EXPECT_FALSE(netctl_function(0x18100));
}

TEST_F(Netctl, OnlyARemoteFsdByItsNameIsSent)
{
    dos64_net_use use = use_of("\\\\SERVER");
    char          data[sizeof(dos64_net_share)];
    unsigned long length = 99;

    EXPECT_EQ(
        netctl_send(&remote, FSCTL_ARG_CURNAME, FSCTL_FUNC_NET_VIEW, &use, sizeof(use), data, sizeof(data), &length),
        ERROR_INVALID_FUNCTION);
    EXPECT_EQ(length, 0u);
    EXPECT_EQ(netctl_send(&remote, FSCTL_ARG_FILEINSTANCE, FSCTL_FUNC_NET_VIEW, &use, sizeof(use), data, sizeof(data),
                          &length),
              ERROR_INVALID_FUNCTION);
    EXPECT_EQ(netctl_send(&local, FSCTL_ARG_NULL, FSCTL_FUNC_NET_VIEW, &use, sizeof(use), data, sizeof(data), &length),
              DOS64_E_NO_REDIRECTOR);
    EXPECT_EQ(netctl_send(nullptr, FSCTL_ARG_NULL, FSCTL_FUNC_NET_VIEW, &use, sizeof(use), data, sizeof(data), &length),
              DOS64_E_NO_REDIRECTOR);

    // The network's functions the kernel does not know are not sent: it could not check them.
    EXPECT_EQ(netctl_send(&remote, FSCTL_ARG_NULL, 0x81FF, &use, sizeof(use), data, sizeof(data), &length),
              ERROR_NOT_SUPPORTED);
    EXPECT_EQ(seen.calls, 0);
}

TEST_F(Netctl, ViewGetsTheLogonWhenItNamesNoUser)
{
    log_on("ALICE", "secret", "WORKGROUP");

    dos64_net_use   use = use_of("\\\\SERVER");
    dos64_net_share shares[2];
    unsigned long   length = 0;

    ASSERT_EQ(
        netctl_send(&remote, FSCTL_ARG_NULL, FSCTL_FUNC_NET_VIEW, &use, sizeof(use), shares, sizeof(shares), &length),
        0);
    EXPECT_EQ(seen.type, FSCTL_ARG_NULL);
    EXPECT_STREQ(seen.use.unc, "\\\\SERVER");
    EXPECT_STREQ(seen.use.user, "ALICE");
    EXPECT_STREQ(seen.use.password, "secret");
    EXPECT_STREQ(seen.use.domain, "WORKGROUP");

    // The bytes all the shares take, more than fit; the caller's parameters never get the logon.
    EXPECT_EQ(length, 3 * sizeof(dos64_net_share));
    EXPECT_STREQ(use.user, "");
    EXPECT_STREQ(use.password, "");
}

TEST_F(Netctl, ViewKeepsTheUserItNames)
{
    log_on("ALICE", "secret", "WORKGROUP");

    dos64_net_use   use = use_of("\\\\SERVER", "BOB", "hunter2");
    dos64_net_share shares[4];
    unsigned long   length = 0;

    ASSERT_EQ(
        netctl_send(&remote, FSCTL_ARG_NULL, FSCTL_FUNC_NET_VIEW, &use, sizeof(use), shares, sizeof(shares), &length),
        0);
    EXPECT_STREQ(seen.use.user, "BOB");
    EXPECT_STREQ(seen.use.password, "hunter2");
    EXPECT_STREQ(seen.use.domain, "");
}

TEST_F(Netctl, ViewRefusesShortParametersAndEndsTheirStrings)
{
    dos64_net_use use = use_of("\\\\SERVER");
    unsigned long length;

    EXPECT_EQ(netctl_send(&remote, FSCTL_ARG_NULL, FSCTL_FUNC_NET_VIEW, &use, sizeof(use) - 1, nullptr, 0, &length),
              ERROR_INVALID_PARAMETER);
    EXPECT_EQ(netctl_send(&remote, FSCTL_ARG_NULL, FSCTL_FUNC_NET_VIEW, nullptr, 0, nullptr, 0, &length),
              ERROR_INVALID_PARAMETER);

    use.size = sizeof(use) - 4;
    EXPECT_EQ(netctl_send(&remote, FSCTL_ARG_NULL, FSCTL_FUNC_NET_VIEW, &use, sizeof(use), nullptr, 0, &length),
              ERROR_INVALID_PARAMETER);
    EXPECT_EQ(seen.calls, 0);

    use.size = sizeof(use);
    std::memset(use.unc, 'U', sizeof(use.unc));
    std::memset(use.user, 'N', sizeof(use.user));
    ASSERT_EQ(netctl_send(&remote, FSCTL_ARG_NULL, FSCTL_FUNC_NET_VIEW, &use, sizeof(use), nullptr, 0, &length), 0);
    EXPECT_EQ(std::strlen(seen.use.unc), sizeof(use.unc) - 1);
    EXPECT_EQ(std::strlen(seen.use.user), sizeof(use.user) - 1);
}

TEST_F(Netctl, PasswordWithoutAUserIsTheLogonsAndTheLogonTakesIt)
{
    log_on("ALICE", "old", "WORKGROUP");

    dos64_net_password change = change_of("", "old", "new");

    ASSERT_EQ(
        netctl_send(&remote, FSCTL_ARG_NULL, FSCTL_FUNC_NET_PASSWORD, &change, sizeof(change), nullptr, 0, nullptr), 0);
    EXPECT_STREQ(seen.change.user, "ALICE");
    EXPECT_STREQ(seen.change.domain, "WORKGROUP");
    EXPECT_STREQ(seen.change.old_password, "old");
    EXPECT_STREQ(seen.change.new_password, "new");
    EXPECT_STREQ(logon.password, "new");
    EXPECT_STREQ(change.user, "");

    // The logon's user named, in any case, is the logon's too.
    change = change_of("alice", "new", "newer");
    ASSERT_EQ(
        netctl_send(&remote, FSCTL_ARG_NULL, FSCTL_FUNC_NET_PASSWORD, &change, sizeof(change), nullptr, 0, nullptr), 0);
    EXPECT_STREQ(logon.password, "newer");
}

TEST_F(Netctl, PasswordOfAnotherUserOrRefusedLeavesTheLogon)
{
    log_on("ALICE", "old", "WORKGROUP");

    dos64_net_password change = change_of("BOB", "a", "b");

    ASSERT_EQ(
        netctl_send(&remote, FSCTL_ARG_NULL, FSCTL_FUNC_NET_PASSWORD, &change, sizeof(change), nullptr, 0, nullptr), 0);
    EXPECT_STREQ(seen.change.user, "BOB");
    EXPECT_STREQ(logon.password, "old");

    // A wrong old password: the server's error, as it is.
    seen.refuse = DOS64_E_NETWORK_ACCESS_DENIED;
    change      = change_of("", "wrong", "new");
    EXPECT_EQ(
        netctl_send(&remote, FSCTL_ARG_NULL, FSCTL_FUNC_NET_PASSWORD, &change, sizeof(change), nullptr, 0, nullptr),
        DOS64_E_NETWORK_ACCESS_DENIED);
    EXPECT_STREQ(logon.password, "old");
}

TEST_F(Netctl, PasswordWithoutAUserNorALogonIsRefused)
{
    dos64_net_password change = change_of("", "old", "new");

    EXPECT_EQ(
        netctl_send(&remote, FSCTL_ARG_NULL, FSCTL_FUNC_NET_PASSWORD, &change, sizeof(change), nullptr, 0, nullptr),
        ERROR_INVALID_PARAMETER);
    EXPECT_EQ(
        netctl_send(&remote, FSCTL_ARG_NULL, FSCTL_FUNC_NET_PASSWORD, &change, sizeof(change) - 1, nullptr, 0, nullptr),
        ERROR_INVALID_PARAMETER);
    EXPECT_EQ(seen.calls, 0);
}

TEST_F(Netctl, ServerTimeGivesTheServersNameAlone)
{
    char          server[] = "\\\\SERVER\\SHARE";
    uint64_t      time     = 0;
    unsigned long length   = 0;

    ASSERT_EQ(netctl_send(&remote, FSCTL_ARG_NULL, FSCTL_FUNC_NET_SERVER_TIME, server, sizeof(server), &time,
                          sizeof(time), &length),
              0);
    EXPECT_EQ(seen.server, "SERVER");
    EXPECT_EQ(time, 0x01DB123456789ABCull);
    EXPECT_EQ(length, sizeof(time));

    char plain[] = "OTHER";

    ASSERT_EQ(netctl_send(&remote, FSCTL_ARG_NULL, FSCTL_FUNC_NET_SERVER_TIME, plain, sizeof(plain), &time,
                          sizeof(time), &length),
              0);
    EXPECT_EQ(seen.server, "OTHER");

    // A URL goes whole: its user, method and port are the FSD's to read.
    char url[] = "afp://alice;AUTH=DHX2@mac:548";

    ASSERT_EQ(netctl_send(&remote, FSCTL_ARG_NULL, FSCTL_FUNC_NET_SERVER_TIME, url, sizeof(url), &time, sizeof(time),
                          &length),
              0);
    EXPECT_EQ(seen.server, "afp://alice;AUTH=DHX2@mac:548");
}

TEST_F(Netctl, ServerTimeRefusesBadNamesAndAnswers)
{
    char          unended[3] = {'A', 'B', 'C'}, empty[] = "\\\\";
    uint64_t      time   = 0;
    unsigned long length = 0;

    EXPECT_EQ(netctl_send(&remote, FSCTL_ARG_NULL, FSCTL_FUNC_NET_SERVER_TIME, unended, sizeof(unended), &time,
                          sizeof(time), &length),
              ERROR_INVALID_PARAMETER);
    EXPECT_EQ(netctl_send(&remote, FSCTL_ARG_NULL, FSCTL_FUNC_NET_SERVER_TIME, empty, sizeof(empty), &time,
                          sizeof(time), &length),
              DOS64_E_BAD_NETWORK_PATH);
    EXPECT_EQ(seen.calls, 0);

    // An FSD that gives no FILETIME did not reach the server.
    char server[] = "SERVER";

    seen.time_length = 4;
    EXPECT_EQ(netctl_send(&remote, FSCTL_ARG_NULL, FSCTL_FUNC_NET_SERVER_TIME, server, sizeof(server), &time,
                          sizeof(time), &length),
              DOS64_E_BAD_NETWORK_PATH);
    EXPECT_EQ(length, 0u);
}