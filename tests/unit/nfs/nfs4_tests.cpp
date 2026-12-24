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
 * @file nfs4_tests.cpp
 * @brief Tests of NFS.IFS's NFSv4.0 and 4.1 calls, on exchanges recorded with nfs-ganesha and nfs4j, and of how their
 * names and errors become DOS64's.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "fake_transport.h"
#include "nfs4.h"
#include "nfs4_exchanges.h"
#include "recorded_client.h"

#include <dos64/ifs.h>

using namespace nfs4_exchanges;

namespace
{
const nfs4_names kNames = {"dos64.test", "claunia", "wheel", 1000, 10, 0xfffffffe};

nfs4_owner Owner(const char *text)
{
    nfs4_owner owner = {};

    owner.length = (uint32_t)std::strlen(text);
    std::memcpy(owner.data, text, owner.length);
    return owner;
}

/** A scenario's exchanges, played in the order they were recorded, each call checked byte for byte. */
class Replay
{
public:
    explicit Replay(const std::string &scenario, uint32_t minor) : name(scenario)
    {
        for(const Exchange &e : kExchanges)
            if(name == e.scenario) steps.push_back(&e);

        const uint8_t *verifier = nullptr;

        for(const Verifier &v : kVerifiers)
            if(name == v.scenario) verifier = v.bytes;

        oncrpc_cred cred = RecordedCred(0);

        oncrpc_init(&rpc, &fake.transport, &cred, send.data(), send.size(), receive.data(), receive.size(), 0);
        nfs4_init(&client, &rpc, minor, &kNames, ("DOS64 dos64 " + name).c_str(), verifier);
    }

    /** Gives @p step's reply: false once the scenario's recording has ended. */
    bool Play(const char *step)
    {
        if(next >= steps.size()) return false;

        const Exchange *e = steps[next++];

        EXPECT_STREQ(e->step, step);
        expected.assign(e->call, e->call + e->call_size);
        fake.sent.clear();
        fake.incoming.assign(e->reply, e->reply + e->reply_size);
        fake.read = 0;
        rpc.xid   = (uint32_t)e->call[4] << 24 | (uint32_t)e->call[5] << 16 | (uint32_t)e->call[6] << 8 | e->call[7];
        return true;
    }

    bool AsRecorded() const { return fake.sent == expected && fake.read == fake.incoming.size(); }

