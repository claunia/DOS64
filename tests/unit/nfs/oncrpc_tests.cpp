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
 * @file oncrpc_tests.cpp
 * @brief Tests of NFS.IFS's ONC RPC: calls' headers and credentials, record marking, and replies of every kind.
 */

#include <gtest/gtest.h>

#include <string>

#include "fake_transport.h"
#include "oncrpc.h"

namespace
{
constexpr uint32_t kXid = 0x1000;

/** A client on a fake connection, with buffers of the sizes given. */
struct Client
{
    FakeTransport        fake;
    std::vector<uint8_t> send, receive;
    oncrpc_client        client;

    explicit Client(const oncrpc_cred &cred = oncrpc_cred{}, size_t send_size = 1024, size_t receive_size = 1024)
        : send(send_size), receive(receive_size)
    { oncrpc_init(&client, &fake.transport, &cred, send.data(), send.size(), receive.data(), receive.size(), kXid); }

    /** Calls procedure 1 of program 100003's version 3, with one argument. */
    oncrpc_status Call(xdr_reader *results)
    {
        xdr_writer w;

        oncrpc_begin(&client, &w, 100003, 3, 1);
        xdr_put_u32(&w, 0xCAFE);
        return oncrpc_call(&client, &w, results);
    }
};

std::vector<uint32_t> Words(const std::vector<uint8_t> &bytes)
{
    std::vector<uint32_t> words;

    for(size_t i = 0; i + 3 < bytes.size(); i += 4)
        words.push_back((uint32_t)bytes[i] << 24 | (uint32_t)bytes[i + 1] << 16 | (uint32_t)bytes[i + 2] << 8 |
                        bytes[i + 3]);

    return words;
}

/** An accepted reply's words for @p xid, AUTH_NONE's verifier, then @p rest (the accept_stat and what follows). */
std::vector<uint32_t> Accepted(uint32_t xid, std::vector<uint32_t> rest)
{
    std::vector<uint32_t> words = {xid, ONCRPC_REPLY, ONCRPC_MSG_ACCEPTED, ONCRPC_AUTH_NONE, 0};

    words.insert(words.end(), rest.begin(), rest.end());
    return words;
}
}  // namespace

TEST(OncRpc, CallWithAuthNoneIsOneRecordOfRfc5531sHeader)
{
    Client     c;
    xdr_reader results;

    c.fake.GiveRecord(Accepted(kXid, {ONCRPC_SUCCESS}));
    ASSERT_EQ(c.Call(&results), ONCRPC_OK);

    EXPECT_EQ(Words(c.fake.sent), (std::vector<uint32_t>{
                                      ONCRPC_LAST_FRAGMENT | 44,  // The record's marker: one fragment of 44 bytes.
                                      kXid,
                                      ONCRPC_CALL,
                                      2,  // xid, CALL, RPC version 2
                                      100003,
                                      3,
                                      1,  // program, version, procedure
                                      ONCRPC_AUTH_NONE,
                                      0,  // credential
                                      ONCRPC_AUTH_NONE,
                                      0,       // verifier
                                      0xCAFE,  // the argument
                                  }));
    EXPECT_EQ(c.client.xid, kXid + 1);
}

TEST(OncRpc, AuthSysCredentialCarriesTheMachineUserAndGroups)
{
    oncrpc_cred    cred;
    const uint32_t groups[] = {27, 100};

    ASSERT_TRUE(oncrpc_cred_sys(&cred, 0x12345678, "dos64", 1000, 1001, groups, 2));

    uint8_t    buffer[128];
    xdr_writer w;

    xdr_writer_init(&w, buffer, sizeof(buffer));
    oncrpc_put_cred(&w, &cred);
    ASSERT_FALSE(w.failed);

    std::vector<uint8_t> bytes(buffer, buffer + w.at);

    EXPECT_EQ(bytes, (std::vector<uint8_t>{
                         0,    0,    0,    1,                                         // AUTH_SYS
                         0,    0,    0,    36,                                        // the body's length
                         0x12, 0x34, 0x56, 0x78,                                      // stamp
                         0,    0,    0,    5,    'd', 'o', 's', '6', '4', 0, 0, 0,    // machine name, padded
                         0,    0,    0x03, 0xE8,                                      // uid 1000
                         0,    0,    0x03, 0xE9,                                      // gid 1001
                         0,    0,    0,    2,    0,   0,   0,   27,  0,   0, 0, 100,  // two groups
                     }));
}

