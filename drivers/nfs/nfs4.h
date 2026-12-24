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
 * @file nfs4.h
 * @brief NFS versions 4.0 (RFC 7530) and 4.1 (RFC 8881): COMPOUNDs of the operations NFS.IFS needs, as calls on an
 * ONC RPC client, and their errors as DOS's (D397).
 *
 * Each call is one COMPOUND, or two where 4.0's OPEN asks for OPEN_CONFIRM or a server gave a delegation that is
 * returned at once, on a client connected to the server's NFS port. A call gives an nfsstat4: NFS4_OK, or the status of
 * the first operation that failed; a call that failed below NFS gives NFS3_E_RPC plus the oncrpc_status, as nfs3.c's
 * do. NFSv4's errors share NFSv3's numbers where both have them, so nfs4_error() makes any of them a DOS error.
 *
 * The client is 4.0's (SETCLIENTID and SETCLIENTID_CONFIRM, its lease renewed by RENEW, the seqids of open and lock
 * owners counted) or 4.1's (EXCHANGE_ID, CREATE_SESSION with one slot and no back channel, every COMPOUND begun by
 * SEQUENCE, which renews the lease). No callback is offered: 4.0's SETCLIENTID gives an address that reaches nothing,
 * and 4.1's session has no back channel, so servers give no delegations; one given all the same is returned at once.
 *
 * Attributes are given in NFSv3's nfs3_fattr, which NFS.IFS's volume takes: the owner and group, `user@domain` or a
 * number, made numbers by the client's names (nfs4_names), the change time as ctime, time_create where the server has
 * it. File handles are NFSv4's, up to NFS4_FHSIZE bytes.
 */

#ifndef DOS64_NFS_NFS4_H
#define DOS64_NFS_NFS4_H

#include "nfs3.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define NFS4_PROGRAM 100003
#define NFS4_VERSION 4
#define NFS4_PORT    2049

#define NFS4_FHSIZE    128  ///< A file handle, at most.
#define NFS4_VERIFIER  8
#define NFS4_SESSIONID 16
#define NFS4_OTHER     12  ///< A stateid's other part.
#define NFS4_OWNER_MAX 40  ///< An open or lock owner's bytes, at most, as this client makes them.

#define NFS4PROC_NULL     0
#define NFS4PROC_COMPOUND 1

    /// Operations.
#define OP_ACCESS              3
#define OP_CLOSE               4
#define OP_COMMIT              5
#define OP_CREATE              6
#define OP_DELEGRETURN         8
#define OP_GETATTR             9
#define OP_GETFH               10
#define OP_LOCK                12
#define OP_LOCKT               13
#define OP_LOCKU               14
#define OP_LOOKUP              15
#define OP_OPEN                18
#define OP_OPEN_CONFIRM        20
#define OP_PUTFH               22
#define OP_PUTROOTFH           24
#define OP_READ                25
#define OP_READDIR             26
#define OP_READLINK            27
#define OP_REMOVE              28
#define OP_RENAME              29
#define OP_RENEW               30
#define OP_SAVEFH              32
#define OP_SETATTR             34
#define OP_SETCLIENTID         35
#define OP_SETCLIENTID_CONFIRM 36
#define OP_WRITE               38
#define OP_RELEASE_LOCKOWNER   39
#define OP_EXCHANGE_ID         42
#define OP_CREATE_SESSION      43
#define OP_DESTROY_SESSION     44
#define OP_FREE_STATEID        45
#define OP_SEQUENCE            53
#define OP_DESTROY_CLIENTID    57
#define OP_RECLAIM_COMPLETE    58

    /// nfsstat4: NFSv3's numbers where both versions have an error, then NFSv4's own.