    std::string                   name;
    std::vector<const Exchange *> steps;
    size_t                        next = 0;
    FakeTransport                 fake;
    std::vector<uint8_t>          send = std::vector<uint8_t>(70000), receive = std::vector<uint8_t>(70000);
    std::vector<uint8_t>          expected;
    oncrpc_client                 rpc;
    nfs4_client                   client;
};

#define STEP(step, expression) \
    if(!r.Play(step)) return;  \
    status = (expression);     \
    EXPECT_TRUE(r.AsRecorded()) << r.name << " " << step;

bool PrintEntry(void *context, const nfs3_entry *entry)
{
    static_cast<std::vector<nfs3_entry> *>(context)->push_back(*entry);
    return true;
}

/** The recorder's scenario, as it made it: every server's answers checked where they tell something. */
void Scenario(const std::string &name, uint32_t minor, bool ganesha, bool listing)
{
    Replay       r(name, minor);
    nfs4_client *c = &r.client;
    uint32_t     status;
    nfs3_fh      root, dir, fh, link;
    nfs3_fattr   a;

    STEP("Null", nfs4_null(&r.rpc));
    EXPECT_EQ(status, NFS4_OK);
    STEP("Establish", nfs4_establish(c));
    EXPECT_EQ(status, NFS4_OK);
    EXPECT_TRUE(c->established);

    if(minor)
    {
        // A session of one slot, as large as the client's buffers, its first sequence id used by RECLAIM_COMPLETE.
        EXPECT_EQ(c->max_request, 69996u);
        EXPECT_EQ(c->max_response, 70000u);
        EXPECT_EQ(c->sequence, 2u);
    }

    STEP("LookupPath", nfs4_lookup_path(c, "/export", &root, &a));
    EXPECT_EQ(status, NFS4_OK);
    EXPECT_EQ(a.type, (uint32_t)NF4DIR);
    // ganesha's owner is "root@localdomain", nobody here; nfs4j's the number 1000, the user's.
    EXPECT_EQ(a.uid, ganesha ? kNames.nobody : 1000u);
    EXPECT_EQ(a.has_create, !ganesha);
    STEP("LookupPathMissing", nfs4_lookup_path(c, "/missing", &fh, &a));
    EXPECT_EQ(status, (uint32_t)NFS3ERR_NOENT);

    nfs4_fs_info info;

    STEP("FsInfo", nfs4_fs_info_of(c, &root, &info));
    EXPECT_EQ(status, NFS4_OK);
    EXPECT_EQ(info.lease_time, ganesha ? 60u : 90u);
    EXPECT_EQ(info.max_read, ganesha ? 67108864u : 16777216u);
    EXPECT_EQ(info.space_total == 0, ganesha);
    STEP("Getattr", nfs4_getattr(c, &root, &a));
    EXPECT_EQ(status, NFS4_OK);
    STEP("Mkdir", nfs4_mkdir(c, &root, "Long directory name", 0755, &dir, &a));
    EXPECT_EQ(status, NFS4_OK);
    EXPECT_EQ(a.type, (uint32_t)NF4DIR);
    EXPECT_EQ(a.mode, 0755u);
    STEP("MkdirExists", nfs4_mkdir(c, &root, "Long directory name", 0755, &fh, &a));
    EXPECT_EQ(status, (uint32_t)NFS3ERR_EXIST);

    nfs4_owner     oa = Owner("open A"), ob = Owner("open B"), oc = Owner("open C");
    nfs4_open_args args = {
        &dir, "A long file name.txt", nullptr, OPEN4_SHARE_ACCESS_BOTH, OPEN4_SHARE_DENY_NONE, NFS4_OPEN_GUARDED, 0644,
        &oa};
    nfs4_open_result ra, rb, rc;

    STEP("OpenCreate", nfs4_open(c, &args, &ra));
    EXPECT_EQ(status, NFS4_OK);
    EXPECT_EQ(ra.attr.type, (uint32_t)NF4REG);
    EXPECT_EQ(ra.attr.mode, 0644u);
    // 4.0's servers asked for OPEN_CONFIRM: OPEN and it each took a seqid; 4.1 counts none.
    EXPECT_EQ(oa.seqid, minor ? 0u : 2u);

    nfs4_open_args again = args;

    again.owner = &ob;
    STEP("OpenCreateExists", nfs4_open(c, &again, &rb));
    // nfs4j's GUARDED OPEN takes a file that exists.
    EXPECT_EQ(status, ganesha ? (uint32_t)NFS3ERR_EXIST : (uint32_t)NFS4_OK);

    uint8_t  data[256], verifier[8], committed_verifier[8], buffer[4096];
    uint32_t written, committed, got;
    bool     eof;

    for(int i = 0; i < 256; i++) data[i] = (uint8_t)i;

    STEP("WriteUnstable",
         nfs4_write(c, &ra.fh, &ra.stateid, 0, data, 200, NFS4_UNSTABLE, &written, &committed, verifier));
    EXPECT_EQ(status, NFS4_OK);
    EXPECT_EQ(written, 200u);
    EXPECT_EQ(committed, ganesha ? (uint32_t)NFS4_UNSTABLE : (uint32_t)NFS4_FILE_SYNC);
    STEP("WriteFileSync",
         nfs4_write(c, &ra.fh, &ra.stateid, 200, data, 56, NFS4_FILE_SYNC, &written, &committed, verifier));
    EXPECT_EQ(status, NFS4_OK);
    EXPECT_EQ(committed, (uint32_t)NFS4_FILE_SYNC);
    // nfs4j fails COMMIT with no result, and takes the next COMPOUND for a retry of it: sent again with the next
    // sequence id (the READ below), which the recording holds both of.
    STEP("Commit", nfs4_commit(c, &ra.fh, 0, 0, committed_verifier));
    EXPECT_EQ(status, ganesha ? (uint32_t)NFS4_OK : (uint32_t)NFS3ERR_SERVERFAULT);

    if(ganesha) EXPECT_EQ(std::memcmp(verifier, committed_verifier, 8), 0);

    STEP("Read", nfs4_read(c, &ra.fh, &ra.stateid, 0, sizeof(buffer), buffer, &got, &eof));
    EXPECT_EQ(status, NFS4_OK);
    EXPECT_EQ(got, 256u);
    EXPECT_TRUE(eof);
    EXPECT_EQ(std::memcmp(buffer, data, 200), 0);
    EXPECT_EQ(std::memcmp(buffer + 200, data, 56), 0);

    // Share reservations: B would deny writing, which A does.
    nfs4_open_args deny = {
        &dir, "A long file name.txt", nullptr, OPEN4_SHARE_ACCESS_READ, OPEN4_SHARE_DENY_WRITE, NFS4_OPEN_EXISTING, 0,
        &ob};

    STEP("OpenShareDenied", nfs4_open(c, &deny, &rb));
    EXPECT_EQ(status, (uint32_t)NFS4ERR_SHARE_DENIED);
    EXPECT_EQ(nfs4_error(status), ERROR_SHARING_VIOLATION);

    nfs4_open_args reader = {
        &dir, "A long file name.txt", nullptr, OPEN4_SHARE_ACCESS_BOTH, OPEN4_SHARE_DENY_NONE, NFS4_OPEN_EXISTING, 0,
        &oc};

    // 4.1 opens by handle (CLAIM_FH).
    if(minor)
    {
        reader.dir = nullptr;
        reader.fh  = &ra.fh;
    }

    STEP("OpenReader", nfs4_open(c, &reader, &rc));
    EXPECT_EQ(status, NFS4_OK);

    nfs4_lock_state l1 = {Owner("lock 1"), {}, false}, l2 = {Owner("lock 2"), {}, false};
    nfs4_denied     d = {};

    STEP("Lock", nfs4_lock(c, &ra.fh, &l1, &oa, &ra.stateid, true, 0, 10, &d));
    EXPECT_EQ(status, NFS4_OK);
    EXPECT_TRUE(l1.has_state);
    STEP("LockDenied", nfs4_lock(c, &ra.fh, &l2, &oc, &rc.stateid, true, 5, 10, &d));
    EXPECT_EQ(status, (uint32_t)NFS4ERR_DENIED);
    EXPECT_EQ(nfs4_error(status), ERROR_LOCK_VIOLATION);
    EXPECT_FALSE(l2.has_state);
    EXPECT_EQ(d.offset, 0u);
    EXPECT_EQ(d.length, 10u);
    EXPECT_TRUE(d.exclusive);

    // A 4.0 lock owner refused its first lock is another the next time, as its server may keep the first.
    EXPECT_EQ(l2.owner.data[5], minor ? '2' : '3');
    STEP("LocktDenied", nfs4_lockt(c, &ra.fh, &l2.owner, true, 5, 10, &d));
    EXPECT_EQ(status, (uint32_t)NFS4ERR_DENIED);

    {
        // A write lock through an open that does not write is refused; a read lock is not.
        nfs4_owner       od    = Owner("open D");
        nfs4_open_args   ronly = {&dir,
                                  "A long file name.txt",
                                  nullptr,
                                  OPEN4_SHARE_ACCESS_READ,
                                  OPEN4_SHARE_DENY_NONE,
                                  NFS4_OPEN_EXISTING,
                                  0,
                                  &od};
        nfs4_open_result rd;
        nfs4_lock_state  l3 = {Owner("lock R"), {}, false};

        STEP("OpenReadOnly", nfs4_open(c, &ronly, &rd));
        EXPECT_EQ(status, NFS4_OK);
        STEP("LockOpenMode", nfs4_lock(c, &ra.fh, &l3, &od, &rd.stateid, true, 40, 10, &d));
        EXPECT_EQ(status, (uint32_t)NFS4ERR_OPENMODE);
        STEP("LockSharedReadOnly", nfs4_lock(c, &ra.fh, &l3, &od, &rd.stateid, false, 40, 10, &d));
        EXPECT_EQ(status, NFS4_OK);
        STEP("LockuReadOnly", nfs4_locku(c, &ra.fh, &l3, 40, 10));
        EXPECT_EQ(status, NFS4_OK);
        STEP("ReleaseLockStateReadOnly", nfs4_release_lock_state(c, &l3));
        EXPECT_EQ(status, NFS4_OK);
        STEP("CloseReadOnly", nfs4_close(c, &ra.fh, &od, &rd.stateid));
        EXPECT_EQ(status, NFS4_OK);
    }

    STEP("LockAgain", nfs4_lock(c, &ra.fh, &l1, &oa, &ra.stateid, true, 20, 10, &d));
    EXPECT_EQ(status, NFS4_OK);
    STEP("Locku", nfs4_locku(c, &ra.fh, &l1, 0, 10));
    EXPECT_EQ(status, NFS4_OK);
    STEP("LockuAgain", nfs4_locku(c, &ra.fh, &l1, 20, 10));
    EXPECT_EQ(status, NFS4_OK);
    STEP("LockShared", nfs4_lock(c, &ra.fh, &l2, &oc, &rc.stateid, false, 5, 10, &d));
    EXPECT_EQ(status, NFS4_OK);
    // nfs4j denies a shared range another owner holds shared.
    STEP("LocktGranted", nfs4_lockt(c, &ra.fh, &l1.owner, false, 0, 100, &d));
    EXPECT_EQ(status, ganesha ? (uint32_t)NFS4_OK : (uint32_t)NFS4ERR_DENIED);
    STEP("LockuShared", nfs4_locku(c, &ra.fh, &l2, 5, 10));
    EXPECT_EQ(status, NFS4_OK);
    STEP("ReleaseLockState", nfs4_release_lock_state(c, &l1));
    EXPECT_EQ(status, NFS4_OK);
    EXPECT_FALSE(l1.has_state);
    STEP("ReleaseLockState2", nfs4_release_lock_state(c, &l2));
    EXPECT_EQ(status, NFS4_OK);
    STEP("CloseReader", nfs4_close(c, &ra.fh, &oc, &rc.stateid));
    EXPECT_EQ(status, NFS4_OK);
    STEP("Close", nfs4_close(c, &ra.fh, &oa, &ra.stateid));
    EXPECT_EQ(status, NFS4_OK);
    STEP("CloseAgain", nfs4_close(c, &ra.fh, &oa, &ra.stateid));

    nfs3_sattr ro    = {};
    nfs3_sattr mode  = {};
    nfs3_sattr times = {};
    nfs3_sattr size  = {};

    ro.set_mode     = true;
    ro.mode         = 0444;
    ro.set_mtime    = NFS3_SET_TO_CLIENT_TIME;
    ro.mtime        = {1766577600, 500000000};
    ro.set_atime    = NFS3_SET_TO_SERVER_TIME;
    mode.set_mode   = true;
    mode.mode       = 0444;
    times.set_mtime = NFS3_SET_TO_CLIENT_TIME;
    times.mtime     = {1766577600, 500000000};
    times.set_atime = NFS3_SET_TO_CLIENT_TIME;
    times.atime     = {1766577601, 0};
    size.set_size   = true;
    size.size       = 100;

    // nfs4j fails a SETATTR of times.
    STEP("Setattr", nfs4_setattr(c, &ra.fh, nullptr, &ro));
    EXPECT_EQ(status, ganesha ? (uint32_t)NFS4_OK : (uint32_t)NFS3ERR_SERVERFAULT);
    STEP("SetattrMode", nfs4_setattr(c, &ra.fh, nullptr, &mode));
    EXPECT_EQ(status, NFS4_OK);
    STEP("SetattrTimes", nfs4_setattr(c, &ra.fh, nullptr, &times));
    EXPECT_EQ(status, ganesha ? (uint32_t)NFS4_OK : (uint32_t)NFS3ERR_SERVERFAULT);
    STEP("SetattrSize", nfs4_setattr(c, &ra.fh, nullptr, &size));
    EXPECT_EQ(status, NFS4_OK);
    STEP("GetattrFile", nfs4_getattr(c, &ra.fh, &a));
    EXPECT_EQ(status, NFS4_OK);
    EXPECT_EQ(a.mode, 0444u);
    EXPECT_EQ(a.size, 100u);

    if(ganesha)
    {
        EXPECT_EQ(a.mtime.seconds, 1766577600u);
        EXPECT_EQ(a.mtime.nseconds, 500000000u);
    }

    STEP("Lookup", nfs4_lookup(c, &dir, "A long file name.txt", &fh, &a));
    EXPECT_EQ(status, NFS4_OK);
    EXPECT_EQ(fh.length, ra.fh.length);
    STEP("LookupMissing", nfs4_lookup(c, &dir, "a long file name.txt", &fh, &a));
    EXPECT_EQ(status, (uint32_t)NFS3ERR_NOENT);
    STEP("LookupLink", nfs4_lookup(c, &root, "link to Long file name.txt", &link, &a));
    EXPECT_EQ(status, NFS4_OK);
    EXPECT_EQ(a.type, (uint32_t)NF4LNK);

    char target[256];

    STEP("Readlink", nfs4_readlink(c, &link, target, sizeof(target)));
    EXPECT_EQ(status, NFS4_OK);
    EXPECT_STREQ(target, "Long file name.txt");

    if(listing)
    {
        std::vector<nfs3_entry> entries;
        nfs3_readdir_state      state = {};

        STEP("ReaddirFirst", nfs4_readdir(c, &root, &state, 1024, PrintEntry, &entries));
        EXPECT_EQ(status, NFS4_OK);
        EXPECT_FALSE(state.eof);
        EXPECT_FALSE(entries.empty());
        STEP("ReaddirNext", nfs4_readdir(c, &root, &state, 32768, PrintEntry, &entries));
        EXPECT_EQ(status, NFS4_OK);
        EXPECT_TRUE(state.eof);

        bool found = false;

        // Every entry with its handle and attributes, so that none is looked up.
        for(const nfs3_entry &e : entries)
        {
            EXPECT_GT(e.fh.length, 0u) << e.name;
            EXPECT_NE(e.attr.type, (uint32_t)NFS3_NONE) << e.name;

            if(!std::strcmp(e.name, "Long file name.txt"))
            {
                found = true;
                EXPECT_EQ(e.attr.type, (uint32_t)NF4REG);
                EXPECT_EQ(e.attr.size, 15u);
            }
        }

        EXPECT_TRUE(found);
        EXPECT_EQ(entries.size(), 13u);  // content.py's 12 and Long directory name.
    }

    STEP("Rename", nfs4_rename(c, &dir, "A long file name.txt", &root, "Renamed file.txt"));
    EXPECT_EQ(status, NFS4_OK);

    nfs4_open_args other = {
        &dir, "Other.txt", nullptr, OPEN4_SHARE_ACCESS_WRITE, OPEN4_SHARE_DENY_NONE, NFS4_OPEN_UNCHECKED, 0644, &ob};

    STEP("OpenUnchecked", nfs4_open(c, &other, &rb));
    EXPECT_EQ(status, NFS4_OK);
    STEP("CloseUnchecked", nfs4_close(c, &rb.fh, &ob, &rb.stateid));
    EXPECT_EQ(status, NFS4_OK);
    STEP("RemoveNotEmpty", nfs4_remove(c, &root, "Long directory name"));
    EXPECT_EQ(status, (uint32_t)NFS3ERR_NOTEMPTY);
    STEP("RemoveOther", nfs4_remove(c, &dir, "Other.txt"));
    EXPECT_EQ(status, NFS4_OK);
    STEP("Remove", nfs4_remove(c, &root, "Renamed file.txt"));
    EXPECT_EQ(status, NFS4_OK);
    STEP("RemoveMissing", nfs4_remove(c, &root, "Renamed file.txt"));
    EXPECT_EQ(status, (uint32_t)NFS3ERR_NOENT);
    STEP("RemoveDirectory", nfs4_remove(c, &root, "Long directory name"));
    EXPECT_EQ(status, NFS4_OK);
    STEP("Renew", nfs4_renew(c));
    EXPECT_EQ(status, NFS4_OK);
    STEP("Release", nfs4_release(c));
    EXPECT_EQ(status, NFS4_OK);
    EXPECT_EQ(r.next, r.steps.size());
}
}  // namespace

