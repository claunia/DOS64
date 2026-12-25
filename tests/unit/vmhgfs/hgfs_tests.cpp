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
 * @file hgfs_tests.cpp
 * @brief Tests of VMware's guest RPC channel (drivers/vmware/guestrpc.c) and of the HGFS client (hgfs.c), against a
 * fake virtual machine.
 */

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "fake_vmware.h"

namespace
{
/** The guest RPC transport of the driver, written again here over the test's channel. */
struct Rpc
{
    guestrpc_channel channel;

    static bool Call(void *context, uint8_t *packet, size_t length, size_t size, size_t *reply_length)
    {
        Rpc     *rpc = static_cast<Rpc *>(context);
        uint8_t *at  = packet - 2;
        size_t   got = 0;

        at[0] = 'f', at[1] = ' ';

        if(!guestrpc_send(&rpc->channel, at, length + 2) || !guestrpc_receive(&rpc->channel, at, size + 2, &got) ||
           got < 2 || at[0] != '1')
            return false;

        *reply_length = got - 2;
        return true;
    }
};

class Hgfs : public ::testing::Test
{
protected:
    FakeVmware           vm;
    Rpc                  rpc;
    std::vector<uint8_t> buffer = std::vector<uint8_t>(HGFS_HEADROOM + 65536);
    hgfs_client          client;

    void SetUp() override
    {
        vm.Dir("docs");
        vm.File("docs/readme.txt", "Hello from the host");
        vm.Dir("docs/Sub Dir");
        vm.File("docs/Sub Dir/inner.txt", "inner");
        vm.Dir("photos");
    }

    void Connect()
    {
        ASSERT_TRUE(guestrpc_open(vm.Port(), GUESTRPC_RPCI, &rpc.channel));

        hgfs_transport transport = {Rpc::Call, &rpc};

        hgfs_init(&client, &transport, buffer.data(), buffer.size());
    }

    void ChangeFiles()
    {
        uint32_t handle;
        char     data[64] = {0};
        uint32_t done;

        ASSERT_EQ(
            hgfs_open(&client, "docs\\readme.txt", HGFS_OPEN_MODE_READ_ONLY, HGFS_OPEN, HGFS_SHARE_READ, 0, 0, &handle),
            HGFS_STATUS_SUCCESS);
        ASSERT_EQ(hgfs_read(&client, handle, 6, data, sizeof(data), &done), HGFS_STATUS_SUCCESS);
        EXPECT_EQ(std::string(data, done), "from the host");
        ASSERT_EQ(hgfs_read(&client, handle, 100, data, sizeof(data), &done), HGFS_STATUS_SUCCESS);
        EXPECT_EQ(done, 0u);
        EXPECT_EQ(hgfs_close(&client, handle), HGFS_STATUS_SUCCESS);

        // A new file, written past its end, then cut.
        ASSERT_EQ(
            hgfs_open(&client, "docs\\new.txt", HGFS_OPEN_MODE_READ_WRITE, HGFS_OPEN_CREATE_SAFE, 0, 0, 6, &handle),
            HGFS_STATUS_SUCCESS);
        ASSERT_EQ(hgfs_write(&client, handle, 0, "written", 7, &done), HGFS_STATUS_SUCCESS);
        EXPECT_EQ(done, 7u);

        hgfs_attr size = {};

        size.mask = HGFS_ATTR_VALID_SIZE;
        size.size = 5;
        EXPECT_EQ(hgfs_setattr(&client, nullptr, handle, &size), HGFS_STATUS_SUCCESS);
        EXPECT_EQ(hgfs_close(&client, handle), HGFS_STATUS_SUCCESS);
        EXPECT_EQ(vm.nodes["docs/new.txt"].data, "writt");
        EXPECT_EQ(
            hgfs_open(&client, "docs\\new.txt", HGFS_OPEN_MODE_READ_WRITE, HGFS_OPEN_CREATE_SAFE, 0, 0, 6, &handle),
            HGFS_STATUS_FILE_EXISTS);

        hgfs_attr a;

        ASSERT_EQ(hgfs_getattr(&client, "docs\\new.txt", &a), HGFS_STATUS_SUCCESS);
        EXPECT_EQ(a.type, (uint32_t)HGFS_FILE_TYPE_REGULAR);
        EXPECT_EQ(a.size, 5u);
        EXPECT_EQ(a.owner_perms, 6);
        EXPECT_EQ(hgfs_getattr(&client, "docs\\none", &a), HGFS_STATUS_NO_SUCH_FILE_OR_DIR);

        EXPECT_EQ(hgfs_create_dir(&client, "docs\\Made", 0), HGFS_STATUS_SUCCESS);
        EXPECT_TRUE(vm.nodes["docs/Made"].directory);
        EXPECT_EQ(hgfs_rename(&client, "docs\\new.txt", "docs\\Made\\moved.txt"), HGFS_STATUS_SUCCESS);
        EXPECT_EQ(hgfs_rename(&client, "docs\\readme.txt", "docs\\Made\\moved.txt"), HGFS_STATUS_FILE_EXISTS);
        EXPECT_EQ(hgfs_delete(&client, "docs\\Made", true), HGFS_STATUS_DIR_NOT_EMPTY);
        EXPECT_EQ(hgfs_delete(&client, "docs\\Made\\moved.txt", false), HGFS_STATUS_SUCCESS);
        EXPECT_EQ(hgfs_delete(&client, "docs\\Made", true), HGFS_STATUS_SUCCESS);
        EXPECT_FALSE(vm.Has("docs/Made"));

        uint64_t free_bytes, total_bytes;

        ASSERT_EQ(hgfs_query_volume(&client, "docs", &free_bytes, &total_bytes), HGFS_STATUS_SUCCESS);
        EXPECT_EQ(free_bytes, 40ull << 20);
        EXPECT_EQ(total_bytes, 100ull << 20);
        EXPECT_EQ(vm.OpenHandles(), 0u);
    }

