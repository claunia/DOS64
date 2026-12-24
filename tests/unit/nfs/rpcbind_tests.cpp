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
 * @file rpcbind_tests.cpp
 * @brief Tests of NFS.IFS's portmapper and rpcbind calls, on exchanges recorded with a real rpcbind.
 */

#include <gtest/gtest.h>

#include "fake_transport.h"
#include "rpcbind.h"
#include "rpcbind_exchanges.h"

using namespace rpcbind_exchanges;

namespace
{
constexpr uint32_t kFirstXid = 0x44530001;  // The recording's first transaction id.

/** A client on a fake connection, as the recording's was: AUTH_NONE, its transaction ids from @p xid. */
struct Client
{
    FakeTransport fake;
    uint8_t       send[1024], receive[1024];
    oncrpc_client client;

    explicit Client(uint32_t xid)
    {
        oncrpc_cred none = {};

        oncrpc_init(&client, &fake.transport, &none, send, sizeof(send), receive, sizeof(receive), xid);
    }

    template <size_t N>
    bool Sent(const uint8_t (&call)[N]) const
    { return fake.sent == std::vector<uint8_t>(call, call + N); }
};
}  // namespace

TEST(Rpcbind, GetportOfARegisteredProgram)
{
    Client   c(kFirstXid);
    uint16_t port = 0;

    c.fake.Give(kGetportPortmapperReply);
    ASSERT_EQ(rpcbind_getport(&c.client, RPCBIND_PROGRAM, 2, &port), ONCRPC_OK);
    EXPECT_TRUE(c.Sent(kGetportPortmapperCall));
    EXPECT_EQ(port, 111);
}

TEST(Rpcbind, GetportOfAProgramNotRegisteredIsZero)
{
    Client   c(kFirstXid + 1);
    uint16_t port = 99;

    c.fake.Give(kGetportUnregisteredReply);
    ASSERT_EQ(rpcbind_getport(&c.client, 100003, 3, &port), ONCRPC_OK);
    EXPECT_TRUE(c.Sent(kGetportUnregisteredCall));
    EXPECT_EQ(port, 0);
}

TEST(Rpcbind, GetaddrGivesAUniversalAddress)
{
    char     uaddr[RPCBIND_UADDR_MAX];
    uint16_t port = 0;

    Client v4(kFirstXid + 2);

    v4.fake.Give(kGetaddr4Reply);
    ASSERT_EQ(rpcbind_getaddr(&v4.client, 4, RPCBIND_PROGRAM, 4, uaddr, sizeof(uaddr), &port), ONCRPC_OK);
    EXPECT_TRUE(v4.Sent(kGetaddr4Call));
    EXPECT_STREQ(uaddr, "127.0.0.1.0.111");
    EXPECT_EQ(port, 111);

    Client v3(kFirstXid + 3);

    port = 0;
    v3.fake.Give(kGetaddr3Reply);
    ASSERT_EQ(rpcbind_getaddr(&v3.client, 3, RPCBIND_PROGRAM, 3, uaddr, sizeof(uaddr), &port), ONCRPC_OK);
    EXPECT_TRUE(v3.Sent(kGetaddr3Call));
    EXPECT_STREQ(uaddr, "127.0.0.1.0.111");
    EXPECT_EQ(port, 111);
}

TEST(Rpcbind, GetaddrOfAProgramNotRegisteredIsEmpty)
{
    Client   c(kFirstXid + 4);
    char     uaddr[RPCBIND_UADDR_MAX] = "x";
    uint16_t port                     = 99;

    c.fake.Give(kGetaddr4UnregisteredReply);
    ASSERT_EQ(rpcbind_getaddr(&c.client, 4, 100003, 3, uaddr, sizeof(uaddr), &port), ONCRPC_OK);
    EXPECT_TRUE(c.Sent(kGetaddr4UnregisteredCall));
    EXPECT_STREQ(uaddr, "");
    EXPECT_EQ(port, 0);
}

