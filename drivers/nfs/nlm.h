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
 * @file nlm.h
 * @brief NLM version 4 and NSM version 1 (The Open Group's XNFS, version 3W): NFSv3's byte-range locks (D397).
 *
 * NLM's calls on a client connected to the server's lock manager (program 100021, version 4), NSM's on one connected
 * to its status monitor (program 100024, version 1). Locks are asked for without waiting (@c block false), as DOS64's
 * never wait, so the server has no NLM_GRANTED to call back with. NM_LOCK takes them unmonitored, as a client without
 * a status monitor of its own must, and FREE_ALL frees what an earlier boot of the machine left. Each call carries a
 * cookie, the call's transaction id, which the reply must give back. A lock is a range of a file (its NFSv3 handle)
 * held by an owner: the caller's machine name, an opaque owner handle and a 32-bit svid, the process's.
 *
 * Each call returns an nlm4_stats, or NFS3_E_RPC plus the oncrpc_status of a call that failed below NLM; nlm_error()
 * makes either a DOS error. NSM's SM_NOTIFY tells the server's status monitor that this machine started again, with a
 * state number, so that the locks an earlier boot left are freed.
 */

#ifndef DOS64_NFS_NLM_H
#define DOS64_NFS_NLM_H

#include "nfs3.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define NLM_PROGRAM 100021
#define NLM_VERSION 4

#define NLMPROC4_NULL     0
#define NLMPROC4_TEST     1
#define NLMPROC4_LOCK     2
#define NLMPROC4_CANCEL   3
#define NLMPROC4_UNLOCK   4
#define NLMPROC4_NM_LOCK  22
#define NLMPROC4_FREE_ALL 23

#define NLM_STRING_MAX 1024  ///< LM_MAXSTRLEN: a caller's name, at most.
#define NLM_NETOBJ_MAX 1024  ///< MAXNETOBJ_SZ: a netobj (cookie, owner handle), at most.
#define NLM_OWNER_MAX  64    ///< An owner handle this client keeps, of TEST's holder.

    /// nlm4_stats.
#define NLM4_GRANTED             0
#define NLM4_DENIED              1
#define NLM4_DENIED_NOLOCKS      2
#define NLM4_BLOCKED             3
#define NLM4_DENIED_GRACE_PERIOD 4
#define NLM4_DEADLCK             5
#define NLM4_ROFS                6
#define NLM4_STALE_FH            7
#define NLM4_FBIG                8
#define NLM4_FAILED              9

#define NSM_PROGRAM    100024
#define NSM_VERSION    1
#define SM_NOTIFY      6
#define NSM_STRING_MAX 1024  ///< SM_MAXSTRLEN.

    /** nlm4_lock: a range of a file, and its owner. A length of 0 runs to the end of the file, however long. */
    typedef struct
    {
        const char    *caller;  ///< The machine's name, as NSM's SM_NOTIFY gives it.
        const nfs3_fh *fh;
        const uint8_t *owner;  ///< The owner handle, opaque.
        uint32_t       owner_length;
        int32_t        svid;  ///< The process's id.
        uint64_t       offset, length;
    } nlm_range;

    /** nlm4_holder: who holds a lock TEST met. */
    typedef struct
    {
        bool     exclusive;
        int32_t  svid;
        uint8_t  owner[NLM_OWNER_MAX];  ///< Its first NLM_OWNER_MAX bytes.
        uint32_t owner_length;          ///< Its whole length.
        uint64_t offset, length;
    } nlm_holder;

    /** NULL: the lock manager answers. */
    uint32_t nlm_null(oncrpc_client *client);

    /** TEST of whether @p range could be locked: NLM4_GRANTED, or NLM4_DENIED with who holds it in @p holder. */
    uint32_t nlm_test(oncrpc_client *client, const nlm_range *range, bool exclusive, nlm_holder *holder);

    /**
     * LOCK of @p range, @p exclusive or shared, without waiting where @p block is false; @p reclaim after the
     * server's restart, in its grace period; @p state the caller's NSM state number.
     */
    uint32_t nlm_lock(oncrpc_client *client, const nlm_range *range, bool exclusive, bool block, bool reclaim,
                      int32_t state);

    /**
     * NM_LOCK: LOCK without the server's status monitor watching this machine, as PC-NFS's clients locked, for a
     * client that runs no status monitor; its locks are freed by FREE_ALL. @p block must be false.
     */
    uint32_t nlm_nm_lock(oncrpc_client *client, const nlm_range *range, bool exclusive, bool block, bool reclaim,
                         int32_t state);

    /** CANCEL of a LOCK that waits. */
    uint32_t nlm_cancel(oncrpc_client *client, const nlm_range *range, bool exclusive, bool block);

    /** UNLOCK of @p range: granted, as POSIX's, whether or not it was locked. */
    uint32_t nlm_unlock(oncrpc_client *client, const nlm_range *range);

    /** FREE_ALL: every lock of @p caller freed, as NSM's notice of its restart with @p state would. */
    uint32_t nlm_free_all(oncrpc_client *client, const char *caller, int32_t state);

    /** NSM's SM_NOTIFY to the server's status monitor: @p caller started again, its state now @p state. */
    uint32_t nsm_notify(oncrpc_client *client, const char *caller, int32_t state);

    /** The DOS error of @p status, an nlm4_stats or NFS3_E_RPC plus an oncrpc_status: 0 for NLM4_GRANTED. */
    int nlm_error(uint32_t status);

    /** @p status's name, for the log. */
    const char *nlm_status_name(uint32_t status);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NFS_NLM_H