    std::vector<std::string> List(const char *path)
    {
        std::vector<std::string> names;
        uint32_t                 search;

        EXPECT_EQ(hgfs_search_open(&client, path, &search), HGFS_STATUS_SUCCESS);

        for(uint32_t i = 0;; i++)
        {
            hgfs_attr a;
            char      name[256];

            if(hgfs_search_read(&client, search, i, &a, name, sizeof(name)) != HGFS_STATUS_SUCCESS || !name[0]) break;

            names.push_back(name);
        }

        EXPECT_EQ(hgfs_search_close(&client, search), HGFS_STATUS_SUCCESS);
        return names;
    }
};
}  // namespace

TEST(GuestRpc, FindsTheBackdoorAndOpensAChannelWithCookies)
{
    FakeVmware       vm;
    guestrpc_channel channel;

    EXPECT_TRUE(guestrpc_present(vm.Port()));
    ASSERT_TRUE(guestrpc_open(vm.Port(), GUESTRPC_RPCI, &channel));
    EXPECT_EQ(channel.id, 1);
    EXPECT_EQ(channel.cookie_high, 0xC0FFEE01u);
    EXPECT_EQ(channel.cookie_low, 0x0BADF00Du);

    // Another protocol than RPCI is refused.
    guestrpc_channel other;

    EXPECT_FALSE(guestrpc_open(vm.Port(), 0x4F4C4354u, &other));

    guestrpc_close(&channel);
    EXPECT_EQ(vm.closed_channels, 1);
    EXPECT_EQ(vm.bad_cookies, 0);
}

TEST(GuestRpc, OpensWithoutCookiesWhereTheyAreRefused)
{
    FakeVmware       vm;
    guestrpc_channel channel;

    vm.cookies = false;
    ASSERT_TRUE(guestrpc_open(vm.Port(), GUESTRPC_RPCI, &channel));
    EXPECT_EQ(channel.cookie_high, 0u);

    char   reply[64];
    size_t length;

    EXPECT_TRUE(guestrpc_call(&channel, "f ", 2, reply, sizeof(reply), &length));
}