#define NFS4_OK                      0
#define NFS4ERR_DELAY                10008
#define NFS4ERR_SAME                 10009
#define NFS4ERR_DENIED               10010
#define NFS4ERR_EXPIRED              10011
#define NFS4ERR_LOCKED               10012
#define NFS4ERR_GRACE                10013
#define NFS4ERR_FHEXPIRED            10014
#define NFS4ERR_SHARE_DENIED         10015
#define NFS4ERR_WRONGSEC             10016
#define NFS4ERR_CLID_INUSE           10017
#define NFS4ERR_RESOURCE             10018
#define NFS4ERR_MOVED                10019
#define NFS4ERR_NOFILEHANDLE         10020
#define NFS4ERR_MINOR_VERS_MISMATCH  10021
#define NFS4ERR_STALE_CLIENTID       10022
#define NFS4ERR_STALE_STATEID        10023
#define NFS4ERR_OLD_STATEID          10024
#define NFS4ERR_BAD_STATEID          10025
#define NFS4ERR_BAD_SEQID            10026
#define NFS4ERR_NOT_SAME             10027
#define NFS4ERR_LOCK_RANGE           10028
#define NFS4ERR_SYMLINK              10029
#define NFS4ERR_RESTOREFH            10030
#define NFS4ERR_LEASE_MOVED          10031
#define NFS4ERR_ATTRNOTSUPP          10032
#define NFS4ERR_NO_GRACE             10033
#define NFS4ERR_RECLAIM_BAD          10034
#define NFS4ERR_RECLAIM_CONFLICT     10035
#define NFS4ERR_BADXDR               10036
#define NFS4ERR_LOCKS_HELD           10037
#define NFS4ERR_OPENMODE             10038
#define NFS4ERR_BADOWNER             10039
#define NFS4ERR_BADCHAR              10040
#define NFS4ERR_BADNAME              10041
#define NFS4ERR_BAD_RANGE            10042
#define NFS4ERR_LOCK_NOTSUPP         10043
#define NFS4ERR_OP_ILLEGAL           10044
#define NFS4ERR_DEADLOCK             10045
#define NFS4ERR_FILE_OPEN            10046
#define NFS4ERR_ADMIN_REVOKED        10047
#define NFS4ERR_CB_PATH_DOWN         10048
#define NFS4ERR_BADSESSION           10052
#define NFS4ERR_BADSLOT              10053
#define NFS4ERR_COMPLETE_ALREADY     10054
#define NFS4ERR_CONN_NOT_BOUND       10055
#define NFS4ERR_SEQ_MISORDERED       10063
#define NFS4ERR_SEQUENCE_POS         10064
#define NFS4ERR_REQ_TOO_BIG          10065
#define NFS4ERR_REP_TOO_BIG          10066
#define NFS4ERR_REP_TOO_BIG_TO_CACHE 10067
#define NFS4ERR_RETRY_UNCACHED_REP   10068
#define NFS4ERR_TOO_MANY_OPS         10070
#define NFS4ERR_OP_NOT_IN_SESSION    10071
#define NFS4ERR_CLIENTID_BUSY        10074
#define NFS4ERR_SEQ_FALSE_RETRY      10076
#define NFS4ERR_BAD_HIGH_SLOT        10077
#define NFS4ERR_DEADSESSION          10078
#define NFS4ERR_NOT_ONLY_OP          10081
#define NFS4ERR_WRONG_CRED           10082
#define NFS4ERR_WRONG_TYPE           10083
#define NFS4ERR_DELEG_REVOKED        10087

    /// nfs_ftype4: NFSv3's numbers for the types both have.
#define NF4REG  1
#define NF4DIR  2
#define NF4BLK  3
#define NF4CHR  4
#define NF4LNK  5
#define NF4SOCK 6
#define NF4FIFO 7

    /// Attributes, by their numbers in a bitmap4.
#define FATTR4_SUPPORTED_ATTRS 0
#define FATTR4_TYPE            1
#define FATTR4_CHANGE          3
#define FATTR4_SIZE            4
#define FATTR4_FSID            8
#define FATTR4_LEASE_TIME      10
#define FATTR4_RDATTR_ERROR    11
#define FATTR4_FILEHANDLE      19
#define FATTR4_FILEID          20
#define FATTR4_MAXREAD         30
#define FATTR4_MAXWRITE        31
#define FATTR4_MODE            33
#define FATTR4_NUMLINKS        35
#define FATTR4_OWNER           36
#define FATTR4_OWNER_GROUP     37
#define FATTR4_SPACE_AVAIL     42
#define FATTR4_SPACE_FREE      43
#define FATTR4_SPACE_TOTAL     44
#define FATTR4_SPACE_USED      45
#define FATTR4_TIME_ACCESS     47
#define FATTR4_TIME_ACCESS_SET 48
#define FATTR4_TIME_CREATE     50
#define FATTR4_TIME_METADATA   52
#define FATTR4_TIME_MODIFY     53
#define FATTR4_TIME_MODIFY_SET 54

    /// OPEN's share_access and share_deny.