TEST(Rpcbind, RecordedErrors)
{
    xdr_writer w;
    xdr_reader r;

    // A version rpcbind has not: it has 2 to 4.
    Client mismatch(kFirstXid + 5);

    mismatch.fake.Give(kProgMismatchReply);
    oncrpc_begin(&mismatch.client, &w, RPCBIND_PROGRAM, 9, 0);
    EXPECT_EQ(oncrpc_call(&mismatch.client, &w, &r), ONCRPC_E_PROG_MISMATCH);
    EXPECT_TRUE(mismatch.Sent(kProgMismatchCall));
    EXPECT_EQ(mismatch.client.low, 2u);
    EXPECT_EQ(mismatch.client.high, 4u);

    Client procedure(kFirstXid + 6);

    procedure.fake.Give(kProcUnavailReply);
    oncrpc_begin(&procedure.client, &w, RPCBIND_PROGRAM, 2, 99);
    EXPECT_EQ(oncrpc_call(&procedure.client, &w, &r), ONCRPC_E_PROC_UNAVAIL);
    EXPECT_TRUE(procedure.Sent(kProcUnavailCall));

    // rpcbind answers for its own program only.
    Client program(kFirstXid + 7);

    program.fake.Give(kProgUnavailReply);
    oncrpc_begin(&program.client, &w, 123456, 1, 0);
    EXPECT_EQ(oncrpc_call(&program.client, &w, &r), ONCRPC_E_PROG_UNAVAIL);
    EXPECT_TRUE(program.Sent(kProgUnavailCall));
}

TEST(Rpcbind, RecordedAuthSys)
{
    oncrpc_cred    sys;
    const uint32_t groups[] = {27, 100};
    xdr_writer     w;
    xdr_reader     r;

    ASSERT_TRUE(oncrpc_cred_sys(&sys, 0x12345678, "dos64", 1000, 1000, groups, 2));

    // NULL with AUTH_SYS's credential, which rpcbind takes.
    Client null(kFirstXid + 8);

    null.client.cred = sys;
    null.fake.Give(kNullAuthSysReply);
    oncrpc_begin(&null.client, &w, RPCBIND_PROGRAM, 2, PMAPPROC_NULL);
    EXPECT_EQ(oncrpc_call(&null.client, &w, &r), ONCRPC_OK);
    EXPECT_TRUE(null.Sent(kNullAuthSysCall));
    EXPECT_EQ(r.at, r.size);

    // The same with a flavour rpcbind does not know: AUTH_REJECTEDCRED.
    Client refused(kFirstXid + 10);

    refused.client.cred = sys;
    refused.fake.Give(kAuthErrorReply);
    oncrpc_begin(&refused.client, &w, RPCBIND_PROGRAM, 2, PMAPPROC_NULL);
    refused.send[4 + 24 + 3] = 99;
    EXPECT_EQ(oncrpc_call(&refused.client, &w, &r), ONCRPC_E_AUTH_ERROR);
    EXPECT_TRUE(refused.Sent(kAuthErrorCall));
    EXPECT_EQ(refused.client.auth_stat, 2u);
}

TEST(Rpcbind, FindPortFallsBackToGetaddrWithoutVersion2)
{
    Client   c(0x100);
    uint16_t port = 0;

    // A server with rpcbind 3 and 4 only.
    c.fake.GiveRecord({0x100, ONCRPC_REPLY, ONCRPC_MSG_ACCEPTED, ONCRPC_AUTH_NONE, 0, ONCRPC_PROG_MISMATCH, 3, 4});

    // "10.0.0.1.8.1": port 2049.
    std::vector<uint32_t> reply = {0x101, ONCRPC_REPLY, ONCRPC_MSG_ACCEPTED, ONCRPC_AUTH_NONE, 0, ONCRPC_SUCCESS, 12};
    const char            text[12] = {'1', '0', '.', '0', '.', '0', '.', '1', '.', '8', '.', '1'};

    for(int i = 0; i < 12; i += 4)
        reply.push_back((uint32_t)(uint8_t)text[i] << 24 | (uint32_t)(uint8_t)text[i + 1] << 16 |
                        (uint32_t)(uint8_t)text[i + 2] << 8 | (uint8_t)text[i + 3]);

    c.fake.GiveRecord(reply);
    ASSERT_EQ(rpcbind_find_port(&c.client, 100003, 3, &port), ONCRPC_OK);
    EXPECT_EQ(port, 2049);

    // The second call was GETADDR of rpcbind 4.
    xdr_reader r;

    xdr_reader_init(&r, c.fake.sent.data(), c.fake.sent.size());
    xdr_skip(&r, 4 + 40 + 16);  // The first call's marker, header and arguments.
    xdr_skip(&r, 4);            // The second's marker.
    EXPECT_EQ(xdr_get_u32(&r), 0x101u);
    xdr_skip(&r, 8);
    EXPECT_EQ(xdr_get_u32(&r), (uint32_t)RPCBIND_PROGRAM);
    EXPECT_EQ(xdr_get_u32(&r), 4u);
    EXPECT_EQ(xdr_get_u32(&r), (uint32_t)RPCBPROC_GETADDR);
}