TEST(Nfs4, Ganesha41SessionOpensLocksAndFiles) { Scenario("Ganesha41", 1, true, true); }

TEST(Nfs4, Ganesha40ClientIdOpenConfirmAndSeqids) { Scenario("Ganesha40", 0, true, false); }

TEST(Nfs4, Nfs4j40OnARealFolder) { Scenario("Nfs4j40", 0, false, true); }

TEST(Nfs4, Nfs4j41SendsAgainWhatTheServerTookForARetry) { Scenario("Nfs4j41", 1, false, false); }

TEST(Nfs4, EveryRecordingIsPlayed)
{
    // Each scenario's exchanges are used up by its test: none was recorded that the client no longer makes.
    for(const char *name : {"Ganesha41", "Ganesha40", "Nfs4j40", "Nfs4j41"})
    {
        size_t count = 0;

        for(const Exchange &e : kExchanges) count += !std::strcmp(e.scenario, name);

        EXPECT_GT(count, 10u) << name;
    }
}

TEST(Nfs4, OwnersNamesBecomeNumbers)
{
    EXPECT_EQ(nfs4_id_of(&kNames, "1000", false), 1000u);
    EXPECT_EQ(nfs4_id_of(&kNames, "0", true), 0u);
    EXPECT_EQ(nfs4_id_of(&kNames, "claunia@dos64.test", false), 1000u);
    EXPECT_EQ(nfs4_id_of(&kNames, "claunia@DOS64.TEST", false), 1000u);  // Domains are not case-sensitive.
    EXPECT_EQ(nfs4_id_of(&kNames, "wheel@dos64.test", true), 10u);
    EXPECT_EQ(nfs4_id_of(&kNames, "claunia@other.domain", false), kNames.nobody);
    EXPECT_EQ(nfs4_id_of(&kNames, "Claunia@dos64.test", false), kNames.nobody);  // Names are.
    EXPECT_EQ(nfs4_id_of(&kNames, "root@localdomain", false), kNames.nobody);
    EXPECT_EQ(nfs4_id_of(&kNames, "wheel@dos64.test", false), kNames.nobody);  // A user is not a group.
    EXPECT_EQ(nfs4_id_of(&kNames, "99999999999", false), kNames.nobody);       // Not a 32-bit number.
    EXPECT_EQ(nfs4_id_of(&kNames, "", false), kNames.nobody);

    // Without a domain, the names are taken in any.
    nfs4_names any = kNames;

    any.domain = "";
    EXPECT_EQ(nfs4_id_of(&any, "claunia@localdomain", false), 1000u);
    EXPECT_EQ(nfs4_id_of(&any, "claunia", false), 1000u);

    // Without names, numbers alone.
    nfs4_names none = {"", "", "", 1000, 10, 0xfffffffe};

    EXPECT_EQ(nfs4_id_of(&none, "claunia@dos64.test", false), none.nobody);
    EXPECT_EQ(nfs4_id_of(&none, "1000", false), 1000u);
}