#define OPEN4_SHARE_ACCESS_READ          1
#define OPEN4_SHARE_ACCESS_WRITE         2
#define OPEN4_SHARE_ACCESS_BOTH          3
#define OPEN4_SHARE_ACCESS_WANT_NO_DELEG 0x0400  ///< 4.1's: no delegation is wanted.
#define OPEN4_SHARE_DENY_NONE            0
#define OPEN4_SHARE_DENY_READ            1
#define OPEN4_SHARE_DENY_WRITE           2
#define OPEN4_SHARE_DENY_BOTH            3

    /// What OPEN creates: nothing, or a regular file whether or not one is there, or only where none is.
#define NFS4_OPEN_EXISTING  0
#define NFS4_OPEN_UNCHECKED 1
#define NFS4_OPEN_GUARDED   2

    /// stable_how4, WRITE's: NFSv3's numbers.
#define NFS4_UNSTABLE  NFS3_UNSTABLE
#define NFS4_DATA_SYNC NFS3_DATA_SYNC
#define NFS4_FILE_SYNC NFS3_FILE_SYNC

    /** A stateid: the server's count of its changes, and the bytes that name the state. All zeros: the anonymous. */
    typedef struct
    {
        uint32_t seqid;
        uint8_t  other[NFS4_OTHER];
    } nfs4_stateid;

    /** An open or lock owner of the client's: its bytes, and 4.0's seqid of its next operation. */
    typedef struct
    {
        uint32_t seqid;
        uint32_t length;
        uint8_t  data[NFS4_OWNER_MAX];
    } nfs4_owner;

    /** A lock owner's state on one file: none until its first lock, then the stateid LOCK gave. */
    typedef struct
    {
        nfs4_owner   owner;
        nfs4_stateid stateid;
        bool         has_state;
    } nfs4_lock_state;

    /** What a server says of a lock that refused another, LOCK4denied. */
    typedef struct
    {
        uint64_t offset, length;
        bool     exclusive;
    } nfs4_denied;

    /** How owners' names are made numbers: `user@domain`, or a number as servers without names send them. */
    typedef struct
    {
        const char *domain;    ///< NFS.INI's Domain=: empty takes the user's and group's names in any domain.
        const char *user;      ///< NFS.INI's User=, which is @c uid: empty for none.
        const char *group;     ///< NFS.INI's Group=, which is @c gid.
        uint32_t    uid, gid;  ///< AUTH_SYS's user and group.
        uint32_t    nobody;    ///< What a name that is neither stands for: never @c uid nor @c gid.
    } nfs4_names;

    /** A server's client: 4.0's client id, or 4.1's and its session. */
    typedef struct
    {
        oncrpc_client *rpc;
        uint32_t       minor;  ///< 0 or 1.
        nfs4_names     names;
        uint8_t        verifier[NFS4_VERIFIER];  ///< The boot's, which tells the server this client restarted.
        char           id[128];                  ///< The client's owner: the same for the same machine and drive.
        uint64_t       clientid;
        bool           established;  ///< SETCLIENTID_CONFIRM or CREATE_SESSION succeeded.
        uint8_t        session[NFS4_SESSIONID];
        uint32_t       sequence;     ///< Slot 0's next sequence id.
        uint32_t       max_request;  ///< The session's largest request, and reply: 0 in 4.0.
        uint32_t       max_response;
        uint32_t       max_operations;
        bool           busy;  ///< A COMPOUND is on the wire: the lease's timer leaves the client alone.
    } nfs4_client;

    /** OPEN's arguments. */
    typedef struct
    {
        const nfs3_fh *dir;  ///< The directory, with @c name; or NULL, 4.1's CLAIM_FH of @c fh.
        const char    *name;
        const nfs3_fh *fh;
        uint32_t       access;  ///< OPEN4_SHARE_ACCESS_*.
        uint32_t       deny;    ///< OPEN4_SHARE_DENY_*.
        uint32_t       create;  ///< NFS4_OPEN_EXISTING, NFS4_OPEN_UNCHECKED or NFS4_OPEN_GUARDED.
        uint32_t       mode;    ///< The mode of a file created.
        nfs4_owner    *owner;   ///< Its open owner, whose seqid the call counts.
    } nfs4_open_args;

    /** OPEN's results. */
    typedef struct
    {
        nfs4_stateid stateid;
        nfs3_fh      fh;
        nfs3_fattr   attr;
    } nfs4_open_result;

    /** What GETATTR tells of a file system, from its root. */
    typedef struct
    {
        uint32_t lease_time;  ///< Seconds.
        uint64_t max_read, max_write;
        uint64_t space_avail, space_free, space_total;
    } nfs4_fs_info;

    /**
     * Sets up @p client on @p rpc for minor version @p minor (0 or 1), with the owners' names @p names (whose strings
     * it keeps pointers to) and @p id, the client's owner, unique to the machine and drive, and the boot's @p verifier.
     */
    void nfs4_init(nfs4_client *client, oncrpc_client *rpc, uint32_t minor, const nfs4_names *names, const char *id,
                   const uint8_t verifier[NFS4_VERIFIER]);

    /** NULL: the server answers version 4 (ONCRPC_E_PROG_MISMATCH: it has none). */
    uint32_t nfs4_null(oncrpc_client *rpc);

    /**
     * Makes the client known to the server: 4.0's SETCLIENTID and SETCLIENTID_CONFIRM, or 4.1's EXCHANGE_ID,
     * CREATE_SESSION and RECLAIM_COMPLETE. NFS4ERR_MINOR_VERS_MISMATCH where the server has not the minor version.
     * Called again when the server forgot the client (NFS4ERR_STALE_CLIENTID, NFS4ERR_BADSESSION, NFS4ERR_EXPIRED).
     */
    uint32_t nfs4_establish(nfs4_client *client);

    /** Lets the client go: 4.1's DESTROY_SESSION and DESTROY_CLIENTID; 4.0 has none, its lease running out. */
    uint32_t nfs4_release(nfs4_client *client);

    /** Renews the lease: 4.0's RENEW, 4.1's SEQUENCE alone. */
    uint32_t nfs4_renew(nfs4_client *client);

    /** Whether @p status says the server forgot the client or its session, which nfs4_establish() makes again. */
    bool nfs4_lost_client(uint32_t status);

    /** The handle and attributes of @p path, from the server's root: PUTROOTFH and a LOOKUP of each of its names. */
    uint32_t nfs4_lookup_path(nfs4_client *client, const char *path, nfs3_fh *fh, nfs3_fattr *attr);

    /** GETATTR of @p fh into @p attr. */
    uint32_t nfs4_getattr(nfs4_client *client, const nfs3_fh *fh, nfs3_fattr *attr);

    /** The lease's time, the largest READ and WRITE, and the space of the file system that holds @p fh. */
    uint32_t nfs4_fs_info_of(nfs4_client *client, const nfs3_fh *fh, nfs4_fs_info *info);

    /** LOOKUP of @p name in @p dir: its handle and attributes. */
    uint32_t nfs4_lookup(nfs4_client *client, const nfs3_fh *dir, const char *name, nfs3_fh *fh, nfs3_fattr *attr);

    /** READLINK: the symbolic link's target, in @p target of @p size bytes with its NUL. */
    uint32_t nfs4_readlink(nfs4_client *client, const nfs3_fh *fh, char *target, size_t size);

    /**
     * READDIR of @p dir from @p state's cookie and verifier, in a reply of at most @p count bytes, asking each entry's
     * handle and attributes: each given to @p fn, @p state moved past them. An entry whose attributes the server could
     * not read has type NFS3_NONE, and a length 0 handle.
     */
    uint32_t nfs4_readdir(nfs4_client *client, const nfs3_fh *dir, nfs3_readdir_state *state, uint32_t count,
                          nfs3_entry_fn fn, void *context);

    /**
     * OPEN: a file of a directory by name, or 4.1's by handle, created where @p args asks, with share reservations;
     * 4.0's OPEN_CONFIRM where the server asks for it. A delegation given is returned at once.
     */
    uint32_t nfs4_open(nfs4_client *client, const nfs4_open_args *args, nfs4_open_result *result);

    /** CLOSE of the open @p stateid of @p owner. */
    uint32_t nfs4_close(nfs4_client *client, const nfs3_fh *fh, nfs4_owner *owner, nfs4_stateid *stateid);

    /** READ of up to @p count bytes at @p offset into @p data, with @p stateid: how many in @p got, @p eof. */
    uint32_t nfs4_read(nfs4_client *client, const nfs3_fh *fh, const nfs4_stateid *stateid, uint64_t offset,
                       uint32_t count, void *data, uint32_t *got, bool *eof);

    /** WRITE of @p count bytes at @p offset with @p stateid, as nfs3_write() writes. */
    uint32_t nfs4_write(nfs4_client *client, const nfs3_fh *fh, const nfs4_stateid *stateid, uint64_t offset,
                        const void *data, uint32_t count, uint32_t stable, uint32_t *written, uint32_t *committed,
                        uint8_t verifier[NFS3_WRITEVERF]);

    /** COMMIT of @p count bytes at @p offset (0 and 0: the whole file): the server's verifier in @p verifier. */
    uint32_t nfs4_commit(nfs4_client *client, const nfs3_fh *fh, uint64_t offset, uint32_t count,
                         uint8_t verifier[NFS3_WRITEVERF]);

    /** CREATE of the directory @p name in @p dir with @p mode: its handle and attributes. */
    uint32_t nfs4_mkdir(nfs4_client *client, const nfs3_fh *dir, const char *name, uint32_t mode, nfs3_fh *fh,
                        nfs3_fattr *attr);

    /** REMOVE of @p name, a file or an empty directory, in @p dir. */
    uint32_t nfs4_remove(nfs4_client *client, const nfs3_fh *dir, const char *name);

    /** RENAME of @p from_name in @p from to @p to_name in @p to. */
    uint32_t nfs4_rename(nfs4_client *client, const nfs3_fh *from, const char *from_name, const nfs3_fh *to,
                         const char *to_name);

    /**
     * SETATTR of @p fh: the mode, size and times @p set says (its uid and gid are not sent, owners being names), with
     * @p stateid, NULL for the anonymous one, which a size needs when the file is open.
     */
    uint32_t nfs4_setattr(nfs4_client *client, const nfs3_fh *fh, const nfs4_stateid *stateid, const nfs3_sattr *set);

    /**
     * LOCK of @p length bytes from @p offset, exclusive or shared, by @p lock: its first through the open @p
     * open_stateid of @p open_owner, then with its own stateid. NFS4ERR_DENIED, with @p denied where given, when
     * another owner holds some of them.
     */
    uint32_t nfs4_lock(nfs4_client *client, const nfs3_fh *fh, nfs4_lock_state *lock, nfs4_owner *open_owner,
                       const nfs4_stateid *open_stateid, bool exclusive, uint64_t offset, uint64_t length,
                       nfs4_denied *denied);

    /** LOCKU of @p length bytes from @p offset, locked by @p lock. */
    uint32_t nfs4_locku(nfs4_client *client, const nfs3_fh *fh, nfs4_lock_state *lock, uint64_t offset,
                        uint64_t length);

    /** LOCKT: whether owner @p owner could lock @p length bytes from @p offset; NFS4ERR_DENIED when not. */
    uint32_t nfs4_lockt(nfs4_client *client, const nfs3_fh *fh, const nfs4_owner *owner, bool exclusive,
                        uint64_t offset, uint64_t length, nfs4_denied *denied);

    /** Lets a lock owner's state on a file go once it holds no lock: 4.0's RELEASE_LOCKOWNER, 4.1's FREE_STATEID. */
    uint32_t nfs4_release_lock_state(nfs4_client *client, nfs4_lock_state *lock);

    /** The number an owner's or group's name @p name stands for, by @p names. */
    uint32_t nfs4_id_of(const nfs4_names *names, const char *name, bool group);

    /** The DOS error of @p status, an nfsstat4 or NFS3_E_RPC plus an oncrpc_status: 0 for NFS4_OK. */
    int nfs4_error(uint32_t status);

    /** @p status's name, for the log. */
    const char *nfs4_status_name(uint32_t status);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NFS_NFS4_H