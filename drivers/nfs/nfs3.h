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
 * @file nfs3.h
 * @brief NFS version 3 (RFC 1813): its procedures as calls on an ONC RPC client, and its errors as DOS's (D397).
 *
 * Each procedure is one call on a client connected to the server's NFS port: it writes the arguments, sends them, and
 * reads the results into the caller's structures. Each gives an nfsstat3, NFS3_OK when the server did what was asked,
 * or one of the server's NFS3ERR_*; a call that failed below NFS, in RPC or on the connection, gives NFS3_E_RPC plus
 * the oncrpc_status, so that one number says what happened. nfs3_error() makes any of them a DOS error.
 *
 * Attributes the server may leave out (post_op_attr) are given in an nfs3_fattr whose type is NFS3_NONE when they are
 * absent; a file handle it may leave out (post_op_fh3), in an nfs3_fh of length 0. Weak cache consistency data are
 * read and the attributes after the call kept where the caller asks for them. Names are bytes, UTF-8 by D397, given
 * and returned as C strings; READDIR's and READDIRPLUS's entries with names longer than NFS3_NAME_MAX are passed over,
 * as no DOS program could open them.
 */

#ifndef DOS64_NFS_NFS3_H
#define DOS64_NFS_NFS3_H

#include "oncrpc.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define NFS3_PROGRAM 100003
#define NFS3_VERSION 3
#define NFS3_PORT    2049

#define NFS3_FHSIZE     64    ///< A file handle, at most.
#define NFS_FH_MAX      128   ///< A file handle of NFSv3 or of NFSv4, whose are up to 128 bytes.
#define NFS3_COOKIEVERF 8     ///< READDIR's cookie verifier.
#define NFS3_CREATEVERF 8     ///< CREATE EXCLUSIVE's verifier.
#define NFS3_WRITEVERF  8     ///< WRITE's and COMMIT's verifier.
#define NFS3_NAME_MAX   255   ///< The longest name this client takes, in bytes.
#define NFS3_PATH_MAX   1024  ///< The longest symbolic link's target it takes.

    /// Procedures.
#define NFS3PROC_NULL        0
#define NFS3PROC_GETATTR     1
#define NFS3PROC_SETATTR     2
#define NFS3PROC_LOOKUP      3
#define NFS3PROC_ACCESS      4
#define NFS3PROC_READLINK    5
#define NFS3PROC_READ        6
#define NFS3PROC_WRITE       7
#define NFS3PROC_CREATE      8
#define NFS3PROC_MKDIR       9
#define NFS3PROC_SYMLINK     10
#define NFS3PROC_MKNOD       11
#define NFS3PROC_REMOVE      12
#define NFS3PROC_RMDIR       13
#define NFS3PROC_RENAME      14
#define NFS3PROC_LINK        15
#define NFS3PROC_READDIR     16
#define NFS3PROC_READDIRPLUS 17
#define NFS3PROC_FSSTAT      18
#define NFS3PROC_FSINFO      19
#define NFS3PROC_PATHCONF    20
#define NFS3PROC_COMMIT      21

    /// nfsstat3. MOUNT v3's mountstat3 uses the same numbers for the errors it shares.
#define NFS3_OK             0
#define NFS3ERR_PERM        1
#define NFS3ERR_NOENT       2
#define NFS3ERR_IO          5
#define NFS3ERR_NXIO        6
#define NFS3ERR_ACCES       13
#define NFS3ERR_EXIST       17
#define NFS3ERR_XDEV        18
#define NFS3ERR_NODEV       19
#define NFS3ERR_NOTDIR      20
#define NFS3ERR_ISDIR       21
#define NFS3ERR_INVAL       22
#define NFS3ERR_FBIG        27
#define NFS3ERR_NOSPC       28
#define NFS3ERR_ROFS        30
#define NFS3ERR_MLINK       31
#define NFS3ERR_NAMETOOLONG 63
#define NFS3ERR_NOTEMPTY    66
#define NFS3ERR_DQUOT       69
#define NFS3ERR_STALE       70
#define NFS3ERR_REMOTE      71
#define NFS3ERR_BADHANDLE   10001
#define NFS3ERR_NOT_SYNC    10002
#define NFS3ERR_BAD_COOKIE  10003
#define NFS3ERR_NOTSUPP     10004
#define NFS3ERR_TOOSMALL    10005
#define NFS3ERR_SERVERFAULT 10006
#define NFS3ERR_BADTYPE     10007
#define NFS3ERR_JUKEBOX     10008