TEST(OncRpc, AuthSysLimitsTheMachineNameAndTheGroups)
{
    oncrpc_cred cred;
    uint32_t    groups[ONCRPC_GROUPS_MAX + 1] = {};
    std::string name(ONCRPC_MACHINE_NAME_MAX, 'm');

    EXPECT_TRUE(oncrpc_cred_sys(&cred, 0, name.c_str(), 0, 0, groups, ONCRPC_GROUPS_MAX));
    EXPECT_FALSE(oncrpc_cred_sys(&cred, 0, (name + "m").c_str(), 0, 0, groups, 0));
    EXPECT_FALSE(oncrpc_cred_sys(&cred, 0, "dos64", 0, 0, groups, ONCRPC_GROUPS_MAX + 1));

    // The longest credential fits an opaque_auth's 400 bytes.
    uint8_t    buffer[512];
    xdr_writer w;

    ASSERT_TRUE(oncrpc_cred_sys(&cred, 0, name.c_str(), 0, 0, groups, ONCRPC_GROUPS_MAX));
    xdr_writer_init(&w, buffer, sizeof(buffer));
    oncrpc_put_cred(&w, &cred);
    EXPECT_LE(w.at - 8, (size_t)ONCRPC_AUTH_BODY_MAX);
}

TEST(OncRpc, ReplyInSeveralFragmentsIsPutTogether)
{
    Client               c;
    std::vector<uint8_t> reply;

    for(uint32_t word : Accepted(kXid, {ONCRPC_SUCCESS, 0x01020304, 0x05060708})) FakeTransport::Put(reply, word);

    // 10 bytes, an empty fragment, then the rest, the last marked.
    std::vector<uint8_t> wire;

    FakeTransport::Put(wire, 10);
    wire.insert(wire.end(), reply.begin(), reply.begin() + 10);
    FakeTransport::Put(wire, 0);
    FakeTransport::Put(wire, ONCRPC_LAST_FRAGMENT | (uint32_t)(reply.size() - 10));
    wire.insert(wire.end(), reply.begin() + 10, reply.end());
    c.fake.Give(wire.data(), wire.size());

    xdr_reader results;

    ASSERT_EQ(c.Call(&results), ONCRPC_OK);
    EXPECT_EQ(xdr_get_u32(&results), 0x01020304u);
    EXPECT_EQ(xdr_get_u32(&results), 0x05060708u);
    EXPECT_FALSE(results.failed);
    EXPECT_EQ(results.at, results.size);
    EXPECT_EQ(c.fake.read, wire.size());
}

TEST(OncRpc, RecordLargerThanTheBufferIsRefused)
{
    Client c(oncrpc_cred{}, 1024, 32);

    c.fake.GiveRecord(Accepted(kXid, {ONCRPC_SUCCESS, 1, 2, 3, 4, 5}));  // 44 bytes.

    xdr_reader results;

    EXPECT_EQ(c.Call(&results), ONCRPC_E_TOO_LARGE);
    EXPECT_TRUE(results.failed);
}

TEST(OncRpc, FragmentsTooLargeTogetherAreRefused)
{
    FakeTransport        fake;
    std::vector<uint8_t> wire;
    uint8_t              buffer[8];
    size_t               length;

    FakeTransport::Put(wire, 6);
    wire.insert(wire.end(), 6, 0);
    FakeTransport::Put(wire, ONCRPC_LAST_FRAGMENT | 6);
    wire.insert(wire.end(), 6, 0);
    fake.Give(wire.data(), wire.size());

    EXPECT_EQ(oncrpc_receive_record(&fake.transport, buffer, sizeof(buffer), &length), ONCRPC_E_TOO_LARGE);
}