TEST(GuestRpc, IsNotFoundOnRealHardware)
{
    // A port no one answers reads all ones.
    guestrpc_port none = {[](void *, guestrpc_regs *r) { r->ax = 0xFFFFFFFF; }, nullptr, nullptr, nullptr};

    EXPECT_FALSE(guestrpc_present(&none));
}

TEST(GuestRpc, CarriesMessagesFourBytesAtATimeAndThroughTheHighBandwidthPort)
{
    for(bool high : {false, true})
    {
        FakeVmware       vm;
        guestrpc_channel channel;

        vm.high_bandwidth = high;
        ASSERT_TRUE(guestrpc_open(vm.Port(), GUESTRPC_RPCI, &channel));

        // An unknown command's answer begins "0 ".
        char   reply[64];
        size_t length;

        EXPECT_FALSE(guestrpc_call(&channel, "no such thing", 13, reply, sizeof(reply), &length));
        ASSERT_TRUE(guestrpc_send(&channel, "tools.whatever", 14));
        ASSERT_TRUE(guestrpc_receive(&channel, reply, sizeof(reply), &length));
        EXPECT_EQ(std::string(reply, length), "0 Unknown command");

        // Sizes that are and are not multiples of four.
        for(size_t n : {1u, 2u, 3u, 4u, 5u, 17u})
        {
            std::string message = "f " + std::string(n, 'x');

            EXPECT_TRUE(guestrpc_send(&channel, message.data(), message.size())) << n;
            EXPECT_EQ(vm.largest_request >= message.size(), true);
            ASSERT_TRUE(guestrpc_receive(&channel, reply, sizeof(reply), &length));
        }

        // An answer larger than the buffer is refused, and the channel goes on.
        ASSERT_TRUE(guestrpc_send(&channel, "tools.whatever", 14));
        EXPECT_FALSE(guestrpc_receive(&channel, reply, 4, &length));
        EXPECT_FALSE(guestrpc_call(&channel, "tools.whatever", 14, reply, sizeof(reply), &length));
        EXPECT_EQ(vm.bad_cookies, 0);
    }
}

TEST(GuestRpc, StartsAgainAfterACheckpoint)
{
    FakeVmware       vm;
    guestrpc_channel channel;

    vm.high_bandwidth = false;
    vm.checkpoint     = 2;  // The second payload step.
    ASSERT_TRUE(guestrpc_open(vm.Port(), GUESTRPC_RPCI, &channel));
    ASSERT_TRUE(guestrpc_send(&channel, "tools.whatever and more", 23));

    char   reply[64];
    size_t length;

    ASSERT_TRUE(guestrpc_receive(&channel, reply, sizeof(reply), &length));
    EXPECT_EQ(std::string(reply, length), "0 Unknown command");
}

TEST_F(Hgfs, OpensASessionAndListsTheShares)
{
    Connect();
    ASSERT_EQ(hgfs_create_session(&client), HGFS_STATUS_SUCCESS);
    EXPECT_TRUE(client.session);
    EXPECT_EQ(client.max_packet, (uint32_t)HGFS_LARGE_MAX);
    EXPECT_EQ(client.io_max, 61440u);
    EXPECT_EQ(vm.sessions_made, 1);

    EXPECT_EQ(List(""), (std::vector<std::string>{".", "..", "docs", "photos"}));
    EXPECT_EQ(List("docs"), (std::vector<std::string>{".", "..", "Sub Dir", "readme.txt"}));
    EXPECT_EQ(List("docs\\Sub Dir\\"), (std::vector<std::string>{".", "..", "inner.txt"}));

    hgfs_destroy_session(&client);
    EXPECT_EQ(vm.sessions_destroyed, 1);
    EXPECT_FALSE(client.session);
}

TEST_F(Hgfs, SpeaksTheOlderHeaderWithoutSessions)
{
    vm.sessions = false;
    Connect();
    EXPECT_NE(hgfs_create_session(&client), HGFS_STATUS_SUCCESS);
    EXPECT_FALSE(client.session);
    EXPECT_EQ(List("docs"), (std::vector<std::string>{".", "..", "Sub Dir", "readme.txt"}));
}

