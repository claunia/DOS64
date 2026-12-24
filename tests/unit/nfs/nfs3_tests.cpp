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
 * @file nfs3_tests.cpp
 * @brief Tests of NFS.IFS's MOUNT v3 and NFSv3 calls, on exchanges recorded with unfs3 and nfs-ganesha, and of how
 * their errors become DOS's.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "mount.h"
#include "nfs3.h"
#include "nfs3_exchanges.h"
#include "recorded_client.h"
#include "rpcbind.h"

#include <dos64/ifs.h>

using namespace nfs3_exchanges;

namespace
{
const nfs3_sattr kDirMode  = {.set_mode = true, .mode = 0755};
const nfs3_sattr kFileMode = {.set_mode = true, .mode = 0644};

/** The file handle a recorded NFSv3 call starts its arguments with. */
template <size_t N>
nfs3_fh FhOfCall(const uint8_t (&call)[N])
{
    xdr_reader r;
    nfs3_fh    fh;
    size_t     length;

    xdr_reader_init(&r, call + 4, N - 4);
    xdr_skip(&r, 24);  // xid, message type, RPC version, program, version, procedure
    xdr_get_u32(&r);
    xdr_get_opaque(&r, ONCRPC_AUTH_BODY_MAX, &length);
    xdr_get_u32(&r);
    xdr_get_opaque(&r, ONCRPC_AUTH_BODY_MAX, &length);
    EXPECT_TRUE(nfs3_get_fh(&r, &fh));
    return fh;
}

nfs3_fh UnfsRoot()
{
    RecordedClient c;
    mount_result   result;

    EXPECT_EQ(mount_mnt(c.Play(kMountMntCall, kMountMntReply), "/srv/export", &result), NFS3_OK);
    return result.root;
}

nfs3_fh UnfsDir()
{
    RecordedClient c;
    nfs3_fh        root = UnfsRoot(), dir;

    EXPECT_EQ(nfs3_mkdir(c.Play(kMkdirCall, kMkdirReply), &root, "Long directory name", &kDirMode, &dir, nullptr),
              NFS3_OK);
    return dir;
}

nfs3_fh UnfsFile()
{
    RecordedClient c;
    nfs3_fh        dir = UnfsDir(), file;

    EXPECT_EQ(nfs3_create(c.Play(kCreateUncheckedCall, kCreateUncheckedReply), &dir, "A long file name.txt",
                          NFS3_UNCHECKED, &kFileMode, nullptr, &file, nullptr),
              NFS3_OK);
    return file;
}

const uint8_t kData[256] = {
#define B(n) n, n + 1, n + 2, n + 3, n + 4, n + 5, n + 6, n + 7
#define R(n) B(n), B(n + 8), B(n + 16), B(n + 24)
    R(0),   R(32),  R(64), R(96), R(128),
    R(160), R(192), R(224)
#undef R
#undef B
};

struct Listing
{
    std::vector<nfs3_entry> entries;

    static bool Add(void *context, const nfs3_entry *entry)
    {
        static_cast<Listing *>(context)->entries.push_back(*entry);
        return true;
    }

    std::vector<std::string> Names() const
    {
        std::vector<std::string> names;

        for(const nfs3_entry &entry : entries) names.emplace_back(entry.name);

        return names;
    }
};
}  // namespace

// rpcbind: the ports unfs3 registered.