TEST(Nfs4, ErrorsAreDos64s)
{
    EXPECT_EQ(nfs4_error(NFS4_OK), 0);
    EXPECT_EQ(nfs4_error(NFS3ERR_NOENT), ERROR_FILE_NOT_FOUND);
    EXPECT_EQ(nfs4_error(NFS3ERR_ACCES), ERROR_ACCESS_DENIED);
    EXPECT_EQ(nfs4_error(NFS3ERR_EXIST), ERROR_FILE_EXISTS);
    EXPECT_EQ(nfs4_error(NFS3ERR_NOTEMPTY), ERROR_DIR_NOT_EMPTY);
    EXPECT_EQ(nfs4_error(NFS4ERR_SHARE_DENIED), ERROR_SHARING_VIOLATION);
    EXPECT_EQ(nfs4_error(NFS4ERR_FILE_OPEN), ERROR_SHARING_VIOLATION);
    EXPECT_EQ(nfs4_error(NFS4ERR_DENIED), ERROR_LOCK_VIOLATION);
    EXPECT_EQ(nfs4_error(NFS4ERR_LOCKED), ERROR_LOCK_VIOLATION);
    EXPECT_EQ(nfs4_error(NFS4ERR_DEADLOCK), ERROR_LOCK_VIOLATION);
    EXPECT_EQ(nfs4_error(NFS4ERR_LOCK_NOTSUPP), ERROR_NOT_SUPPORTED);
    EXPECT_EQ(nfs4_error(NFS4ERR_OPENMODE), ERROR_ACCESS_DENIED);
    EXPECT_EQ(nfs4_error(NFS4ERR_SYMLINK), ERROR_ACCESS_DENIED);
    EXPECT_EQ(nfs4_error(NFS4ERR_DELAY), ERROR_NOT_READY);
    EXPECT_EQ(nfs4_error(NFS4ERR_GRACE), ERROR_NOT_READY);
    EXPECT_EQ(nfs4_error(NFS4ERR_FHEXPIRED), ERROR_FILE_NOT_FOUND);
    EXPECT_EQ(nfs4_error(NFS4ERR_WRONGSEC), DOS64_E_NETWORK_ACCESS_DENIED);
    EXPECT_EQ(nfs4_error(NFS4ERR_BADNAME), ERROR_INVALID_NAME);
    EXPECT_EQ(nfs4_error(NFS4ERR_BADCHAR), ERROR_INVALID_NAME);
    EXPECT_EQ(nfs4_error(NFS4ERR_BAD_STATEID), ERROR_INVALID_HANDLE);
    EXPECT_EQ(nfs4_error(NFS4ERR_EXPIRED), ERROR_INVALID_HANDLE);
    EXPECT_EQ(nfs4_error(NFS4ERR_BADSESSION), ERROR_INVALID_HANDLE);
    EXPECT_EQ(nfs4_error(NFS3ERR_NOT_SYNC), ERROR_GEN_FAILURE);
    EXPECT_EQ(nfs4_error(NFS4ERR_RESOURCE), ERROR_GEN_FAILURE);
    EXPECT_EQ(nfs4_error(NFS3_E_RPC + ONCRPC_E_TRANSPORT), ERROR_NOT_READY);
    EXPECT_STREQ(nfs4_status_name(NFS4ERR_SHARE_DENIED), "NFS4ERR_SHARE_DENIED");
    EXPECT_STREQ(nfs4_status_name(NFS3ERR_ACCES), "NFS4ERR_ACCESS");
    EXPECT_TRUE(nfs4_lost_client(NFS4ERR_BADSESSION));
    EXPECT_TRUE(nfs4_lost_client(NFS4ERR_STALE_CLIENTID));
    EXPECT_FALSE(nfs4_lost_client(NFS4ERR_BAD_STATEID));
}