TEST_F(Hgfs, ReadsWritesAndChangesFilesInASession)
{
    Connect();
    ASSERT_EQ(hgfs_create_session(&client), HGFS_STATUS_SUCCESS);
    ChangeFiles();
}

TEST_F(Hgfs, ReadsWritesAndChangesFilesWithoutASession)
{
    vm.sessions = false;
    Connect();
    hgfs_create_session(&client);
    ChangeFiles();
}

TEST_F(Hgfs, MovesLargeFilesInPiecesThePacketsHold)
{
    std::string big(200000, '\0');

    for(size_t i = 0; i < big.size(); i++) big[i] = (char)(i * 13 % 251);

    vm.File("docs/big.bin", big);
    Connect();
    ASSERT_EQ(hgfs_create_session(&client), HGFS_STATUS_SUCCESS);

    uint32_t             handle, done;
    std::vector<uint8_t> data(big.size());
    size_t               at = 0;

    ASSERT_EQ(hgfs_open(&client, "docs\\big.bin", HGFS_OPEN_MODE_READ_ONLY, HGFS_OPEN, 0, 0, 0, &handle),
              HGFS_STATUS_SUCCESS);

    while(hgfs_read(&client, handle, at, data.data() + at, (uint32_t)(data.size() - at), &done) ==
              HGFS_STATUS_SUCCESS &&
          done)
        at += done;

    EXPECT_EQ(at, big.size());
    EXPECT_EQ(std::string(data.begin(), data.end()), big);
    EXPECT_LE(vm.largest_reply, (size_t)HGFS_LARGE_MAX + 2);
    hgfs_close(&client, handle);

    ASSERT_EQ(hgfs_open(&client, "docs\\copy.bin", HGFS_OPEN_MODE_WRITE_ONLY, HGFS_OPEN_CREATE, 0, 0, 6, &handle),
              HGFS_STATUS_SUCCESS);

    for(at = 0; at < big.size(); at += done)
        ASSERT_EQ(hgfs_write(&client, handle, at, big.data() + at, (uint32_t)(big.size() - at), &done),
                  HGFS_STATUS_SUCCESS);

    hgfs_close(&client, handle);
    EXPECT_EQ(vm.nodes["docs/copy.bin"].data, big);
    EXPECT_LE(vm.largest_request, (size_t)HGFS_LARGE_MAX + 2);
}

TEST_F(Hgfs, TellsALostSessionAndALostChannel)
{
    Connect();
    ASSERT_EQ(hgfs_create_session(&client), HGFS_STATUS_SUCCESS);

    hgfs_attr a;

    // The channel is gone: no reply comes.
    vm.Suspend();
    EXPECT_EQ(hgfs_getattr(&client, "docs", &a), HGFS_STATUS_LOST);

    // A new channel, but the old session: the host does not know it.
    ASSERT_TRUE(guestrpc_open(vm.Port(), GUESTRPC_RPCI, &rpc.channel));
    EXPECT_EQ(hgfs_getattr(&client, "docs", &a), HGFS_STATUS_STALE_SESSION);
    ASSERT_EQ(hgfs_create_session(&client), HGFS_STATUS_SUCCESS);
    EXPECT_EQ(hgfs_getattr(&client, "docs", &a), HGFS_STATUS_SUCCESS);

    // The shared folders turned off: the host answers "0 ".
    vm.enabled = false;
    EXPECT_EQ(hgfs_getattr(&client, "docs", &a), HGFS_STATUS_LOST);
}

TEST_F(Hgfs, RefusesNamesTooLong)
{
    Connect();

    std::string long_path(HGFS_NAME_MAX + 10, 'a');
    hgfs_attr   a;

    EXPECT_EQ(hgfs_getattr(&client, long_path.c_str(), &a), HGFS_STATUS_NAME_TOO_LONG);
    EXPECT_STREQ(hgfs_status_name(HGFS_STATUS_DIR_NOT_EMPTY), "directory not empty");
    EXPECT_STREQ(hgfs_status_name(HGFS_STATUS_LOST), "no reply");
}