/// A call that failed in RPC or on the connection: NFS3_E_RPC plus its oncrpc_status.
#define NFS3_E_RPC 0x10000u

    /// ftype3, and NFS3_NONE for attributes the server left out.
#define NFS3_NONE 0
#define NF3REG    1
#define NF3DIR    2
#define NF3BLK    3
#define NF3CHR    4
#define NF3LNK    5
#define NF3SOCK   6
#define NF3FIFO   7

    /// ACCESS's bits.
#define ACCESS3_READ    0x0001
#define ACCESS3_LOOKUP  0x0002
#define ACCESS3_MODIFY  0x0004
#define ACCESS3_EXTEND  0x0008
#define ACCESS3_DELETE  0x0010
#define ACCESS3_EXECUTE 0x0020

    /// stable_how, for WRITE.
#define NFS3_UNSTABLE  0
#define NFS3_DATA_SYNC 1
#define NFS3_FILE_SYNC 2

    /// createmode3, for CREATE.
#define NFS3_UNCHECKED 0
#define NFS3_GUARDED   1
#define NFS3_EXCLUSIVE 2

    /// time_how, for sattr3's times.
#define NFS3_DONT_CHANGE        0
#define NFS3_SET_TO_SERVER_TIME 1
#define NFS3_SET_TO_CLIENT_TIME 2

    /// FSINFO's properties.
