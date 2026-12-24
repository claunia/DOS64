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
 * @file nlm_tests.cpp
 * @brief Tests of NFS.IFS's NLM v4 and NSM calls, on exchanges recorded with nfs-ganesha and rpc.statd, and of how
 * NLM's answers become DOS errors.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "nfs3_exchanges.h"
#include "nlm.h"
#include "recorded_client.h"

#include <dos64/ifs.h>

using namespace nfs3_exchanges;

namespace
{
/** The handle of ganesha's lock.dat, as its READDIRPLUS gave it. */
nfs3_fh LockFile()
{
    xdr_reader r;
    nfs3_fh    fh = {};
    size_t     length;

    // NLM_TEST's arguments: the header, the cookie, exclusive, the caller's name, then the handle.
    xdr_reader_init(&r, kNlmTestDeniedCall + 4, sizeof(kNlmTestDeniedCall) - 4);
    xdr_skip(&r, 24);
    xdr_get_u32(&r);
    xdr_get_opaque(&r, ONCRPC_AUTH_BODY_MAX, &length);
    xdr_get_u32(&r);
    xdr_get_opaque(&r, ONCRPC_AUTH_BODY_MAX, &length);
    xdr_get_opaque(&r, NLM_NETOBJ_MAX, &length);
    xdr_get_u32(&r);
    xdr_skip(&r, 4 + xdr_padded(5));
    EXPECT_TRUE(nfs3_get_fh(&r, &fh));
    return fh;
}

/** The recording's two owners: A holds bytes 0 to 9, B asks for 5 to 14. */
struct Owners
{
    nfs3_fh   fh = LockFile();
    nlm_range a  = {"dos64", &fh, (const uint8_t *)"dos64:0000002a", 14, 42, 0, 10};
    nlm_range b  = {"dos64", &fh, (const uint8_t *)"dos64:0000002b", 14, 43, 5, 10};
};
}  // namespace

TEST(NlmRecorded, TheLockFileIsGaneshas)
{
    Owners o;

    EXPECT_EQ(o.fh.length, 64u);
}

TEST(NlmRecorded, Null)
{
    RecordedClient c;

    EXPECT_EQ(nlm_null(c.Play(kNlmNullCall, kNlmNullReply)), (uint32_t)NLM4_GRANTED);
    EXPECT_TRUE(c.AsRecorded());
}

TEST(NlmRecorded, MonitoredLockNeedsTheServersStatusMonitor)
{
    RecordedClient c;
    Owners         o;

    EXPECT_EQ(nlm_lock(c.Play(kNlmLockMonitoredCall, kNlmLockMonitoredReply), &o.a, true, false, false, 3),
              (uint32_t)NLM4_GRANTED);
    EXPECT_TRUE(c.AsRecorded());

    // Without an rpc.statd to reach, ganesha refuses it.
    EXPECT_EQ(nlm_lock(c.Play(kNlmLockMonitoredCall, kNlmLockMonitoredNoStatdReply), &o.a, true, false, false, 3),
              (uint32_t)NLM4_DENIED_NOLOCKS);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(nlm_error(NLM4_DENIED_NOLOCKS), ERROR_SHARING_BUFFER_EXCEEDED);
}

TEST(NlmRecorded, UnmonitoredLocksBetweenTwoOwners)
{
    RecordedClient c;
    Owners         o;
    nlm_holder     holder;

    EXPECT_EQ(nlm_nm_lock(c.Play(kNlmNmLockCall, kNlmNmLockReply), &o.a, true, false, false, 0),
              (uint32_t)NLM4_GRANTED);
    EXPECT_TRUE(c.AsRecorded());

    EXPECT_EQ(nlm_test(c.Play(kNlmTestDeniedCall, kNlmTestDeniedReply), &o.b, true, &holder), (uint32_t)NLM4_DENIED);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_TRUE(holder.exclusive);
    EXPECT_EQ(holder.svid, 42);
    EXPECT_EQ(holder.offset, 0u);
    EXPECT_EQ(holder.length, 10u);
    ASSERT_EQ(holder.owner_length, 14u);
    EXPECT_EQ(std::memcmp(holder.owner, "dos64:0000002a", 14), 0);

    EXPECT_EQ(nlm_nm_lock(c.Play(kNlmNmLockDeniedCall, kNlmNmLockDeniedReply), &o.b, true, false, false, 0),
              (uint32_t)NLM4_DENIED);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(nlm_error(NLM4_DENIED), ERROR_LOCK_VIOLATION);

    EXPECT_EQ(nlm_unlock(c.Play(kNlmUnlockCall, kNlmUnlockReply), &o.a), (uint32_t)NLM4_GRANTED);
    EXPECT_TRUE(c.AsRecorded());

    EXPECT_EQ(nlm_test(c.Play(kNlmTestGrantedCall, kNlmTestGrantedReply), &o.b, true, &holder), (uint32_t)NLM4_GRANTED);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(holder.owner_length, 0u);

    EXPECT_EQ(nlm_nm_lock(c.Play(kNlmNmLockSharedCall, kNlmNmLockSharedReply), &o.b, false, false, false, 0),
              (uint32_t)NLM4_GRANTED);
    EXPECT_TRUE(c.AsRecorded());

    EXPECT_EQ(nlm_cancel(c.Play(kNlmCancelCall, kNlmCancelReply), &o.b, false, false), (uint32_t)NLM4_GRANTED);
    EXPECT_TRUE(c.AsRecorded());

    EXPECT_EQ(nlm_unlock(c.Play(kNlmUnlockSharedCall, kNlmUnlockSharedReply), &o.b), (uint32_t)NLM4_GRANTED);
    EXPECT_TRUE(c.AsRecorded());
}