TEST(OncRpc, ConnectionEndingInARecordFailsTheTransport)
{
    Client               c;
    std::vector<uint8_t> wire;

    FakeTransport::Put(wire, ONCRPC_LAST_FRAGMENT | 24);
    FakeTransport::Put(wire, kXid);
    c.fake.Give(wire.data(), wire.size());

    xdr_reader results;

    EXPECT_EQ(c.Call(&results), ONCRPC_E_TRANSPORT);
}

TEST(OncRpc, SendRecordSplitsIntoFragments)
{
    FakeTransport fake;
    const uint8_t data[10] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};

    ASSERT_EQ(oncrpc_send_record(&fake.transport, data, sizeof(data), 4), ONCRPC_OK);
    EXPECT_EQ(fake.sent, (std::vector<uint8_t>{0, 0, 0, 4, 1, 2, 3, 4, 0, 0, 0, 4, 5, 6, 7, 8, 0x80, 0, 0, 2, 9, 10}));

    // And what is sent so is received as it was.
    uint8_t buffer[16];
    size_t  length;

    fake.Give(fake.sent.data(), fake.sent.size());
    ASSERT_EQ(oncrpc_receive_record(&fake.transport, buffer, sizeof(buffer), &length), ONCRPC_OK);
    ASSERT_EQ(length, sizeof(data));
    EXPECT_EQ(std::memcmp(buffer, data, sizeof(data)), 0);

    // An empty record is one empty last fragment.
    fake.sent.clear();
    ASSERT_EQ(oncrpc_send_record(&fake.transport, data, 0, 0), ONCRPC_OK);
    EXPECT_EQ(fake.sent, (std::vector<uint8_t>{0x80, 0, 0, 0}));
}

TEST(OncRpc, RepliesOfOtherTransactionsArePassedOver)
{
    Client c;

    c.fake.GiveRecord(Accepted(kXid - 1, {ONCRPC_SUCCESS, 111}));
    c.fake.GiveRecord(Accepted(kXid, {ONCRPC_SUCCESS, 222}));

    xdr_reader results;

    ASSERT_EQ(c.Call(&results), ONCRPC_OK);
    EXPECT_EQ(xdr_get_u32(&results), 222u);
}

TEST(OncRpc, EndlessRepliesOfOtherTransactionsGiveUp)
{
    Client c;

    for(int i = 0; i < 40; i++) c.fake.GiveRecord(Accepted(kXid + 100, {ONCRPC_SUCCESS}));

    xdr_reader results;

    EXPECT_EQ(c.Call(&results), ONCRPC_E_BAD_REPLY);
}

TEST(OncRpc, AcceptedErrorsAreTold)
{
    struct
    {
        std::vector<uint32_t> rest;
        oncrpc_status         status;
    } cases[] = {
        {{ONCRPC_PROG_UNAVAIL}, ONCRPC_E_PROG_UNAVAIL},
        {{ONCRPC_PROC_UNAVAIL}, ONCRPC_E_PROC_UNAVAIL},
        {{ONCRPC_GARBAGE_ARGS}, ONCRPC_E_GARBAGE_ARGS},
        {  {ONCRPC_SYSTEM_ERR},   ONCRPC_E_SYSTEM_ERR},
        {                  {6},    ONCRPC_E_BAD_REPLY},
    };

    for(const auto &test : cases)
    {
        Client     c;
        xdr_reader results;

        c.fake.GiveRecord(Accepted(kXid, test.rest));
        EXPECT_EQ(c.Call(&results), test.status) << test.rest[0];
        EXPECT_TRUE(results.failed);
    }
}

TEST(OncRpc, ProgramMismatchGivesTheVersionsTheServerHas)
{
    Client     c;
    xdr_reader results;

    c.fake.GiveRecord(Accepted(kXid, {ONCRPC_PROG_MISMATCH, 2, 4}));
    EXPECT_EQ(c.Call(&results), ONCRPC_E_PROG_MISMATCH);
    EXPECT_EQ(c.client.low, 2u);
    EXPECT_EQ(c.client.high, 4u);

    // Without the versions, the reply is broken.
    Client broken;

    broken.fake.GiveRecord(Accepted(kXid, {ONCRPC_PROG_MISMATCH, 2}));
    EXPECT_EQ(broken.Call(&results), ONCRPC_E_BAD_REPLY);
}