#define FSF3_LINK        0x0001
#define FSF3_SYMLINK     0x0002
#define FSF3_HOMOGENEOUS 0x0008
#define FSF3_CANSETTIME  0x0010

    /** A file handle: opaque bytes of the server's, of length 0 where a reply left it out; NFSv4's too. */
    typedef struct
    {
        uint32_t length;
        uint8_t  data[NFS_FH_MAX];
    } nfs3_fh;

    /** nfstime3: seconds and nanoseconds since 1970, UTC. */
    typedef struct
    {
        uint32_t seconds, nseconds;
    } nfs3_time;

    /** fattr3; @c type NFS3_NONE where the server gave none. */
    typedef struct
    {
        uint32_t  type;
        uint32_t  mode;
        uint32_t  nlink;
        uint32_t  uid, gid;
        uint64_t  size;
        uint64_t  used;
        uint32_t  rdev[2];
        uint64_t  fsid;
        uint64_t  fileid;
        nfs3_time atime, mtime, ctime;
        nfs3_time create;      ///< NFSv4's time_create, where @c has_create.
        bool      has_create;  ///< Never in NFSv3's.
    } nfs3_fattr;

    /** sattr3: what SETATTR, CREATE, MKDIR and SYMLINK set, each item where its set_ flag is true. */
    typedef struct
    {
        bool      set_mode, set_uid, set_gid, set_size;
        uint32_t  mode, uid, gid;
        uint64_t  size;
        uint32_t  set_atime, set_mtime;  ///< NFS3_DONT_CHANGE, NFS3_SET_TO_SERVER_TIME or NFS3_SET_TO_CLIENT_TIME.
        nfs3_time atime, mtime;          ///< The client's times, for NFS3_SET_TO_CLIENT_TIME.
    } nfs3_sattr;

    /** FSSTAT's results. */
    typedef struct
    {
        uint64_t tbytes, fbytes, abytes;  ///< Total, free, and free to this user.
        uint64_t tfiles, ffiles, afiles;
        uint32_t invarsec;
    } nfs3_fsstat_result;

    /** FSINFO's results. */
    typedef struct
    {
        uint32_t  rtmax, rtpref, rtmult;
        uint32_t  wtmax, wtpref, wtmult;
        uint32_t  dtpref;
        uint64_t  maxfilesize;
        nfs3_time time_delta;
        uint32_t  properties;  ///< FSF3_*.
    } nfs3_fsinfo_result;

    /** PATHCONF's results. */
    typedef struct
    {
        uint32_t linkmax, name_max;
        bool     no_trunc, chown_restricted, case_insensitive, case_preserving;
    } nfs3_pathconf_result;

    /** An entry of READDIR (@c attr and @c fh empty) or READDIRPLUS. */
    typedef struct
    {
        uint64_t   fileid;
        uint64_t   cookie;
        char       name[NFS3_NAME_MAX + 1];
        nfs3_fattr attr;  ///< Type NFS3_NONE where the server left it out.
        nfs3_fh    fh;    ///< Length 0 where the server left it out.
    } nfs3_entry;

    /** What READDIR and READDIRPLUS give each entry to: false stops reading the rest of the reply. */
    typedef bool (*nfs3_entry_fn)(void *context, const nfs3_entry *entry);

    /** A directory's listing, read a reply at a time: start with cookie 0 and a verifier of zeros, until @c eof. */
    typedef struct
    {
        uint64_t   cookie;                     ///< The last entry's, where the next reply starts.
        uint8_t    verifier[NFS3_COOKIEVERF];  ///< The server's, sent back with the cookie.
        bool       eof;                        ///< The last reply had the directory's last entry.
        nfs3_fattr dir_attr;                   ///< The directory's attributes after the call.
    } nfs3_readdir_state;

    /** True where @p status is a failure below NFS: a transport's, RPC's, or a reply that broke the protocol. */
    static inline bool nfs3_is_rpc_error(uint32_t status) { return status >= NFS3_E_RPC; }

    /// Reading and writing the protocol's structures, for MOUNT and NLM too.

    void nfs3_put_fh(xdr_writer *w, const nfs3_fh *fh);
    bool nfs3_get_fh(xdr_reader *r, nfs3_fh *fh);  ///< False when longer than NFS3_FHSIZE.
    void nfs3_get_fattr(xdr_reader *r, nfs3_fattr *attr);
    void nfs3_put_sattr(xdr_writer *w, const nfs3_sattr *attr);

    /** NULL: the server answers, nothing more. */
    uint32_t nfs3_null(oncrpc_client *client);

    /** GETATTR of @p fh into @p attr. */
    uint32_t nfs3_getattr(oncrpc_client *client, const nfs3_fh *fh, nfs3_fattr *attr);

    /**
     * SETATTR of @p fh: what @p set says; where @p guard is given, only while the file's change time is it
     * (NFS3ERR_NOT_SYNC otherwise). @p attr, where given, gets the attributes after it.
     */
    uint32_t nfs3_setattr(oncrpc_client *client, const nfs3_fh *fh, const nfs3_sattr *set, const nfs3_time *guard,
                          nfs3_fattr *attr);

    /** LOOKUP of @p name in @p dir: its handle in @p fh and, where given, its attributes in @p attr. */
    uint32_t nfs3_lookup(oncrpc_client *client, const nfs3_fh *dir, const char *name, nfs3_fh *fh, nfs3_fattr *attr);

    /** ACCESS: which of @p access's ACCESS3_* bits the server grants on @p fh, in @p granted. */
    uint32_t nfs3_access(oncrpc_client *client, const nfs3_fh *fh, uint32_t access, uint32_t *granted,
                         nfs3_fattr *attr);

    /** READLINK: the symbolic link's target, in @p target of @p size bytes with its NUL. */
    uint32_t nfs3_readlink(oncrpc_client *client, const nfs3_fh *fh, char *target, size_t size);

    /**
     * READ of up to @p count bytes at @p offset into @p data: how many came in @p got, whether the file ends with them
     * in @p eof. The client's receive buffer must hold @p count bytes and the reply's header.
     */
    uint32_t nfs3_read(oncrpc_client *client, const nfs3_fh *fh, uint64_t offset, uint32_t count, void *data,
                       uint32_t *got, bool *eof, nfs3_fattr *attr);

    /**
     * WRITE of @p count bytes at @p offset, @p stable NFS3_UNSTABLE, NFS3_DATA_SYNC or NFS3_FILE_SYNC: how many the
     * server took in @p written, how stably in @p committed, and its verifier in @p verifier. The client's send buffer
     * must hold @p count bytes and the call's header.
     */
    uint32_t nfs3_write(oncrpc_client *client, const nfs3_fh *fh, uint64_t offset, const void *data, uint32_t count,
                        uint32_t stable, uint32_t *written, uint32_t *committed, uint8_t verifier[NFS3_WRITEVERF],
                        nfs3_fattr *attr);

    /**
     * CREATE of the regular file @p name in @p dir: @p mode NFS3_UNCHECKED or NFS3_GUARDED with the attributes @p set,
     * or NFS3_EXCLUSIVE with @p verifier. Its handle in @p fh, of length 0 where the server gave none (LOOKUP finds
     * it), and its attributes in @p attr.
     */
    uint32_t nfs3_create(oncrpc_client *client, const nfs3_fh *dir, const char *name, uint32_t mode,
                         const nfs3_sattr *set, const uint8_t verifier[NFS3_CREATEVERF], nfs3_fh *fh, nfs3_fattr *attr);

    /** MKDIR of @p name in @p dir with the attributes @p set: its handle and attributes as CREATE's. */
    uint32_t nfs3_mkdir(oncrpc_client *client, const nfs3_fh *dir, const char *name, const nfs3_sattr *set, nfs3_fh *fh,
                        nfs3_fattr *attr);

    /** SYMLINK: @p name in @p dir pointing at @p target, with the attributes @p set. */
    uint32_t nfs3_symlink(oncrpc_client *client, const nfs3_fh *dir, const char *name, const char *target,
                          const nfs3_sattr *set, nfs3_fh *fh, nfs3_fattr *attr);

    /** REMOVE of the file @p name in @p dir. */
    uint32_t nfs3_remove(oncrpc_client *client, const nfs3_fh *dir, const char *name);

    /** RMDIR of the directory @p name in @p dir. */
    uint32_t nfs3_rmdir(oncrpc_client *client, const nfs3_fh *dir, const char *name);

    /** RENAME of @p from_name in @p from to @p to_name in @p to, replacing what has that name, as the server does. */
    uint32_t nfs3_rename(oncrpc_client *client, const nfs3_fh *from, const char *from_name, const nfs3_fh *to,
                         const char *to_name);

    /**
     * READDIR of @p dir, from @p state's cookie and verifier, in a reply of at most @p count bytes: each entry given to
     * @p fn, and @p state moved past them.
     */
    uint32_t nfs3_readdir(oncrpc_client *client, const nfs3_fh *dir, nfs3_readdir_state *state, uint32_t count,
                          nfs3_entry_fn fn, void *context);

    /** READDIRPLUS: as READDIR, with attributes and handles; @p dircount bytes of names, @p maxcount of the reply. */
    uint32_t nfs3_readdirplus(oncrpc_client *client, const nfs3_fh *dir, nfs3_readdir_state *state, uint32_t dircount,
                              uint32_t maxcount, nfs3_entry_fn fn, void *context);

    /** FSSTAT of the file system that holds @p fh. */
    uint32_t nfs3_fsstat(oncrpc_client *client, const nfs3_fh *fh, nfs3_fsstat_result *stat);

    /** FSINFO of the file system that holds @p fh, whose root it should be. */
    uint32_t nfs3_fsinfo(oncrpc_client *client, const nfs3_fh *fh, nfs3_fsinfo_result *info);

    /** PATHCONF of @p fh. */
    uint32_t nfs3_pathconf(oncrpc_client *client, const nfs3_fh *fh, nfs3_pathconf_result *conf);

    /** COMMIT of @p count bytes at @p offset (0 and 0: the whole file): the server's verifier in @p verifier. */
    uint32_t nfs3_commit(oncrpc_client *client, const nfs3_fh *fh, uint64_t offset, uint32_t count,
                         uint8_t verifier[NFS3_WRITEVERF]);

    /**
     * The DOS error of @p status, an nfsstat3 or mountstat3 or NFS3_E_RPC plus an oncrpc_status: 0 for NFS3_OK, else
     * an ERROR_* of <dos64/ifs.h>.
     */
    int nfs3_error(uint32_t status);

    /** @p status's name, for the log: "NFS3ERR_ACCES", or the oncrpc_status's. */
    const char *nfs3_status_name(uint32_t status);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NFS_NFS3_H