TEST(Rpcbind, FindPortTriesVersion3AfterVersion4)
{
    Client   c(0x200);
    uint16_t port = 0;

    c.fake.GiveRecord({0x200, ONCRPC_REPLY, ONCRPC_MSG_ACCEPTED, ONCRPC_AUTH_NONE, 0, ONCRPC_PROG_MISMATCH, 3, 3});
    c.fake.GiveRecord({0x201, ONCRPC_REPLY, ONCRPC_MSG_ACCEPTED, ONCRPC_AUTH_NONE, 0, ONCRPC_PROG_MISMATCH, 3, 3});
    c.fake.Give(kGetaddr3Reply);
    // The recorded reply's transaction id is the recording's: made this client's third, 0x202.
    std::vector<uint8_t> &incoming = c.fake.incoming;
    size_t                at       = incoming.size() - sizeof(kGetaddr3Reply) + 4;

    incoming[at] = 0, incoming[at + 1] = 0, incoming[at + 2] = 0x02, incoming[at + 3] = 0x02;

    ASSERT_EQ(rpcbind_find_port(&c.client, RPCBIND_PROGRAM, 3, &port), ONCRPC_OK);
    EXPECT_EQ(port, 111);
}

TEST(Rpcbind, OtherErrorsAreNotRetried)
{
    Client   c(0x300);
    uint16_t port = 1;

    c.fake.GiveRecord({0x300, ONCRPC_REPLY, ONCRPC_MSG_ACCEPTED, ONCRPC_AUTH_NONE, 0, ONCRPC_PROG_UNAVAIL});
    EXPECT_EQ(rpcbind_find_port(&c.client, 100003, 3, &port), ONCRPC_E_PROG_UNAVAIL);
    EXPECT_EQ(port, 0);
    EXPECT_EQ(c.client.xid, 0x301u);
}

TEST(Rpcbind, GetportRefusesAPortOver65535)
{
    Client   c(0x400);
    uint16_t port = 1;

    c.fake.GiveRecord({0x400, ONCRPC_REPLY, ONCRPC_MSG_ACCEPTED, ONCRPC_AUTH_NONE, 0, ONCRPC_SUCCESS, 0x10000});
    EXPECT_EQ(rpcbind_getport(&c.client, 100003, 3, &port), ONCRPC_E_BAD_REPLY);
    EXPECT_EQ(port, 0);
}

TEST(Rpcbind, UniversalAddressesPorts)
{
    uint16_t port = 0;

    EXPECT_TRUE(rpcbind_uaddr_port("127.0.0.1.0.111", &port));
    EXPECT_EQ(port, 111);
    EXPECT_TRUE(rpcbind_uaddr_port("192.168.1.20.8.1", &port));
    EXPECT_EQ(port, 2049);
    EXPECT_TRUE(rpcbind_uaddr_port("::1.3.255", &port));
    EXPECT_EQ(port, 1023);
    EXPECT_TRUE(rpcbind_uaddr_port("fe80::1:2.255.255", &port));
    EXPECT_EQ(port, 65535);

    EXPECT_FALSE(rpcbind_uaddr_port("", &port));
    EXPECT_FALSE(rpcbind_uaddr_port("8.1", &port));   // No host.
    EXPECT_FALSE(rpcbind_uaddr_port(".8.1", &port));  // Still none.
    EXPECT_FALSE(rpcbind_uaddr_port("10.0.0.1.256.1", &port));
    EXPECT_FALSE(rpcbind_uaddr_port("10.0.0.1.8.", &port));
    EXPECT_FALSE(rpcbind_uaddr_port("10.0.0.1.8.1000", &port));
    EXPECT_FALSE(rpcbind_uaddr_port("10.0.0.1:2049", &port));
}