TEST(Nfs4, AServerWithoutTheMinorVersionSaysSo)
{
    // A COMPOUND of a minor version the server has not: NFS4ERR_MINOR_VERS_MISMATCH and no result, which Version=Auto
    // takes to try 4.0.
    FakeTransport fake;
    uint8_t       send[4096], receive[4096];
    oncrpc_client rpc;
    oncrpc_cred   cred = RecordedCred(0);
    nfs4_client   client;
    const uint8_t verifier[8] = {};

    oncrpc_init(&rpc, &fake.transport, &cred, send, sizeof(send), receive, sizeof(receive), 7);
    nfs4_init(&client, &rpc, 1, &kNames, "DOS64 test", verifier);
    fake.GiveRecord(
        {7, ONCRPC_REPLY, ONCRPC_MSG_ACCEPTED, ONCRPC_AUTH_NONE, 0, ONCRPC_SUCCESS, NFS4ERR_MINOR_VERS_MISMATCH, 0, 0});
    EXPECT_EQ(nfs4_establish(&client), (uint32_t)NFS4ERR_MINOR_VERS_MISMATCH);
    EXPECT_FALSE(client.established);

    // A server without NFSv4: the program's version is refused.
    fake.GiveRecord({8, ONCRPC_REPLY, ONCRPC_MSG_ACCEPTED, ONCRPC_AUTH_NONE, 0, ONCRPC_PROG_MISMATCH, 3, 3});
    EXPECT_EQ(nfs4_null(&rpc), NFS3_E_RPC + ONCRPC_E_PROG_MISMATCH);
}