TEST(NlmRecorded, FreeAllFreesTheMachinesUnmonitoredLocks)
{
    RecordedClient c;
    Owners         o;
    nlm_holder     holder;

    EXPECT_EQ(
        nlm_nm_lock(c.Play(kNlmNmLockBeforeFreeAllCall, kNlmNmLockBeforeFreeAllReply), &o.a, true, false, false, 0),
        (uint32_t)NLM4_GRANTED);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(nlm_free_all(c.Play(kNlmFreeAllCall, kNlmFreeAllReply), "dos64", 5), (uint32_t)NLM4_GRANTED);
    EXPECT_TRUE(c.AsRecorded());

    // A's lock is gone: B could take it.
    EXPECT_EQ(nlm_test(c.Play(kNlmTestAfterFreeAllCall, kNlmTestAfterFreeAllReply), &o.b, true, &holder),
              (uint32_t)NLM4_GRANTED);
    EXPECT_TRUE(c.AsRecorded());
}

TEST(NlmRecorded, NsmNotify)
{
    RecordedClient c;

    EXPECT_EQ(nsm_notify(c.Play(kNsmNotifyCall, kNsmNotifyReply), "dos64", 1766577601), (uint32_t)NLM4_GRANTED);
    EXPECT_TRUE(c.AsRecorded());
}

TEST(Nlm, AReplyWithAnotherCookieIsABadReply)
{
    RecordedClient c;
    Owners         o;

    // UNLOCK's reply, its cookie's last byte changed.
    std::vector<uint8_t> reply(kNlmUnlockReply, kNlmUnlockReply + sizeof(kNlmUnlockReply));

    reply[4 + 24 + 4 + 3] ^= 1;
    c.Play(kNlmUnlockCall, kNlmUnlockReply);
    c.fake.incoming = reply;
    EXPECT_EQ(nlm_unlock(&c.client, &o.a), NFS3_E_RPC + ONCRPC_E_BAD_REPLY);
}

TEST(Nlm, AServerWithoutLockManager)
{
    EXPECT_EQ(nlm_error(NFS3_E_RPC + ONCRPC_E_PROG_UNAVAIL), ERROR_NOT_SUPPORTED);
    EXPECT_EQ(nlm_error(NFS3_E_RPC + ONCRPC_E_PROG_MISMATCH), ERROR_NOT_SUPPORTED);
    EXPECT_EQ(nlm_error(NFS3_E_RPC + ONCRPC_E_TRANSPORT), ERROR_NOT_READY);
}

TEST(Nlm, ErrorsAsDos)
{
    const struct
    {
        uint32_t status;
        int      error;
    } cases[] = {
        {            NLM4_GRANTED,                             0},
        {             NLM4_DENIED,          ERROR_LOCK_VIOLATION},
        {     NLM4_DENIED_NOLOCKS, ERROR_SHARING_BUFFER_EXCEEDED},
        {            NLM4_BLOCKED,          ERROR_LOCK_VIOLATION},
        {NLM4_DENIED_GRACE_PERIOD,          ERROR_LOCK_VIOLATION},
        {            NLM4_DEADLCK,          ERROR_LOCK_VIOLATION},
        {               NLM4_ROFS,           ERROR_WRITE_PROTECT},
        {           NLM4_STALE_FH,          ERROR_INVALID_HANDLE},
        {               NLM4_FBIG,       ERROR_INVALID_PARAMETER},
        {             NLM4_FAILED,             ERROR_GEN_FAILURE},
        {                      99,             ERROR_GEN_FAILURE}
    };

    for(const auto &test : cases) EXPECT_EQ(nlm_error(test.status), test.error) << test.status;

    EXPECT_STREQ(nlm_status_name(NLM4_DENIED_GRACE_PERIOD), "NLM4_DENIED_GRACE_PERIOD");
    EXPECT_STREQ(nlm_status_name(99), "unknown");
}