TEST(OncRpc, DeniedRepliesAreTold)
{
    Client     c;
    xdr_reader results;

    c.fake.GiveRecord({kXid, ONCRPC_REPLY, ONCRPC_MSG_DENIED, ONCRPC_RPC_MISMATCH, 2, 2});
    EXPECT_EQ(c.Call(&results), ONCRPC_E_RPC_MISMATCH);
    EXPECT_EQ(c.client.low, 2u);
    EXPECT_EQ(c.client.high, 2u);

    c.fake.GiveRecord({kXid + 1, ONCRPC_REPLY, ONCRPC_MSG_DENIED, ONCRPC_AUTH_ERROR, 5});  // AUTH_TOOWEAK
    EXPECT_EQ(c.Call(&results), ONCRPC_E_AUTH_ERROR);
    EXPECT_EQ(c.client.auth_stat, 5u);

    c.fake.GiveRecord({kXid + 2, ONCRPC_REPLY, ONCRPC_MSG_DENIED, 7});
    EXPECT_EQ(c.Call(&results), ONCRPC_E_BAD_REPLY);
}

TEST(OncRpc, BrokenRepliesAreRefused)
{
    xdr_reader results;

    // A call where a reply should be.
    Client call;

    call.fake.GiveRecord({kXid, ONCRPC_CALL, 2, 100003, 3, 0, 0, 0, 0, 0});
    EXPECT_EQ(call.Call(&results), ONCRPC_E_BAD_REPLY);

    // Neither accepted nor denied.
    Client neither;

    neither.fake.GiveRecord({kXid, ONCRPC_REPLY, 2});
    EXPECT_EQ(neither.Call(&results), ONCRPC_E_BAD_REPLY);

    // Cut short in the verifier.
    Client cut;

    cut.fake.GiveRecord({kXid, ONCRPC_REPLY, ONCRPC_MSG_ACCEPTED, ONCRPC_AUTH_NONE});
    EXPECT_EQ(cut.Call(&results), ONCRPC_E_BAD_REPLY);

    // A verifier's body over 400 bytes.
    Client big;

    big.fake.GiveRecord({kXid, ONCRPC_REPLY, ONCRPC_MSG_ACCEPTED, ONCRPC_AUTH_SHORT, 404});
    EXPECT_EQ(big.Call(&results), ONCRPC_E_BAD_REPLY);

    // Too short for a transaction id.
    Client empty;

    empty.fake.GiveRecord({});
    EXPECT_EQ(empty.Call(&results), ONCRPC_E_BAD_REPLY);
}

TEST(OncRpc, VerifiersWithABodyArePassedOver)
{
    Client     c;
    xdr_reader results;

    // AUTH_SHORT's verifier, which a server may send after AUTH_SYS, its body not used.
    c.fake.GiveRecord(
        {kXid, ONCRPC_REPLY, ONCRPC_MSG_ACCEPTED, ONCRPC_AUTH_SHORT, 8, 0xAAAA, 0xBBBB, ONCRPC_SUCCESS, 42});
    ASSERT_EQ(c.Call(&results), ONCRPC_OK);
    EXPECT_EQ(c.client.verifier_flavor, (uint32_t)ONCRPC_AUTH_SHORT);
    EXPECT_EQ(xdr_get_u32(&results), 42u);
}

TEST(OncRpc, CallTooLargeIsNotSent)
{
    Client     c(oncrpc_cred{}, 40);
    xdr_reader results;

    EXPECT_EQ(c.Call(&results), ONCRPC_E_TOO_LARGE);
    EXPECT_TRUE(c.fake.sent.empty());
}

TEST(OncRpc, StatusesHaveNames)
{
    EXPECT_STREQ(oncrpc_status_name(ONCRPC_OK), "success");
    EXPECT_STREQ(oncrpc_status_name(ONCRPC_E_AUTH_ERROR), "authentication error");
    EXPECT_STREQ(oncrpc_status_name((oncrpc_status)99), "unknown");
}