TEST(Nfs3Recorded, RpcbindGivesTheServersPorts)
{
    RecordedClient c;
    uint16_t       port = 0;

    EXPECT_EQ(rpcbind_getport(c.Play(kGetportMountCall, kGetportMountReply), MOUNT_PROGRAM, 3, &port), ONCRPC_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(port, 20048);
    EXPECT_EQ(rpcbind_getport(c.Play(kGetportNfsCall, kGetportNfsReply), NFS3_PROGRAM, 3, &port), ONCRPC_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(port, 2049);
    EXPECT_EQ(rpcbind_getport(c.Play(kGetportNsmCall, kGetportNsmReply), 100024, 1, &port), ONCRPC_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(port, 662);
}

// MOUNT.

TEST(Nfs3Recorded, MountNullAndExport)
{
    RecordedClient c;

    EXPECT_EQ(mount_null(c.Play(kMountNullCall, kMountNullReply)), NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());

    std::vector<std::pair<std::string, std::string>> exports;
    auto                                             add = [](void *context, const char *path, const char *groups)
    {
        static_cast<decltype(exports) *>(context)->emplace_back(path, groups);
        return true;
    };

    EXPECT_EQ(mount_export(c.Play(kMountExportCall, kMountExportReply), add, &exports), NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    ASSERT_EQ(exports.size(), 1u);
    EXPECT_EQ(exports[0].first, "/srv/export");
    EXPECT_EQ(exports[0].second, "<anon clnt>");
}

TEST(Nfs3Recorded, MountMntGivesTheRootAndFlavours)
{
    RecordedClient c;
    mount_result   result;

    EXPECT_EQ(mount_mnt(c.Play(kMountMntCall, kMountMntReply), "/srv/export", &result), NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(result.root.length, 23u);
    ASSERT_EQ(result.flavor_count, 1u);
    EXPECT_EQ(result.flavors[0], (uint32_t)ONCRPC_AUTH_SYS);
    EXPECT_TRUE(mount_takes_flavor(&result, ONCRPC_AUTH_SYS));
    EXPECT_FALSE(mount_takes_flavor(&result, MOUNT_AUTH_RPCSEC_GSS));
}

TEST(Nfs3Recorded, MountMntOfAMissingExport)
{
    RecordedClient c;
    mount_result   result;

    EXPECT_EQ(mount_mnt(c.Play(kMountMntMissingCall, kMountMntMissingReply), "/missing", &result), NFS3ERR_NOENT);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(result.root.length, 0u);
    EXPECT_EQ(nfs3_error(NFS3ERR_NOENT), ERROR_FILE_NOT_FOUND);
}

TEST(Nfs3Recorded, MountUmnt)
{
    RecordedClient c;

    EXPECT_EQ(mount_umnt(c.Play(kMountUmntCall, kMountUmntReply), "/srv/export"), NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
}

TEST(Nfs3, MountTakesAuthSysWhereNoFlavourIsListed)
{
    mount_result result = {};

    EXPECT_TRUE(mount_takes_flavor(&result, ONCRPC_AUTH_SYS));
    EXPECT_TRUE(mount_takes_flavor(&result, ONCRPC_AUTH_NONE));
    EXPECT_FALSE(mount_takes_flavor(&result, MOUNT_AUTH_RPCSEC_GSS));
}

// The file system's properties.

TEST(Nfs3Recorded, NullFsinfoFsstatPathconf)
{
    RecordedClient c;
    nfs3_fh        root = UnfsRoot();

    EXPECT_EQ(nfs3_null(c.Play(kNullCall, kNullReply)), NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());

    nfs3_fsinfo_result info;

    EXPECT_EQ(nfs3_fsinfo(c.Play(kFsinfoCall, kFsinfoReply), &root, &info), NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(info.rtmax, 524288u);
    EXPECT_EQ(info.wtmax, 524288u);
    EXPECT_EQ(info.dtpref, 4096u);
    EXPECT_EQ(info.properties, (uint32_t)(FSF3_LINK | FSF3_SYMLINK | FSF3_HOMOGENEOUS | FSF3_CANSETTIME));

    nfs3_fsstat_result stat;

    EXPECT_EQ(nfs3_fsstat(c.Play(kFsstatCall, kFsstatReply), &root, &stat), NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(stat.tbytes, 50525515776u);
    EXPECT_EQ(stat.abytes, 50525515776u);

    nfs3_pathconf_result conf;

    EXPECT_EQ(nfs3_pathconf(c.Play(kPathconfCall, kPathconfReply), &root, &conf), NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(conf.name_max, 1024u);
    EXPECT_TRUE(conf.case_preserving);
    EXPECT_FALSE(conf.case_insensitive);
}

TEST(Nfs3Recorded, GetattrAndAccessOfTheRoot)
{
    RecordedClient c;
    nfs3_fh        root = UnfsRoot();
    nfs3_fattr     attr;

    EXPECT_EQ(nfs3_getattr(c.Play(kGetattrCall, kGetattrReply), &root, &attr), NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(attr.type, (uint32_t)NF3DIR);
    EXPECT_EQ(attr.mode & 07777, 0755u);  // unfs3 sends the type's bits too
    EXPECT_EQ(attr.fileid, 2u);
    EXPECT_EQ(attr.uid, 0u);

    uint32_t granted;

    EXPECT_EQ(nfs3_access(c.Play(kAccessCall, kAccessReply), &root, 0x3f, &granted, &attr), NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(granted, 0x1fu);  // all but EXECUTE, which a directory has not
    EXPECT_EQ(attr.type, (uint32_t)NF3DIR);
}

// Making and finding.

TEST(Nfs3Recorded, MkdirAndMkdirOfAnExistingName)
{
    RecordedClient c;
    nfs3_fh        root = UnfsRoot(), dir;
    nfs3_fattr     attr;

    EXPECT_EQ(nfs3_mkdir(c.Play(kMkdirCall, kMkdirReply), &root, "Long directory name", &kDirMode, &dir, &attr),
              NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_GT(dir.length, 0u);
    EXPECT_EQ(attr.type, (uint32_t)NF3DIR);
    EXPECT_EQ(attr.fileid, 3u);

    EXPECT_EQ(
        nfs3_mkdir(c.Play(kMkdirExistsCall, kMkdirExistsReply), &root, "Long directory name", &kDirMode, &dir, &attr),
        NFS3ERR_EXIST);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(dir.length, 0u);
    EXPECT_EQ(attr.type, (uint32_t)NFS3_NONE);
}

TEST(Nfs3Recorded, CreateUncheckedGuardedAndExclusive)
{
    RecordedClient c;
    nfs3_fh        dir = UnfsDir(), fh;
    nfs3_fattr     attr;

    EXPECT_EQ(nfs3_create(c.Play(kCreateUncheckedCall, kCreateUncheckedReply), &dir, "A long file name.txt",
                          NFS3_UNCHECKED, &kFileMode, nullptr, &fh, &attr),
              NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(attr.type, (uint32_t)NF3REG);
    EXPECT_EQ(attr.mode & 07777, 0644u);
    EXPECT_EQ(attr.size, 0u);

    EXPECT_EQ(nfs3_create(c.Play(kCreateGuardedExistsCall, kCreateGuardedExistsReply), &dir, "A long file name.txt",
                          NFS3_GUARDED, &kFileMode, nullptr, &fh, &attr),
              NFS3ERR_EXIST);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(nfs3_error(NFS3ERR_EXIST), ERROR_FILE_EXISTS);

    const uint8_t verifier[NFS3_CREATEVERF] = {'D', 'O', 'S', '6', '4', 0, 0, 1};

    EXPECT_EQ(nfs3_create(c.Play(kCreateExclusiveCall, kCreateExclusiveReply), &dir, "EXCL.BIN", NFS3_EXCLUSIVE,
                          nullptr, verifier, &fh, &attr),
              NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_GT(fh.length, 0u);
    EXPECT_EQ(attr.fileid, 5u);
}

TEST(Nfs3Recorded, LookupFindsTheExactNameOnly)
{
    RecordedClient c;
    nfs3_fh        dir = UnfsDir(), file = UnfsFile(), fh;
    nfs3_fattr     attr;

    EXPECT_EQ(nfs3_lookup(c.Play(kLookupCall, kLookupReply), &dir, "A long file name.txt", &fh, &attr), NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(fh.length, file.length);
    EXPECT_EQ(std::memcmp(fh.data, file.data, fh.length), 0);
    EXPECT_EQ(attr.size, 256u);

    EXPECT_EQ(nfs3_lookup(c.Play(kLookupMissingCall, kLookupMissingReply), &dir, "a long file name.txt", &fh, &attr),
              NFS3ERR_NOENT);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(fh.length, 0u);
}

// Data.

TEST(Nfs3Recorded, WriteUnstableThenFileSyncThenCommit)
{
    RecordedClient c;
    nfs3_fh        file = UnfsFile();
    uint32_t       written, committed;
    uint8_t        write_verifier[NFS3_WRITEVERF], commit_verifier[NFS3_WRITEVERF];
    nfs3_fattr     attr;

    EXPECT_EQ(nfs3_write(c.Play(kWriteUnstableCall, kWriteUnstableReply), &file, 0, kData, 200, NFS3_UNSTABLE, &written,
                         &committed, write_verifier, &attr),
              NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(written, 200u);
    EXPECT_EQ(committed, (uint32_t)NFS3_UNSTABLE);
    EXPECT_EQ(attr.size, 200u);

    EXPECT_EQ(nfs3_write(c.Play(kWriteFileSyncCall, kWriteFileSyncReply), &file, 200, kData, 56, NFS3_FILE_SYNC,
                         &written, &committed, write_verifier, &attr),
              NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(written, 56u);
    EXPECT_EQ(committed, (uint32_t)NFS3_FILE_SYNC);
    EXPECT_EQ(attr.size, 256u);

    EXPECT_EQ(nfs3_commit(c.Play(kCommitCall, kCommitReply), &file, 0, 0, commit_verifier), NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(std::memcmp(write_verifier, commit_verifier, NFS3_WRITEVERF), 0);
}

TEST(Nfs3Recorded, ReadTheWholeFileAndAPart)
{
    RecordedClient c;
    nfs3_fh        file = UnfsFile();
    uint8_t        data[4096];
    uint32_t       got;
    bool           eof;

    EXPECT_EQ(nfs3_read(c.Play(kReadCall, kReadReply), &file, 0, 4096, data, &got, &eof, nullptr), NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    ASSERT_EQ(got, 256u);
    EXPECT_TRUE(eof);
    EXPECT_EQ(std::memcmp(data, kData, 200), 0);
    EXPECT_EQ(std::memcmp(data + 200, kData, 56), 0);

    EXPECT_EQ(nfs3_read(c.Play(kReadPartCall, kReadPartReply), &file, 100, 50, data, &got, &eof, nullptr), NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    ASSERT_EQ(got, 50u);
    EXPECT_FALSE(eof);
    EXPECT_EQ(std::memcmp(data, kData + 100, 50), 0);
}

TEST(Nfs3Recorded, ReadOfMoreThanAskedIsABadReply)
{
    RecordedClient c;
    nfs3_fh        file = UnfsFile();
    uint8_t        data[4096];
    uint32_t       got;
    bool           eof;

    // The reply of 256 bytes, to a call that asks for 100.
    EXPECT_EQ(nfs3_read(c.Play(kReadCall, kReadReply), &file, 0, 100, data, &got, &eof, nullptr),
              NFS3_E_RPC + ONCRPC_E_BAD_REPLY);
    EXPECT_EQ(got, 0u);
}

// Attributes.

TEST(Nfs3Recorded, SetattrModeAndTimes)
{
    RecordedClient   c;
    nfs3_fh          file = UnfsFile();
    nfs3_fattr       attr;
    const nfs3_sattr read_only = {
        .set_mode  = true,
        .mode      = 0444,
        .set_atime = NFS3_SET_TO_SERVER_TIME,
        .set_mtime = NFS3_SET_TO_CLIENT_TIME,
        .mtime     = {1766577600, 500000000}
    };

    EXPECT_EQ(nfs3_setattr(c.Play(kSetattrCall, kSetattrReply), &file, &read_only, nullptr, &attr), NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(attr.mode & 07777, 0444u);
    EXPECT_EQ(attr.mtime.seconds, 1766577600u);  // unfs3 keeps whole seconds
}

TEST(Nfs3Recorded, SetattrGuardedByTheChangeTime)
{
    RecordedClient   c;
    nfs3_fh          file = UnfsFile();
    nfs3_fattr       attr;
    const nfs3_sattr read_only = {
        .set_mode  = true,
        .mode      = 0444,
        .set_atime = NFS3_SET_TO_SERVER_TIME,
        .set_mtime = NFS3_SET_TO_CLIENT_TIME,
        .mtime     = {1766577600, 500000000}
    };

    ASSERT_EQ(nfs3_setattr(c.Play(kSetattrCall, kSetattrReply), &file, &read_only, nullptr, &attr), NFS3_OK);

    nfs3_time        ctime    = attr.ctime;
    const nfs3_time  wrong    = {1, 2};
    const nfs3_sattr truncate = {.set_size = true, .size = 100};

    EXPECT_EQ(nfs3_setattr(c.Play(kSetattrNotSyncCall, kSetattrNotSyncReply), &file, &truncate, &wrong, &attr),
              NFS3ERR_NOT_SYNC);
    EXPECT_TRUE(c.AsRecorded());

    EXPECT_EQ(nfs3_setattr(c.Play(kSetattrGuardedCall, kSetattrGuardedReply), &file, &truncate, &ctime, &attr),
              NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(attr.size, 100u);
}

// Symbolic links.

TEST(Nfs3Recorded, SymlinkAndReadlink)
{
    RecordedClient c;
    nfs3_fh        dir = UnfsDir(), link;
    nfs3_fattr     attr;

    EXPECT_EQ(
        nfs3_symlink(c.Play(kSymlinkCall, kSymlinkReply), &dir, "link", "A long file name.txt", nullptr, &link, &attr),
        NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(attr.type, (uint32_t)NF3LNK);
    EXPECT_EQ(attr.size, 20u);

    char target[NFS3_PATH_MAX + 1];

    EXPECT_EQ(nfs3_readlink(c.Play(kReadlinkCall, kReadlinkReply), &link, target, sizeof(target)), NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_STREQ(target, "A long file name.txt");
}

// Listings.

TEST(Nfs3Recorded, ReaddirplusRefusedByUnfs3)
{
    RecordedClient     c;
    nfs3_fh            dir   = UnfsDir();
    nfs3_readdir_state state = {};
    Listing            listing;

    EXPECT_EQ(nfs3_readdirplus(c.Play(kReaddirplusCall, kReaddirplusReply), &dir, &state, 4096, 32768, Listing::Add,
                               &listing),
              NFS3ERR_NOTSUPP);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_TRUE(listing.entries.empty());
    EXPECT_EQ(nfs3_error(NFS3ERR_NOTSUPP), ERROR_NOT_SUPPORTED);
}

TEST(Nfs3Recorded, ReaddirInTwoReplies)
{
    RecordedClient     c;
    nfs3_fh            dir   = UnfsDir();
    nfs3_readdir_state state = {};
    Listing            listing;

    EXPECT_EQ(nfs3_readdir(c.Play(kReaddirFirstCall, kReaddirFirstReply), &dir, &state, 200, Listing::Add, &listing),
              NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_FALSE(state.eof);
    EXPECT_EQ(state.cookie, 3u);
    EXPECT_EQ(listing.Names(), (std::vector<std::string>{".", "..", "link"}));
    EXPECT_EQ(state.dir_attr.type, (uint32_t)NF3DIR);

    EXPECT_EQ(nfs3_readdir(c.Play(kReaddirNextCall, kReaddirNextReply), &dir, &state, 4096, Listing::Add, &listing),
              NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_TRUE(state.eof);
    EXPECT_EQ(listing.Names(), (std::vector<std::string>{".", "..", "link", "EXCL.BIN", "A long file name.txt"}));
    EXPECT_EQ(listing.entries[4].fileid, 4u);
    EXPECT_EQ(listing.entries[4].fh.length, 0u);
    EXPECT_EQ(listing.entries[4].attr.type, (uint32_t)NFS3_NONE);
}

TEST(Nfs3Recorded, ReaddirStoppedByItsCallback)
{
    RecordedClient     c;
    nfs3_fh            dir   = UnfsDir();
    nfs3_readdir_state state = {};
    int                seen  = 0;
    auto               two   = [](void *context, const nfs3_entry *) { return ++*static_cast<int *>(context) < 2; };

    EXPECT_EQ(nfs3_readdir(c.Play(kReaddirFirstCall, kReaddirFirstReply), &dir, &state, 200, two, &seen), NFS3_OK);
    EXPECT_EQ(seen, 2);
    EXPECT_FALSE(state.eof);
    EXPECT_EQ(state.cookie, 2u);  // where the next reply starts: after ".."
}

TEST(Nfs3Recorded, ReaddirplusOfGanesha)
{
    RecordedClient     c;
    nfs3_fh            root  = FhOfCall(kGaneshaReaddirplusCall);
    nfs3_readdir_state state = {};
    Listing            listing;

    EXPECT_EQ(nfs3_readdirplus(c.Play(kGaneshaReaddirplusCall, kGaneshaReaddirplusReply), &root, &state, 4096, 32768,
                               Listing::Add, &listing),
              NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_TRUE(state.eof);
    ASSERT_EQ(listing.Names(), (std::vector<std::string>{".", "..", "Private", "lock.dat"}));

    for(const nfs3_entry &entry : listing.entries)
    {
        EXPECT_EQ(entry.fh.length, 64u);
        EXPECT_NE(entry.attr.type, (uint32_t)NFS3_NONE);
    }

    EXPECT_EQ(listing.entries[2].attr.type, (uint32_t)NF3DIR);
    EXPECT_EQ(listing.entries[3].attr.type, (uint32_t)NF3REG);
    EXPECT_EQ(state.cookie, UINT64_MAX);
}

TEST(Nfs3Recorded, ReaddirWithNoEntryAndNoEofIsTooSmall)
{
    RecordedClient     c;
    nfs3_fh            root  = FhOfCall(kGaneshaReaddirTooSmallCall);
    nfs3_readdir_state state = {};
    Listing            listing;

    EXPECT_EQ(nfs3_readdir(c.Play(kGaneshaReaddirTooSmallCall, kGaneshaReaddirTooSmallReply), &root, &state, 120,
                           Listing::Add, &listing),
              NFS3ERR_TOOSMALL);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_TRUE(listing.entries.empty());
}

TEST(Nfs3, ReaddirPassesOverNamesTooLong)
{
    RecordedClient c;
    nfs3_fh        dir = {
        4, {1, 2, 3, 4}
    };
    std::string long_name(NFS3_NAME_MAX + 1, 'x');
    uint8_t     call[] = {0x80, 0, 0, 0, 0, 0, 0, 1};  // only its transaction id is used

    // The reply: no attributes, a verifier, two entries (one with a name too long), eof.
    std::vector<uint32_t> words = {1, ONCRPC_REPLY, ONCRPC_MSG_ACCEPTED, 0, 0, ONCRPC_SUCCESS, NFS3_OK, 0, 0, 0};

    words.insert(words.end(), {1, 0, 7, (uint32_t)long_name.size()});

    for(size_t i = 0; i < long_name.size(); i += 4) words.push_back(0x78787878);

    words.insert(words.end(), {0, 1, 1, 0, 8, 2, 0x6f6b0000, 0, 2, 0, 1});
    c.Play(call, call);
    c.fake.incoming.clear();
    c.fake.GiveRecord(words);

    nfs3_readdir_state state = {};
    Listing            listing;

    EXPECT_EQ(nfs3_readdir(&c.client, &dir, &state, 4096, Listing::Add, &listing), NFS3_OK);
    EXPECT_EQ(listing.Names(), (std::vector<std::string>{"ok"}));
    EXPECT_EQ(state.cookie, 2u);
    EXPECT_TRUE(state.eof);
}

// Renaming and removing.

TEST(Nfs3Recorded, RenameRemoveAndRmdir)
{
    RecordedClient c;
    nfs3_fh        root = UnfsRoot(), dir = UnfsDir();

    EXPECT_EQ(nfs3_rename(c.Play(kRenameCall, kRenameReply), &dir, "EXCL.BIN", &root, "Renamed file.bin"), NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(nfs3_rmdir(c.Play(kRmdirNotEmptyCall, kRmdirNotEmptyReply), &root, "Long directory name"),
              NFS3ERR_NOTEMPTY);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(nfs3_error(NFS3ERR_NOTEMPTY), ERROR_DIR_NOT_EMPTY);
    EXPECT_EQ(nfs3_remove(c.Play(kRemoveCall, kRemoveReply), &root, "Renamed file.bin"), NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(nfs3_remove(c.Play(kRemoveMissingCall, kRemoveMissingReply), &root, "Renamed file.bin"), NFS3ERR_NOENT);
    EXPECT_TRUE(c.AsRecorded());
}

// What a user may not do, on ganesha.

TEST(Nfs3Recorded, AccessAndWriteOfAnotherUser)
{
    RecordedClient c(1000);
    nfs3_fh        dir = FhOfCall(kAccessUserCall), file = FhOfCall(kWriteDeniedCall);
    uint32_t       granted, written, committed;
    uint8_t        verifier[NFS3_WRITEVERF];

    EXPECT_EQ(nfs3_access(c.Play(kAccessUserCall, kAccessUserReply), &dir, 0x3f, &granted, nullptr), NFS3_OK);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(granted, (uint32_t)(ACCESS3_READ | ACCESS3_LOOKUP));

    EXPECT_EQ(nfs3_write(c.Play(kWriteDeniedCall, kWriteDeniedReply), &file, 0, kData, 10, NFS3_UNSTABLE, &written,
                         &committed, verifier, nullptr),
              NFS3ERR_ACCES);
    EXPECT_TRUE(c.AsRecorded());
    EXPECT_EQ(written, 0u);
    EXPECT_EQ(nfs3_error(NFS3ERR_ACCES), ERROR_ACCESS_DENIED);
}

// Failures below NFS.

TEST(Nfs3, ACutReplyIsABadReply)
{
    RecordedClient c;
    nfs3_fh        root = UnfsRoot();
    nfs3_fattr     attr;

    // GETATTR's reply less its last word, its record marker made to agree.
    std::vector<uint8_t> reply(kGetattrReply, kGetattrReply + sizeof(kGetattrReply) - 4);

    reply[3] -= 4;
    c.Play(kGetattrCall, kGetattrReply);
    c.fake.incoming = reply;
    EXPECT_EQ(nfs3_getattr(&c.client, &root, &attr), NFS3_E_RPC + ONCRPC_E_BAD_REPLY);
    EXPECT_EQ(nfs3_error(NFS3_E_RPC + ONCRPC_E_BAD_REPLY), ERROR_GEN_FAILURE);
}

TEST(Nfs3, ALostConnection)
{
    RecordedClient c;
    nfs3_fh        root = UnfsRoot();
    nfs3_fattr     attr;
    uint8_t        none[] = {0};

    c.Play(kGetattrCall, none);
    c.fake.incoming.clear();
    EXPECT_EQ(nfs3_getattr(&c.client, &root, &attr), NFS3_E_RPC + ONCRPC_E_TRANSPORT);
    EXPECT_TRUE(nfs3_is_rpc_error(NFS3_E_RPC + ONCRPC_E_TRANSPORT));
    EXPECT_EQ(nfs3_error(NFS3_E_RPC + ONCRPC_E_TRANSPORT), ERROR_NOT_READY);
    EXPECT_STREQ(nfs3_status_name(NFS3_E_RPC + ONCRPC_E_TRANSPORT), "connection failed");
}

// Errors as DOS's.

TEST(Nfs3, ErrorsAsDos)
{
    const struct
    {
        uint32_t status;
        int      error;
    } cases[] = {
        {                            NFS3_OK,                             0},
        {                       NFS3ERR_PERM,           ERROR_ACCESS_DENIED},
        {                      NFS3ERR_NOENT,          ERROR_FILE_NOT_FOUND},
        {                         NFS3ERR_IO,             ERROR_GEN_FAILURE},
        {                       NFS3ERR_NXIO,               ERROR_NOT_READY},
        {                      NFS3ERR_ACCES,           ERROR_ACCESS_DENIED},
        {                      NFS3ERR_EXIST,             ERROR_FILE_EXISTS},
        {                       NFS3ERR_XDEV,         ERROR_NOT_SAME_DEVICE},
        {                      NFS3ERR_NODEV,           ERROR_NOT_SUPPORTED},
        {                     NFS3ERR_NOTDIR,          ERROR_PATH_NOT_FOUND},
        {                      NFS3ERR_ISDIR,           ERROR_ACCESS_DENIED},
        {                      NFS3ERR_INVAL,       ERROR_INVALID_PARAMETER},
        {                       NFS3ERR_FBIG,               ERROR_DISK_FULL},
        {                      NFS3ERR_NOSPC,               ERROR_DISK_FULL},
        {                       NFS3ERR_ROFS,           ERROR_WRITE_PROTECT},
        {                      NFS3ERR_MLINK,             ERROR_CANNOT_MAKE},
        {                NFS3ERR_NAMETOOLONG,            ERROR_INVALID_NAME},
        {                   NFS3ERR_NOTEMPTY,           ERROR_DIR_NOT_EMPTY},
        {                      NFS3ERR_DQUOT,               ERROR_DISK_FULL},
        {                      NFS3ERR_STALE,          ERROR_FILE_NOT_FOUND},
        {                     NFS3ERR_REMOTE,          ERROR_PATH_NOT_FOUND},
        {                  NFS3ERR_BADHANDLE,          ERROR_FILE_NOT_FOUND},
        {                   NFS3ERR_NOT_SYNC,       ERROR_INVALID_PARAMETER},
        {                 NFS3ERR_BAD_COOKIE,             ERROR_GEN_FAILURE},
        {                    NFS3ERR_NOTSUPP,           ERROR_NOT_SUPPORTED},
        {                   NFS3ERR_TOOSMALL,         ERROR_BUFFER_OVERFLOW},
        {                NFS3ERR_SERVERFAULT,             ERROR_GEN_FAILURE},
        {                    NFS3ERR_BADTYPE,           ERROR_ACCESS_DENIED},
        {                    NFS3ERR_JUKEBOX,               ERROR_NOT_READY},
        {   NFS3_E_RPC + ONCRPC_E_AUTH_ERROR, DOS64_E_NETWORK_ACCESS_DENIED},
        { NFS3_E_RPC + ONCRPC_E_PROG_UNAVAIL,           ERROR_NOT_SUPPORTED},
        {NFS3_E_RPC + ONCRPC_E_PROG_MISMATCH,           ERROR_NOT_SUPPORTED},
        { NFS3_E_RPC + ONCRPC_E_GARBAGE_ARGS,             ERROR_GEN_FAILURE},
        {                              12345,             ERROR_GEN_FAILURE}
    };

    for(const auto &test : cases) EXPECT_EQ(nfs3_error(test.status), test.error) << test.status;

    EXPECT_STREQ(nfs3_status_name(NFS3ERR_ACCES), "NFS3ERR_ACCES");
    EXPECT_STREQ(nfs3_status_name(12345), "unknown");
}